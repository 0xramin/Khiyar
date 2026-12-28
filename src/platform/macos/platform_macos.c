#if defined(__APPLE__)

#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE

#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>
#include <ctype.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "khiyar/config.h"
#include "khiyar/platform.h"
#include "khiyar/utf8.h"

#define KH_MAC_INJECT_MAGIC 0x4B485952LL

/* Implemented in src/platform/macos/tray_macos.m */
typedef void (*kh_mac_tray_cb_fn)(int screen_x, int screen_y, int kind, void *user);
void *kh_mac_status_item_start(const char *icon_path, kh_mac_tray_cb_fn cb, void *user);
void  kh_mac_status_item_stop(void *handle);
bool  kh_mac_frontmost_app_name(char *out, size_t cap);
void  kh_mac_window_set_visible(void *native_window, bool visible);
void  kh_mac_window_center(void *native_window);
void  kh_mac_activate_existing_instance(void);

struct kh_platform {
    kh_engine_t *engine;
    kh_config_t config;
    kh_platform_callbacks_t cb;
    void *user;
    void *native_window;
    void *status_item;
    pthread_mutex_t lock;
    pthread_t thread;
    CFMachPortRef tap;
    CFRunLoopRef runloop;
    volatile int running;
    bool ralt_down, lalt_down, rshift_down, lshift_down, rctrl_down;
    bool shift_other_key;
    char last_front_app[128];
};

static uint64_t mac_now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
    }
    return 0;
}

const char *kh_platform_backend_name(void) {
    return "macOS CGEventTap + TIS + AX Guards + NSStatusBar";
}

bool kh_platform_password_guard_supported(void) {
    return true;
}

bool kh_platform_config_dir(char *out, size_t out_cap) {
    const char *home = getenv("HOME");
    char dir[512];
    if (!out || out_cap == 0) return false;
    if (home && home[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/Library/Application Support/Khiyar", home);
        mkdir(dir, 0700);
        snprintf(out, out_cap, "%s", dir);
        return true;
    }
    snprintf(out, out_cap, ".");
    return true;
}

bool kh_platform_default_config_path(char *out, size_t out_cap) {
    char dir[512];
    if (!out || out_cap == 0) return false;
    if (kh_platform_config_dir(dir, sizeof(dir)) && strcmp(dir, ".") != 0) {
        snprintf(out, out_cap, "%s/khiyar.ini", dir);
        return true;
    }
    snprintf(out, out_cap, "khiyar.ini");
    return true;
}

bool kh_platform_exe_dir(char *out, size_t out_cap) {
    char buf[1024];
    uint32_t sz = (uint32_t)sizeof(buf);
    char *slash;
    if (!out || out_cap == 0) return false;
    if (_NSGetExecutablePath(buf, &sz) != 0) {
        snprintf(out, out_cap, ".");
        return false;
    }
    slash = strrchr(buf, '/');
    if (slash) *slash = '\0';
    snprintf(out, out_cap, "%s", buf);
    return true;
}

static bool launch_agent_path(char *out, size_t cap) {
    const char *home = getenv("HOME");
    char dir[512];
    if (!home || home[0] == '\0') return false;
    snprintf(dir, sizeof(dir), "%s/Library/LaunchAgents", home);
    mkdir(dir, 0700);
    snprintf(out, cap, "%s/org.khiyar.agent.plist", dir);
    return true;
}

bool kh_platform_set_autostart(bool enabled) {
    char path[640];
    if (!launch_agent_path(path, sizeof(path))) return false;
    if (enabled) {
        char exe[1024];
        uint32_t sz = (uint32_t)sizeof(exe);
        FILE *fp;
        if (_NSGetExecutablePath(exe, &sz) != 0) snprintf(exe, sizeof(exe), "/usr/local/bin/khiyar");
        fp = fopen(path, "w");
        if (!fp) return false;
        fprintf(fp,
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                "<plist version=\"1.0\">\n<dict>\n"
                "  <key>Label</key><string>org.khiyar.agent</string>\n"
                "  <key>ProgramArguments</key><array><string>%s</string><string>--tray</string></array>\n"
                "  <key>RunAtLoad</key><true/>\n"
                "</dict>\n</plist>\n",
                exe);
        fclose(fp);
        return true;
    }
    remove(path);
    return true;
}

bool kh_platform_get_autostart(void) {
    char path[640];
    FILE *fp;
    if (!launch_agent_path(path, sizeof(path))) return false;
    fp = fopen(path, "r");
    if (!fp) return false;
    fclose(fp);
    return true;
}

static bool mac_icontains(const char *hay, const char *needle) {
    size_t nlen;
    const char *p;
    if (!hay || !needle || !needle[0]) return false;
    nlen = strlen(needle);
    for (p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return true;
    }
    return false;
}

static bool mac_is_excluded_app(const kh_config_t *cfg) {
    char app[128];
    int i;
    if (!cfg || cfg->excluded_app_count <= 0) return false;
    if (!kh_mac_frontmost_app_name(app, sizeof(app))) return false;
    for (i = 0; i < cfg->excluded_app_count; i++) {
        if (mac_icontains(app, cfg->excluded_apps[i])) return true;
    }
    return false;
}

static void mac_switch_input_source(kh_lang_t target) {
    CFArrayRef list = TISCreateInputSourceList(NULL, false);
    CFIndex i, count;
    if (!list) return;
    count = CFArrayGetCount(list);
    for (i = 0; i < count; i++) {
        TISInputSourceRef src = (TISInputSourceRef)CFArrayGetValueAtIndex(list, i);
        CFBooleanRef selectable = (CFBooleanRef)TISGetInputSourceProperty(src, kTISPropertyInputSourceIsSelectCapable);
        CFArrayRef langs = (CFArrayRef)TISGetInputSourceProperty(src, kTISPropertyInputSourceLanguages);
        if (!selectable || !CFBooleanGetValue(selectable) || !langs || CFArrayGetCount(langs) == 0) continue;
        {
            CFStringRef lang = (CFStringRef)CFArrayGetValueAtIndex(langs, 0);
            char buf[32];
            if (lang && CFStringGetCString(lang, buf, sizeof(buf), kCFStringEncodingUTF8)) {
                bool match = (target == KH_LANG_FA && strncmp(buf, "fa", 2) == 0) ||
                             (target == KH_LANG_EN && strncmp(buf, "en", 2) == 0);
                if (match) {
                    TISSelectInputSource(src);
                    break;
                }
            }
        }
    }
    CFRelease(list);
}

static bool mac_ax_check_guards(const kh_config_t *cfg, bool *out_blocked) {
    AXUIElementRef sys;
    AXUIElementRef focused = NULL;
    CFTypeRef role_ref = NULL;
    CFTypeRef desc_ref = NULL;
    char role[64] = "";
    char meta[192] = "";

    *out_blocked = false;
    if (!cfg || (!cfg->protect_passwords && !cfg->protect_payment_fields && !cfg->keep_non_text_untouched)) {
        return false;
    }
    sys = AXUIElementCreateSystemWide();
    if (!sys) return false;
    if (AXUIElementCopyAttributeValue(sys, kAXFocusedUIElementAttribute, (CFTypeRef *)&focused) == kAXErrorSuccess && focused) {
        if (AXUIElementCopyAttributeValue(focused, kAXRoleAttribute, &role_ref) == kAXErrorSuccess && role_ref) {
            if (CFGetTypeID(role_ref) == CFStringGetTypeID()) {
                CFStringGetCString((CFStringRef)role_ref, role, sizeof(role), kCFStringEncodingUTF8);
            }
            CFRelease(role_ref);
        }
        if (cfg->protect_passwords && strcmp(role, "AXSecureTextField") == 0) {
            *out_blocked = true;
        }
        if (!*out_blocked && cfg->keep_non_text_untouched && role[0] != '\0') {
            if (strcmp(role, "AXButton") == 0 || strcmp(role, "AXMenuItem") == 0 ||
                strcmp(role, "AXCheckBox") == 0 || strcmp(role, "AXRadioButton") == 0 ||
                strcmp(role, "AXRow") == 0 || strcmp(role, "AXOutline") == 0 ||
                strcmp(role, "AXImage") == 0) {
                *out_blocked = true;
            }
        }
        if (!*out_blocked && cfg->protect_payment_fields) {
            if (AXUIElementCopyAttributeValue(focused, kAXDescriptionAttribute, &desc_ref) == kAXErrorSuccess && desc_ref) {
                if (CFGetTypeID(desc_ref) == CFStringGetTypeID()) {
                    CFStringGetCString((CFStringRef)desc_ref, meta, sizeof(meta), kCFStringEncodingUTF8);
                }
                CFRelease(desc_ref);
            }
            if (meta[0] != '\0' && (mac_icontains(meta, "card") || mac_icontains(meta, "cvv") ||
                                    mac_icontains(meta, "iban") || mac_icontains(meta, "otp") ||
                                    mac_icontains(meta, "password") || mac_icontains(meta, "pin"))) {
                *out_blocked = true;
            }
        }
        CFRelease(focused);
    }
    CFRelease(sys);
    return true;
}

static kh_key_t mac_keycode_to_kh(CGKeyCode kc) {
    switch (kc) {
        case kVK_ANSI_Q: return KH_KEY_Q; case kVK_ANSI_W: return KH_KEY_W; case kVK_ANSI_E: return KH_KEY_E;
        case kVK_ANSI_R: return KH_KEY_R; case kVK_ANSI_T: return KH_KEY_T; case kVK_ANSI_Y: return KH_KEY_Y;
        case kVK_ANSI_U: return KH_KEY_U; case kVK_ANSI_I: return KH_KEY_I; case kVK_ANSI_O: return KH_KEY_O;
        case kVK_ANSI_P: return KH_KEY_P; case kVK_ANSI_LeftBracket: return KH_KEY_LBRACKET; case kVK_ANSI_RightBracket: return KH_KEY_RBRACKET;
        case kVK_ANSI_A: return KH_KEY_A; case kVK_ANSI_S: return KH_KEY_S; case kVK_ANSI_D: return KH_KEY_D;
        case kVK_ANSI_F: return KH_KEY_F; case kVK_ANSI_G: return KH_KEY_G; case kVK_ANSI_H: return KH_KEY_H;
        case kVK_ANSI_J: return KH_KEY_J; case kVK_ANSI_K: return KH_KEY_K; case kVK_ANSI_L: return KH_KEY_L;
        case kVK_ANSI_Semicolon: return KH_KEY_SEMICOLON; case kVK_ANSI_Quote: return KH_KEY_APOSTROPHE; case kVK_ANSI_Grave: return KH_KEY_GRAVE;
        case kVK_ANSI_Backslash: return KH_KEY_BACKSLASH;
        case kVK_ANSI_Z: return KH_KEY_Z; case kVK_ANSI_X: return KH_KEY_X; case kVK_ANSI_C: return KH_KEY_C;
        case kVK_ANSI_V: return KH_KEY_V; case kVK_ANSI_B: return KH_KEY_B; case kVK_ANSI_N: return KH_KEY_N;
        case kVK_ANSI_M: return KH_KEY_M; case kVK_ANSI_Comma: return KH_KEY_COMMA; case kVK_ANSI_Period: return KH_KEY_PERIOD;
        case kVK_ANSI_Slash: return KH_KEY_SLASH;
        case kVK_ANSI_1: return KH_KEY_1; case kVK_ANSI_2: return KH_KEY_2; case kVK_ANSI_3: return KH_KEY_3;
        case kVK_ANSI_4: return KH_KEY_4; case kVK_ANSI_5: return KH_KEY_5; case kVK_ANSI_6: return KH_KEY_6;
        case kVK_ANSI_7: return KH_KEY_7; case kVK_ANSI_8: return KH_KEY_8; case kVK_ANSI_9: return KH_KEY_9;
        case kVK_ANSI_0: return KH_KEY_0; case kVK_ANSI_Minus: return KH_KEY_MINUS; case kVK_ANSI_Equal: return KH_KEY_EQUAL;
        case kVK_Space: return KH_KEY_SPACE; case kVK_Return: return KH_KEY_ENTER;
        case kVK_Tab: return KH_KEY_TAB; case kVK_Delete: return KH_KEY_BACKSPACE;
        case kVK_Escape: return KH_KEY_ESCAPE; case kVK_CapsLock: return KH_KEY_CAPSLOCK;
        case kVK_LeftArrow: return KH_KEY_LEFT; case kVK_RightArrow: return KH_KEY_RIGHT;
        case kVK_UpArrow: return KH_KEY_UP; case kVK_DownArrow: return KH_KEY_DOWN;
        case kVK_Home: return KH_KEY_HOME; case kVK_End: return KH_KEY_END;
        case kVK_ForwardDelete: return KH_KEY_DELETE;
        case kVK_F15: return KH_KEY_PAUSE;
        default: return KH_KEY_NONE;
    }
}

static void mac_send_utf8(const char *utf8) {
    UniChar u16[512];
    size_t n = 0;
    const char *p = utf8;
    CGEventSourceRef src;

    if (!utf8 || utf8[0] == '\0') return;
    while (*p && n + 2 < 512) {
        uint32_t cp = 0;
        size_t adv = kh_utf8_decode(p, strlen(p), &cp);
        if (adv == 0) break;
        p += adv;
        if (cp <= 0xFFFF) {
            u16[n++] = (UniChar)cp;
        } else {
            cp -= 0x10000;
            u16[n++] = (UniChar)(0xD800 + (cp >> 10));
            u16[n++] = (UniChar)(0xDC00 + (cp & 0x3FF));
        }
    }
    if (n == 0) return;

    src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    {
        CGEventRef down = CGEventCreateKeyboardEvent(src, 0, true);
        CGEventRef up = CGEventCreateKeyboardEvent(src, 0, false);
        CGEventKeyboardSetUnicodeString(down, (UniCharCount)n, u16);
        CGEventKeyboardSetUnicodeString(up, (UniCharCount)n, u16);
        CGEventSetIntegerValueField(down, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
        CGEventSetIntegerValueField(up, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
        CFRelease(down);
        CFRelease(up);
    }
    if (src) CFRelease(src);
}

static void mac_send_cmd_key(CGKeyCode kc) {
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    CGEventRef down = CGEventCreateKeyboardEvent(src, kc, true);
    CGEventRef up = CGEventCreateKeyboardEvent(src, kc, false);
    CGEventSetFlags(down, kCGEventFlagMaskCommand);
    CGEventSetFlags(up, kCGEventFlagMaskCommand);
    CGEventSetIntegerValueField(down, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
    CGEventSetIntegerValueField(up, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
    CGEventPost(kCGHIDEventTap, down);
    CGEventPost(kCGHIDEventTap, up);
    CFRelease(down);
    CFRelease(up);
    if (src) CFRelease(src);
}

static bool mac_clipboard_get(char *out, size_t cap) {
    FILE *fp;
    size_t total = 0;
    if (!out || cap < 2) return false;
    out[0] = '\0';
    fp = popen("pbpaste", "r");
    if (!fp) return false;
    while (total + 1 < cap) {
        size_t n = fread(out + total, 1, cap - 1 - total, fp);
        if (n == 0) break;
        total += n;
    }
    out[total] = '\0';
    return pclose(fp) == 0;
}

static void mac_clipboard_set(const char *text) {
    FILE *fp = popen("pbcopy", "w");
    if (!fp) return;
    if (text && text[0] != '\0') fwrite(text, 1, strlen(text), fp);
    pclose(fp);
}

static void mac_convert_selection(kh_platform_t *plat, bool smart_non_dict, bool add_exception_only) {
    static const char k_sentinel[] = "__KHIYAR_CLIP_SENTINEL_9F3A__";
    char orig_clip[4096];
    char sel[4096];
    char out[4096];
    bool had_orig = mac_clipboard_get(orig_clip, sizeof(orig_clip));
    struct timespec ts = { 0, 60000000L }; /* 60ms */

    mac_clipboard_set(k_sentinel);
    mac_send_cmd_key(kVK_ANSI_C);
    nanosleep(&ts, NULL);
    if (!mac_clipboard_get(sel, sizeof(sel)) || sel[0] == '\0' || strcmp(sel, k_sentinel) == 0) {
        if (had_orig) mac_clipboard_set(orig_clip);
        else mac_clipboard_set("");
        return;
    }

    if (add_exception_only) {
        if (plat->cb.on_add_exception) plat->cb.on_add_exception(sel, plat->user);
        if (had_orig) mac_clipboard_set(orig_clip);
        return;
    }

    {
        kh_lang_t target = KH_LANG_UNKNOWN;
        pthread_mutex_lock(&plat->lock);
        if (smart_non_dict) {
            kh_engine_convert_selection_smart(plat->engine, sel, true, out, sizeof(out), &target);
        } else {
            kh_engine_convert_selection(plat->engine, sel, out, sizeof(out), &target);
        }
        pthread_mutex_unlock(&plat->lock);

        if (out[0] != '\0' && strcmp(sel, out) != 0) {
            mac_clipboard_set(out);
            mac_send_cmd_key(kVK_ANSI_V);
            nanosleep(&ts, NULL);
            if (plat->config.auto_switch_layout && target != KH_LANG_UNKNOWN) {
                mac_switch_input_source(target);
            }
            if (plat->cb.on_lang_changed && target != KH_LANG_UNKNOWN) {
                plat->cb.on_lang_changed(target, plat->user);
            }
        }
    }
    if (had_orig) mac_clipboard_set(orig_clip);
}

static void mac_send_replacement(const kh_action_t *act) {
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    int i;
    for (i = 0; i < act->backspace_count; i++) {
        CGEventRef down = CGEventCreateKeyboardEvent(src, kVK_Delete, true);
        CGEventRef up = CGEventCreateKeyboardEvent(src, kVK_Delete, false);
        CGEventSetIntegerValueField(down, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
        CGEventSetIntegerValueField(up, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
        CFRelease(down);
        CFRelease(up);
    }
    if (act->paragraph_dir == KH_PARA_RTL) mac_send_utf8("\xE2\x80\x8F");
    else if (act->paragraph_dir == KH_PARA_LTR) mac_send_utf8("\xE2\x80\x8E");
    mac_send_utf8(act->replacement);
    if (act->trailing_key == KH_KEY_ENTER || act->trailing_key == KH_KEY_TAB) {
        CGKeyCode tkc = (act->trailing_key == KH_KEY_ENTER) ? kVK_Return : kVK_Tab;
        CGEventRef down = CGEventCreateKeyboardEvent(src, tkc, true);
        CGEventRef up = CGEventCreateKeyboardEvent(src, tkc, false);
        CGEventSetIntegerValueField(down, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
        CGEventSetIntegerValueField(up, kCGEventSourceUserData, KH_MAC_INJECT_MAGIC);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
        CFRelease(down);
        CFRelease(up);
    }
    if (src) CFRelease(src);
}

static bool mac_hold_active(const kh_platform_t *plat, kh_hold_key_t hk) {
    switch (hk) {
        case KH_HOLD_RALT:   return plat->ralt_down;
        case KH_HOLD_RSHIFT: return plat->rshift_down;
        case KH_HOLD_RCTRL:  return plat->rctrl_down;
        case KH_HOLD_LALT:   return plat->lalt_down;
        default:             return false;
    }
}

static CGEventRef mac_event_tap_cb(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *refcon) {
    kh_platform_t *plat = (kh_platform_t *)refcon;
    (void)proxy;
    if (!plat) return event;

    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        if (plat->tap) CGEventTapEnable(plat->tap, true);
        return event;
    }
    if (type == kCGEventLeftMouseDown || type == kCGEventRightMouseDown) {
        pthread_mutex_lock(&plat->lock);
        kh_engine_reset(plat->engine);
        pthread_mutex_unlock(&plat->lock);
        return event;
    }
    if (type == kCGEventFlagsChanged) {
        CGKeyCode kc = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
        CGEventFlags flags = CGEventGetFlags(event);
        if (kc == kVK_Shift || kc == kVK_RightShift) {
            bool down = (flags & kCGEventFlagMaskShift) != 0;
            if (down) {
                if (kc == kVK_Shift) plat->lshift_down = true;
                else plat->rshift_down = true;
                plat->shift_other_key = false;
            } else {
                if (plat->config.enabled && plat->config.shift_lang_switch && !plat->shift_other_key) {
                    kh_lang_t target = (kc == kVK_Shift) ? KH_LANG_EN : KH_LANG_FA;
                    pthread_mutex_lock(&plat->lock);
                    kh_engine_set_active_lang(plat->engine, target);
                    kh_engine_reset(plat->engine);
                    pthread_mutex_unlock(&plat->lock);
                    if (plat->config.auto_switch_layout) mac_switch_input_source(target);
                    if (plat->cb.on_lang_changed) plat->cb.on_lang_changed(target, plat->user);
                }
                plat->lshift_down = false;
                plat->rshift_down = false;
            }
        } else if (kc == kVK_RightOption) {
            plat->ralt_down = (flags & kCGEventFlagMaskAlternate) != 0;
            plat->shift_other_key = true;
        } else if (kc == kVK_Option) {
            plat->lalt_down = (flags & kCGEventFlagMaskAlternate) != 0;
            plat->shift_other_key = true;
        } else if (kc == kVK_RightControl) {
            plat->rctrl_down = (flags & kCGEventFlagMaskControl) != 0;
            plat->shift_other_key = true;
        }
        return event;
    }
    if (type != kCGEventKeyDown) return event;

    plat->shift_other_key = true;

    if (CGEventGetIntegerValueField(event, kCGEventSourceUserData) == KH_MAC_INJECT_MAGIC) {
        return event;
    }
    if (plat->config.protect_passwords && IsSecureEventInputEnabled()) return event;

    {
        CGKeyCode kc = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
        CGEventFlags flags = CGEventGetFlags(event);
        kh_key_event_t ev;
        kh_action_t act;
        bool blocked = false;

        ev.key = mac_keycode_to_kh(kc);
        if (ev.key == KH_KEY_NONE) return event;
        ev.mods = KH_MOD_NONE;
        if (flags & kCGEventFlagMaskShift)      ev.mods |= KH_MOD_SHIFT;
        if (flags & kCGEventFlagMaskControl)    ev.mods |= KH_MOD_CTRL;
        if (flags & kCGEventFlagMaskAlternate)  ev.mods |= KH_MOD_ALT;
        if (flags & kCGEventFlagMaskCommand)    ev.mods |= KH_MOD_SUPER;
        if (flags & kCGEventFlagMaskAlphaShift) ev.mods |= KH_MOD_CAPS;
        if (mac_hold_active(plat, plat->config.english_hold_key)) ev.mods |= KH_MOD_HOLD_EN;
        if (mac_hold_active(plat, plat->config.persian_hold_key)) ev.mods |= KH_MOD_HOLD_FA;
        ev.codepoint = 0;

        /* Reset engine on frontmost application switch (e.g. Cmd+Tab). */
        {
            char front_app[128];
            if (kh_mac_frontmost_app_name(front_app, sizeof(front_app)) &&
                strcmp(front_app, plat->last_front_app) != 0) {
                snprintf(plat->last_front_app, sizeof(plat->last_front_app), "%s", front_app);
                pthread_mutex_lock(&plat->lock);
                kh_engine_reset(plat->engine);
                pthread_mutex_unlock(&plat->lock);
            }
        }

        /* Pause/Resume works globally even while paused */
        if (kh_hotkey_matches(plat->config.hk_pause_resume, ev.key, ev.mods)) {
            if (plat->cb.on_tray_toggle) plat->cb.on_tray_toggle(plat->user);
            return NULL;
        }
        if (!plat->config.enabled) return event;
        if (mac_is_excluded_app(&plat->config)) return event;
        mac_ax_check_guards(&plat->config, &blocked);
        if (blocked) return event;

        if (kh_hotkey_matches(plat->config.hk_convert_selection, ev.key, ev.mods) ||
            (ev.key == KH_KEY_PAUSE && (ev.mods & KH_MOD_SHIFT))) {
            mac_convert_selection(plat, false, false);
            return NULL;
        }
        if (kh_hotkey_matches(plat->config.hk_convert_non_dict, ev.key, ev.mods)) {
            mac_convert_selection(plat, true, false);
            return NULL;
        }
        if (kh_hotkey_matches(plat->config.hk_add_selected_dict, ev.key, ev.mods)) {
            mac_convert_selection(plat, false, true);
            return NULL;
        }
        if (kh_hotkey_matches(plat->config.hk_undo_last, ev.key, ev.mods)) {
            pthread_mutex_lock(&plat->lock);
            act = kh_engine_undo_last(plat->engine, plat->config.learn_from_undo);
            pthread_mutex_unlock(&plat->lock);
            if (act.learned_exception[0] != '\0' && plat->cb.on_add_exception) {
                plat->cb.on_add_exception(act.learned_exception, plat->user);
            }
            if (act.kind == KH_ACTION_REPLACE) {
                mac_send_replacement(&act);
                return NULL;
            }
        }

        pthread_mutex_lock(&plat->lock);
        act = kh_engine_on_key_at(plat->engine, ev, mac_now_ms());
        pthread_mutex_unlock(&plat->lock);

        if (act.learned_exception[0] != '\0' && plat->cb.on_add_exception) {
            plat->cb.on_add_exception(act.learned_exception, plat->user);
        }

        if (act.kind == KH_ACTION_INSERT_CHAR) {
            mac_send_utf8(act.replacement);
            return NULL;
        }
        if (act.kind == KH_ACTION_SWITCH_LANG) {
            if (plat->config.auto_switch_layout) mac_switch_input_source(act.to_lang);
            if (plat->cb.on_lang_changed) plat->cb.on_lang_changed(act.to_lang, plat->user);
            return act.swallow_trigger ? NULL : event;
        }
        if (act.kind == KH_ACTION_REPLACE) {
            mac_send_replacement(&act);
            if (plat->config.auto_switch_layout && act.switch_layout && act.to_lang != KH_LANG_UNKNOWN) {
                mac_switch_input_source(act.to_lang);
            }
            if (plat->cb.on_conversion) plat->cb.on_conversion(&act, plat->user);
            return NULL;
        }
    }
    return event;
}

static void mac_tray_event_bridge(int screen_x, int screen_y, int kind, void *user) {
    kh_platform_t *plat = (kh_platform_t *)user;
    if (!plat) return;
    if (kind == 0) {
        if (plat->cb.on_tray_menu) plat->cb.on_tray_menu(screen_x, screen_y, plat->user);
        else if (plat->cb.on_tray_show) plat->cb.on_tray_show(plat->user);
    } else if (kind == 1) {
        kh_platform_show_from_tray(plat);
        if (plat->cb.on_tray_show) plat->cb.on_tray_show(plat->user);
    }
}

static void *mac_thread_main(void *arg) {
    kh_platform_t *plat = (kh_platform_t *)arg;
    CGEventMask mask = CGEventMaskBit(kCGEventKeyDown) |
                       CGEventMaskBit(kCGEventFlagsChanged) |
                       CGEventMaskBit(kCGEventLeftMouseDown) |
                       CGEventMaskBit(kCGEventRightMouseDown);
    plat->tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                 kCGEventTapOptionDefault, mask, mac_event_tap_cb, plat);
    if (!plat->tap) return NULL;
    {
        CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, plat->tap, 0);
        plat->runloop = CFRunLoopGetCurrent();
        CFRunLoopAddSource(plat->runloop, src, kCFRunLoopCommonModes);
        CGEventTapEnable(plat->tap, true);
        CFRunLoopRun();
        CFRelease(src);
    }
    CFRelease(plat->tap);
    plat->tap = NULL;
    return NULL;
}

kh_platform_t *kh_platform_start(kh_engine_t *engine, const kh_config_t *cfg,
                                 void *native_window,
                                 const kh_platform_callbacks_t *cb, void *user) {
    kh_platform_t *plat = (kh_platform_t *)calloc(1, sizeof(kh_platform_t));
    char exe_dir[512];
    char icon_path[640] = "";
    if (!plat) return NULL;
    pthread_mutex_init(&plat->lock, NULL);
    plat->engine = engine;
    if (cfg) plat->config = *cfg;
    if (cb) plat->cb = *cb;
    plat->user = user;
    plat->native_window = native_window;
    plat->running = 1;

    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        snprintf(icon_path, sizeof(icon_path), "%s/assets/icons/khiyar.png", exe_dir);
    }
    plat->status_item = kh_mac_status_item_start(icon_path, mac_tray_event_bridge, plat);
    pthread_create(&plat->thread, NULL, mac_thread_main, plat);
    return plat;
}

void kh_platform_stop(kh_platform_t *plat) {
    if (!plat) return;
    plat->running = 0;
    if (plat->runloop) CFRunLoopStop(plat->runloop);
    pthread_join(plat->thread, NULL);
    kh_mac_status_item_stop(plat->status_item);
    plat->status_item = NULL;
    pthread_mutex_destroy(&plat->lock);
    free(plat);
}

void kh_platform_sync_config(kh_platform_t *plat, const kh_config_t *cfg) {
    if (!plat || !cfg) return;
    pthread_mutex_lock(&plat->lock);
    plat->config = *cfg;
    kh_engine_update_config(plat->engine, cfg);
    if (plat->engine && plat->engine->dict) {
        kh_config_apply_exceptions_to_dict(cfg, plat->engine->dict);
    }
    pthread_mutex_unlock(&plat->lock);
}

void kh_platform_lock(kh_platform_t *plat) {
    if (plat) pthread_mutex_lock(&plat->lock);
}

void kh_platform_unlock(kh_platform_t *plat) {
    if (plat) pthread_mutex_unlock(&plat->lock);
}

void kh_platform_set_enabled(kh_platform_t *plat, bool enabled) {
    if (!plat) return;
    pthread_mutex_lock(&plat->lock);
    plat->config.enabled = enabled;
    plat->engine->config.enabled = enabled;
    if (!enabled) kh_engine_reset(plat->engine);
    pthread_mutex_unlock(&plat->lock);
}

void kh_platform_hide_to_tray(kh_platform_t *plat) {
    if (!plat) return;
    kh_mac_window_set_visible(plat->native_window, false);
}

static int g_mac_lock_fd = -1;

bool kh_platform_acquire_single_instance(void) {
    char dir[512];
    char lock_path[640];
    struct flock fl;
    int fd;
    if (g_mac_lock_fd >= 0) return true;
    if (!kh_platform_config_dir(dir, sizeof(dir))) snprintf(dir, sizeof(dir), "/tmp");
    snprintf(lock_path, sizeof(lock_path), "%s/khiyar.lock", dir);
    fd = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (fd < 0) return true;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;
    if (fcntl(fd, F_SETLK, &fl) != 0) {
        close(fd);
        kh_mac_activate_existing_instance();
        return false;
    }
    g_mac_lock_fd = fd;
    return true;
}

void kh_platform_release_single_instance(void) {
    if (g_mac_lock_fd >= 0) {
        struct flock fl;
        memset(&fl, 0, sizeof(fl));
        fl.l_type = F_UNLCK;
        fl.l_whence = SEEK_SET;
        (void)fcntl(g_mac_lock_fd, F_SETLK, &fl);
        close(g_mac_lock_fd);
        g_mac_lock_fd = -1;
    }
}

void kh_platform_show_from_tray(kh_platform_t *plat) {
    if (!plat) return;
    kh_mac_window_set_visible(plat->native_window, true);
}

void kh_platform_center_window(void *native_window) {
    kh_mac_window_center(native_window);
}

#endif /* __APPLE__ */

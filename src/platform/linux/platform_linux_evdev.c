#if defined(__linux__) && defined(KHIYAR_LINUX_EVDEV)

#define _POSIX_C_SOURCE 200809L

#include "platform_linux_common.h"
#include "khiyar/utf8.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

struct kh_platform {
    kh_engine_t *engine;
    kh_config_t config;
    kh_platform_callbacks_t cb;
    void *user;
    void *native_window;
    pthread_mutex_t lock;
    pthread_t thread;
    volatile int running;
    int uinput_fd;
    kh_linux_sni_t *sni;
};

const char *kh_platform_backend_name(void) {
    return "Linux evdev + uinput (Experimental + SNI Tray)";
}

bool kh_platform_password_guard_supported(void) {
    return false;
}

bool kh_platform_config_dir(char *out, size_t out_cap) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[512];
    if (!out || out_cap == 0) return false;
    if (xdg && xdg[0] != '\0') snprintf(dir, sizeof(dir), "%s/khiyar", xdg);
    else if (home && home[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/.config", home);
        mkdir(dir, 0700);
        snprintf(dir, sizeof(dir), "%s/.config/khiyar", home);
    } else {
        snprintf(out, out_cap, ".");
        return true;
    }
    mkdir(dir, 0700);
    snprintf(out, out_cap, "%s", dir);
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
    ssize_t n;
    char *slash;
    if (!out || out_cap == 0) return false;
    n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) { snprintf(out, out_cap, "."); return false; }
    buf[n] = '\0';
    slash = strrchr(buf, '/');
    if (slash) *slash = '\0';
    snprintf(out, out_cap, "%s", buf);
    return true;
}

static bool autostart_path(char *out, size_t cap) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[512];
    if (xdg && xdg[0] != '\0') snprintf(dir, sizeof(dir), "%s/autostart", xdg);
    else if (home && home[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/.config", home);
        mkdir(dir, 0700);
        snprintf(dir, sizeof(dir), "%s/.config/autostart", home);
    } else return false;
    mkdir(dir, 0700);
    snprintf(out, cap, "%s/khiyar.desktop", dir);
    return true;
}

bool kh_platform_set_autostart(bool enabled) {
    char path[640];
    if (!autostart_path(path, sizeof(path))) return false;
    if (enabled) {
        char exe[1024];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        FILE *fp;
        if (n > 0) exe[n] = '\0';
        else snprintf(exe, sizeof(exe), "khiyar");
        fp = fopen(path, "w");
        if (!fp) return false;
        fprintf(fp, "[Desktop Entry]\nType=Application\nName=Khiyar\nIcon=khiyar\nExec=\"%s\" --tray\n", exe);
        fclose(fp);
        return true;
    }
    remove(path);
    return true;
}

bool kh_platform_get_autostart(void) {
    char path[640];
    FILE *fp;
    if (!autostart_path(path, sizeof(path))) return false;
    fp = fopen(path, "r");
    if (!fp) return false;
    fclose(fp);
    return true;
}

static kh_key_t evdev_to_kh(unsigned short code) {
    switch (code) {
        case KEY_Q: return KH_KEY_Q; case KEY_W: return KH_KEY_W; case KEY_E: return KH_KEY_E;
        case KEY_R: return KH_KEY_R; case KEY_T: return KH_KEY_T; case KEY_Y: return KH_KEY_Y;
        case KEY_U: return KH_KEY_U; case KEY_I: return KH_KEY_I; case KEY_O: return KH_KEY_O;
        case KEY_P: return KH_KEY_P; case KEY_LEFTBRACE: return KH_KEY_LBRACKET; case KEY_RIGHTBRACE: return KH_KEY_RBRACKET;
        case KEY_A: return KH_KEY_A; case KEY_S: return KH_KEY_S; case KEY_D: return KH_KEY_D;
        case KEY_F: return KH_KEY_F; case KEY_G: return KH_KEY_G; case KEY_H: return KH_KEY_H;
        case KEY_J: return KH_KEY_J; case KEY_K: return KH_KEY_K; case KEY_L: return KH_KEY_L;
        case KEY_SEMICOLON: return KH_KEY_SEMICOLON; case KEY_APOSTROPHE: return KH_KEY_APOSTROPHE; case KEY_GRAVE: return KH_KEY_GRAVE;
        case KEY_BACKSLASH: return KH_KEY_BACKSLASH;
        case KEY_Z: return KH_KEY_Z; case KEY_X: return KH_KEY_X; case KEY_C: return KH_KEY_C;
        case KEY_V: return KH_KEY_V; case KEY_B: return KH_KEY_B; case KEY_N: return KH_KEY_N;
        case KEY_M: return KH_KEY_M; case KEY_COMMA: return KH_KEY_COMMA; case KEY_DOT: return KH_KEY_PERIOD;
        case KEY_SLASH: return KH_KEY_SLASH;
        case KEY_1: return KH_KEY_1; case KEY_2: return KH_KEY_2; case KEY_3: return KH_KEY_3;
        case KEY_4: return KH_KEY_4; case KEY_5: return KH_KEY_5; case KEY_6: return KH_KEY_6;
        case KEY_7: return KH_KEY_7; case KEY_8: return KH_KEY_8; case KEY_9: return KH_KEY_9;
        case KEY_0: return KH_KEY_0; case KEY_MINUS: return KH_KEY_MINUS; case KEY_EQUAL: return KH_KEY_EQUAL;
        case KEY_SPACE: return KH_KEY_SPACE; case KEY_ENTER: return KH_KEY_ENTER;
        case KEY_TAB: return KH_KEY_TAB; case KEY_BACKSPACE: return KH_KEY_BACKSPACE;
        case KEY_ESC: return KH_KEY_ESCAPE; case KEY_CAPSLOCK: return KH_KEY_CAPSLOCK;
        case KEY_PAUSE: return KH_KEY_PAUSE;
        case KEY_LEFT: return KH_KEY_LEFT; case KEY_RIGHT: return KH_KEY_RIGHT;
        case KEY_UP: return KH_KEY_UP; case KEY_DOWN: return KH_KEY_DOWN;
        case KEY_HOME: return KH_KEY_HOME; case KEY_END: return KH_KEY_END;
        case KEY_DELETE: return KH_KEY_DELETE;
        default: return KH_KEY_NONE;
    }
}

static void emit_key(int fd, unsigned short code, int val) {
    struct input_event ev;
    if (fd < 0) return;
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_KEY;
    ev.code = code;
    ev.value = val;
    if (write(fd, &ev, sizeof(ev)) < 0) return;
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_SYN;
    ev.code = SYN_REPORT;
    if (write(fd, &ev, sizeof(ev)) < 0) return;
}

static void tap_key(int fd, unsigned short code) {
    emit_key(fd, code, 1);
    emit_key(fd, code, 0);
}

static unsigned short hex_digit_to_key(char c) {
    switch (c) {
        case '0': return KEY_0; case '1': return KEY_1; case '2': return KEY_2; case '3': return KEY_3;
        case '4': return KEY_4; case '5': return KEY_5; case '6': return KEY_6; case '7': return KEY_7;
        case '8': return KEY_8; case '9': return KEY_9;
        case 'a': case 'A': return KEY_A; case 'b': case 'B': return KEY_B; case 'c': case 'C': return KEY_C;
        case 'd': case 'D': return KEY_D; case 'e': case 'E': return KEY_E; case 'f': case 'F': return KEY_F;
        default: return 0;
    }
}

static void emit_utf8_via_uinput(int fd, const char *utf8) {
    const char *p = utf8;
    if (fd < 0 || !utf8) return;
    while (*p) {
        uint32_t cp = 0;
        size_t adv = kh_utf8_decode(p, strlen(p), &cp);
        if (adv == 0) break;
        p += adv;
        if (cp == ' ') {
            tap_key(fd, KEY_SPACE);
        } else if (cp == '\n') {
            tap_key(fd, KEY_ENTER);
        } else {
            char hex[16];
            int i;
            snprintf(hex, sizeof(hex), "%x", (unsigned int)cp);
            emit_key(fd, KEY_LEFTCTRL, 1);
            emit_key(fd, KEY_LEFTSHIFT, 1);
            tap_key(fd, KEY_U);
            emit_key(fd, KEY_LEFTSHIFT, 0);
            emit_key(fd, KEY_LEFTCTRL, 0);
            for (i = 0; hex[i]; i++) {
                unsigned short k = hex_digit_to_key(hex[i]);
                if (k) tap_key(fd, k);
            }
            tap_key(fd, KEY_SPACE);
        }
    }
}

static int create_uinput_keyboard(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    struct uinput_setup usetup;
    unsigned short k;
    if (fd < 0) return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (k = 1; k < 248; k++) {
        ioctl(fd, UI_SET_KEYBIT, k);
    }
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = 0x1234;
    usetup.id.product = 0x5678;
    snprintf(usetup.name, sizeof(usetup.name), "Khiyar Virtual Keyboard");
    if (ioctl(fd, UI_DEV_SETUP, &usetup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int find_first_keyboard_device(void) {
    DIR *dir = opendir("/dev/input");
    struct dirent *ent;
    if (!dir) return -1;
    while ((ent = readdir(dir)) != NULL) {
        char path[256];
        int fd;
        unsigned long evbits = 0;
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        if (ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), &evbits) >= 0 && (evbits & (1UL << EV_KEY))) {
            unsigned long keybits[(KEY_MAX + 63) / 64];
            memset(keybits, 0, sizeof(keybits));
            if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits) >= 0 &&
                (keybits[KEY_Q / (8 * sizeof(unsigned long))] & (1UL << (KEY_Q % (8 * sizeof(unsigned long)))))) {
                closedir(dir);
                return fd;
            }
        }
        close(fd);
    }
    closedir(dir);
    return -1;
}

static bool hold_matches(kh_hold_key_t hk, bool ralt, bool rshift, bool rctrl, bool lalt) {
    switch (hk) {
        case KH_HOLD_RALT:   return ralt;
        case KH_HOLD_RSHIFT: return rshift;
        case KH_HOLD_RCTRL:  return rctrl;
        case KH_HOLD_LALT:   return lalt;
        default:             return false;
    }
}

static void *evdev_thread_main(void *arg) {
    kh_platform_t *plat = (kh_platform_t *)arg;
    int kb_fd = find_first_keyboard_device();
    uint32_t mods = 0;
    bool ralt = false, lalt = false, rshift = false, lshift = false, rctrl = false;
    bool shift_other = false;
    if (kb_fd < 0) return NULL;

    while (plat->running) {
        struct input_event ie;
        ssize_t n = read(kb_fd, &ie, sizeof(ie));
        if (n != (ssize_t)sizeof(ie)) {
            struct timespec ts = { 0, 5000000L };
            nanosleep(&ts, NULL);
            continue;
        }
        if (ie.type != EV_KEY) continue;
        if (ie.code == KEY_LEFTSHIFT || ie.code == KEY_RIGHTSHIFT) {
            if (ie.code == KEY_LEFTSHIFT) lshift = (ie.value != 0);
            else rshift = (ie.value != 0);
            if (ie.value) {
                mods |= KH_MOD_SHIFT;
                shift_other = false;
            } else {
                if (!lshift && !rshift) mods &= ~KH_MOD_SHIFT;
                if (plat->config.enabled && plat->config.shift_lang_switch && !shift_other) {
                    kh_lang_t target = (ie.code == KEY_LEFTSHIFT) ? KH_LANG_EN : KH_LANG_FA;
                    pthread_mutex_lock(&plat->lock);
                    kh_engine_set_active_lang(plat->engine, target);
                    kh_engine_reset(plat->engine);
                    pthread_mutex_unlock(&plat->lock);
                    if (plat->config.auto_switch_layout) kh_linux_switch_layout(target);
                    if (plat->cb.on_lang_changed) plat->cb.on_lang_changed(target, plat->user);
                }
            }
            continue;
        }
        if (ie.code == KEY_LEFTCTRL || ie.code == KEY_RIGHTCTRL) {
            if (ie.code == KEY_RIGHTCTRL) rctrl = (ie.value != 0);
            if (ie.value) mods |= KH_MOD_CTRL; else mods &= ~KH_MOD_CTRL;
            shift_other = true;
            continue;
        }
        if (ie.code == KEY_LEFTALT || ie.code == KEY_RIGHTALT) {
            if (ie.code == KEY_RIGHTALT) ralt = (ie.value != 0);
            else lalt = (ie.value != 0);
            if (ie.value) mods |= KH_MOD_ALT; else mods &= ~KH_MOD_ALT;
            shift_other = true;
            continue;
        }
        if (ie.code == KEY_LEFTMETA || ie.code == KEY_RIGHTMETA) {
            if (ie.value) mods |= KH_MOD_SUPER; else mods &= ~KH_MOD_SUPER;
            shift_other = true;
            continue;
        }
        if (ie.value == 1) {
            kh_key_t k = evdev_to_kh(ie.code);
            shift_other = true;
            if (k != KH_KEY_NONE) {
                kh_key_event_t ev;
                kh_action_t act;
                ev.key = k;
                ev.mods = mods;
                if (hold_matches(plat->config.english_hold_key, ralt, rshift, rctrl, lalt)) {
                    ev.mods |= KH_MOD_HOLD_EN;
                }
                if (hold_matches(plat->config.persian_hold_key, ralt, rshift, rctrl, lalt)) {
                    ev.mods |= KH_MOD_HOLD_FA;
                }
                ev.codepoint = 0;

                if (kh_hotkey_matches(plat->config.hk_pause_resume, ev.key, ev.mods)) {
                    if (plat->cb.on_tray_toggle) plat->cb.on_tray_toggle(plat->user);
                    continue;
                }
                if (!plat->config.enabled || kh_linux_is_excluded_app(&plat->config)) continue;

                pthread_mutex_lock(&plat->lock);
                act = kh_engine_on_key_at(plat->engine, ev, kh_linux_now_ms());
                pthread_mutex_unlock(&plat->lock);

                if (act.learned_exception[0] != '\0' && plat->cb.on_add_exception) {
                    plat->cb.on_add_exception(act.learned_exception, plat->user);
                }

                if (act.kind == KH_ACTION_REPLACE && plat->uinput_fd >= 0) {
                    /* Experimental non-grabbing evdev: printable trigger keys already reached the app. */
                    bool trigger_printed = !act.manual && act.trailing_key == KH_KEY_NONE &&
                                           (ev.key == KH_KEY_SPACE || ev.key == KH_KEY_PERIOD ||
                                            ev.key == KH_KEY_SLASH || ev.key == KH_KEY_1);
                    int bs = act.backspace_count + (trigger_printed ? 1 : 0);
                    int i;
                    for (i = 0; i < bs; i++) {
                        tap_key(plat->uinput_fd, KEY_BACKSPACE);
                    }
                    emit_utf8_via_uinput(plat->uinput_fd, act.replacement);
                    if (plat->config.auto_switch_layout && act.switch_layout && act.to_lang != KH_LANG_UNKNOWN) {
                        kh_linux_switch_layout(act.to_lang);
                    }
                    if (plat->cb.on_conversion) plat->cb.on_conversion(&act, plat->user);
                } else if (act.kind == KH_ACTION_INSERT_CHAR && plat->uinput_fd >= 0) {
                    emit_utf8_via_uinput(plat->uinput_fd, act.replacement);
                }
            }
        }
    }
    close(kb_fd);
    return NULL;
}

kh_platform_t *kh_platform_start(kh_engine_t *engine, const kh_config_t *cfg,
                                 void *native_window,
                                 const kh_platform_callbacks_t *cb, void *user) {
    kh_platform_t *plat = (kh_platform_t *)calloc(1, sizeof(kh_platform_t));
    if (!plat) return NULL;
    pthread_mutex_init(&plat->lock, NULL);
    plat->engine = engine;
    if (cfg) plat->config = *cfg;
    if (cb) plat->cb = *cb;
    plat->user = user;
    plat->native_window = native_window;
    plat->uinput_fd = create_uinput_keyboard();
    plat->sni = kh_linux_tray_start(cb, user);
    plat->running = 1;
    pthread_create(&plat->thread, NULL, evdev_thread_main, plat);
    return plat;
}

void kh_platform_stop(kh_platform_t *plat) {
    if (!plat) return;
    plat->running = 0;
    pthread_join(plat->thread, NULL);
    kh_linux_tray_stop(plat->sni);
    plat->sni = NULL;
    if (plat->uinput_fd >= 0) {
        ioctl(plat->uinput_fd, UI_DEV_DESTROY);
        close(plat->uinput_fd);
        plat->uinput_fd = -1;
    }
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
    kh_linux_x11_set_visible(plat->native_window, false);
}

bool kh_platform_acquire_single_instance(void) {
    return kh_linux_acquire_single_instance();
}

void kh_platform_release_single_instance(void) {
    kh_linux_release_single_instance();
}

void kh_platform_show_from_tray(kh_platform_t *plat) {
    if (!plat) return;
    kh_linux_x11_set_visible(plat->native_window, true);
}

void kh_platform_center_window(void *native_window) {
    (void)native_window;
}

#endif /* __linux__ && KHIYAR_LINUX_EVDEV */

#if defined(__linux__) && !defined(KHIYAR_LINUX_EVDEV)

#define _POSIX_C_SOURCE 200809L

#include "platform_linux_common.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef KHIYAR_HAVE_IBUS
#include <ibus.h>
#endif

struct kh_platform {
    kh_engine_t *engine;
    kh_config_t config;
    kh_platform_callbacks_t cb;
    void *user;
    void *native_window;
    pthread_mutex_t lock;
    pthread_t thread;
    bool running;
    bool shift_tap_left;
    bool shift_tap_right;
    bool shift_other_key;
    kh_linux_sni_t *sni;
#ifdef KHIYAR_HAVE_IBUS
    IBusBus *bus;
    IBusFactory *factory;
#endif
};

const char *kh_platform_backend_name(void) {
#ifdef KHIYAR_HAVE_IBUS
    return "Linux IBus Engine (X11 & Wayland + SNI Tray)";
#else
    return "Linux Portable Core (install libibus-1.0-dev for live IBus IME)";
#endif
}

bool kh_platform_password_guard_supported(void) {
#ifdef KHIYAR_HAVE_IBUS
    return true;
#else
    return false;
#endif
}

bool kh_platform_config_dir(char *out, size_t out_cap) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[512];
    if (!out || out_cap == 0) return false;
    if (xdg && xdg[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/khiyar", xdg);
    } else if (home && home[0] != '\0') {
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
    if (n <= 0) {
        snprintf(out, out_cap, ".");
        return false;
    }
    buf[n] = '\0';
    slash = strrchr(buf, '/');
    if (slash) *slash = '\0';
    snprintf(out, out_cap, "%s", buf);
    return true;
}

static bool autostart_file_path(char *out, size_t cap) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[512];
    if (xdg && xdg[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/autostart", xdg);
    } else if (home && home[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/.config", home);
        mkdir(dir, 0700);
        snprintf(dir, sizeof(dir), "%s/.config/autostart", home);
    } else {
        return false;
    }
    mkdir(dir, 0700);
    snprintf(out, cap, "%s/khiyar.desktop", dir);
    return true;
}

bool kh_platform_set_autostart(bool enabled) {
    char path[640];
    if (!autostart_file_path(path, sizeof(path))) return false;
    if (enabled) {
        char exe[1024];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        FILE *fp;
        if (n > 0) exe[n] = '\0';
        else snprintf(exe, sizeof(exe), "khiyar");
        fp = fopen(path, "w");
        if (!fp) return false;
        fprintf(fp,
                "[Desktop Entry]\n"
                "Type=Application\n"
                "Name=Khiyar\n"
                "Comment=Smart Persian/English Typing Assistant\n"
                "Icon=khiyar\n"
                "Exec=\"%s\" --tray\n"
                "X-GNOME-Autostart-enabled=true\n",
                exe);
        fclose(fp);
        return true;
    } else {
        remove(path);
        return true;
    }
}

bool kh_platform_get_autostart(void) {
    char path[640];
    FILE *fp;
    if (!autostart_file_path(path, sizeof(path))) return false;
    fp = fopen(path, "r");
    if (!fp) return false;
    fclose(fp);
    return true;
}

#ifdef KHIYAR_HAVE_IBUS

static kh_platform_t *g_ibus_plat = NULL;

static kh_key_t linux_keycode_to_kh(guint kc) {
    switch (kc) {
        case 16: return KH_KEY_Q; case 17: return KH_KEY_W; case 18: return KH_KEY_E;
        case 19: return KH_KEY_R; case 20: return KH_KEY_T; case 21: return KH_KEY_Y;
        case 22: return KH_KEY_U; case 23: return KH_KEY_I; case 24: return KH_KEY_O;
        case 25: return KH_KEY_P; case 26: return KH_KEY_LBRACKET; case 27: return KH_KEY_RBRACKET;
        case 30: return KH_KEY_A; case 31: return KH_KEY_S; case 32: return KH_KEY_D;
        case 33: return KH_KEY_F; case 34: return KH_KEY_G; case 35: return KH_KEY_H;
        case 36: return KH_KEY_J; case 37: return KH_KEY_K; case 38: return KH_KEY_L;
        case 39: return KH_KEY_SEMICOLON; case 40: return KH_KEY_APOSTROPHE; case 41: return KH_KEY_GRAVE;
        case 43: return KH_KEY_BACKSLASH;
        case 44: return KH_KEY_Z; case 45: return KH_KEY_X; case 46: return KH_KEY_C;
        case 47: return KH_KEY_V; case 48: return KH_KEY_B; case 49: return KH_KEY_N;
        case 50: return KH_KEY_M; case 51: return KH_KEY_COMMA; case 52: return KH_KEY_PERIOD;
        case 53: return KH_KEY_SLASH;
        case 2:  return KH_KEY_1; case 3:  return KH_KEY_2; case 4:  return KH_KEY_3;
        case 5:  return KH_KEY_4; case 6:  return KH_KEY_5; case 7:  return KH_KEY_6;
        case 8:  return KH_KEY_7; case 9:  return KH_KEY_8; case 10: return KH_KEY_9;
        case 11: return KH_KEY_0; case 12: return KH_KEY_MINUS; case 13: return KH_KEY_EQUAL;
        case 57: return KH_KEY_SPACE;
        case 28: return KH_KEY_ENTER;
        case 15: return KH_KEY_TAB;
        case 14: return KH_KEY_BACKSPACE;
        case 1:  return KH_KEY_ESCAPE;
        case 58: return KH_KEY_CAPSLOCK;
        case 119: return KH_KEY_PAUSE;
        case 102: return KH_KEY_HOME;
        case 103: return KH_KEY_UP;
        case 105: return KH_KEY_LEFT;
        case 106: return KH_KEY_RIGHT;
        case 107: return KH_KEY_END;
        case 108: return KH_KEY_DOWN;
        case 111: return KH_KEY_DELETE;
        default: return KH_KEY_NONE;
    }
}

typedef struct {
    IBusEngine parent;
    guint purpose;
} KhiyarIBusEngine;

typedef struct {
    IBusEngineClass parent;
} KhiyarIBusEngineClass;

G_DEFINE_TYPE(KhiyarIBusEngine, khiyar_ibus_engine, IBUS_TYPE_ENGINE)

static void khiyar_ibus_set_content_type(IBusEngine *engine, guint purpose, guint hints) {
    KhiyarIBusEngine *self = (KhiyarIBusEngine *)engine;
    (void)hints;
    self->purpose = purpose;
    if (purpose == IBUS_INPUT_PURPOSE_PASSWORD || purpose == IBUS_INPUT_PURPOSE_PIN) {
        if (g_ibus_plat) {
            pthread_mutex_lock(&g_ibus_plat->lock);
            kh_engine_reset(g_ibus_plat->engine);
            pthread_mutex_unlock(&g_ibus_plat->lock);
        }
    }
}

static void khiyar_ibus_focus_out(IBusEngine *engine) {
    (void)engine;
    if (g_ibus_plat) {
        pthread_mutex_lock(&g_ibus_plat->lock);
        kh_engine_reset(g_ibus_plat->engine);
        pthread_mutex_unlock(&g_ibus_plat->lock);
    }
}

static bool ibus_handle_clipboard_selection(IBusEngine *engine, kh_platform_t *plat, bool smart_non_dict) {
    char saved[4096];
    char converted[4096];
    kh_lang_t target = KH_LANG_UNKNOWN;
    if (!kh_linux_primary_selection_get(saved, sizeof(saved)) || saved[0] == '\0') return false;
    pthread_mutex_lock(&plat->lock);
    if (smart_non_dict) {
        kh_engine_convert_selection_smart(plat->engine, saved, true, converted, sizeof(converted), &target);
    } else {
        kh_engine_convert_selection(plat->engine, saved, converted, sizeof(converted), &target);
    }
    pthread_mutex_unlock(&plat->lock);
    if (converted[0] == '\0' || strcmp(saved, converted) == 0) return false;
    ibus_engine_commit_text(engine, ibus_text_new_from_string(converted));
    if (plat->config.auto_switch_layout && target != KH_LANG_UNKNOWN) {
        kh_linux_switch_layout(target);
    }
    if (plat->cb.on_lang_changed && target != KH_LANG_UNKNOWN) {
        plat->cb.on_lang_changed(target, plat->user);
    }
    return true;
}

static gboolean khiyar_ibus_process_key(IBusEngine *engine, guint keyval, guint keycode, guint state) {
    KhiyarIBusEngine *self = (KhiyarIBusEngine *)engine;
    kh_platform_t *plat = g_ibus_plat;
    kh_key_event_t ev;
    kh_action_t act;
    bool is_release = (state & IBUS_RELEASE_MASK) != 0;

    if (!plat) return FALSE;

    /* Left/Right Shift tap language switching (evdev keycodes 42=LShift, 54=RShift) */
    if (keycode == 42 || keycode == 54) {
        if (!is_release) {
            if (keycode == 42) plat->shift_tap_left = true;
            else plat->shift_tap_right = true;
            plat->shift_other_key = false;
        } else {
            if (plat->config.enabled && plat->config.shift_lang_switch && !plat->shift_other_key) {
                kh_lang_t target = (keycode == 42) ? KH_LANG_EN : KH_LANG_FA;
                pthread_mutex_lock(&plat->lock);
                kh_engine_set_active_lang(plat->engine, target);
                kh_engine_reset(plat->engine);
                pthread_mutex_unlock(&plat->lock);
                if (plat->config.auto_switch_layout) kh_linux_switch_layout(target);
                if (plat->cb.on_lang_changed) plat->cb.on_lang_changed(target, plat->user);
            }
            if (keycode == 42) plat->shift_tap_left = false;
            else plat->shift_tap_right = false;
        }
        return FALSE;
    }
    if (!is_release) {
        plat->shift_other_key = true;
    } else {
        return FALSE;
    }

    if (plat->config.protect_passwords &&
        (self->purpose == IBUS_INPUT_PURPOSE_PASSWORD || self->purpose == IBUS_INPUT_PURPOSE_PIN)) {
        return FALSE;
    }
    if (plat->config.protect_payment_fields &&
        (self->purpose == IBUS_INPUT_PURPOSE_DIGITS || self->purpose == IBUS_INPUT_PURPOSE_NUMBER)) {
        return FALSE;
    }
    if (kh_linux_is_excluded_app(&plat->config)) {
        return FALSE;
    }

    ev.key = linux_keycode_to_kh(keycode);
    if (ev.key == KH_KEY_NONE) return FALSE;
    ev.mods = KH_MOD_NONE;
    if (state & IBUS_SHIFT_MASK)   ev.mods |= KH_MOD_SHIFT;
    if (state & IBUS_CONTROL_MASK) ev.mods |= KH_MOD_CTRL;
    if (state & IBUS_MOD1_MASK)    ev.mods |= KH_MOD_ALT;
    if (state & IBUS_SUPER_MASK)   ev.mods |= KH_MOD_SUPER;
    if (state & IBUS_LOCK_MASK)    ev.mods |= KH_MOD_CAPS;
    if ((state & IBUS_MOD5_MASK) && plat->config.english_hold_key == KH_HOLD_RALT) {
        ev.mods |= KH_MOD_HOLD_EN;
    }
    if ((state & IBUS_MOD5_MASK) && plat->config.persian_hold_key == KH_HOLD_RALT) {
        ev.mods |= KH_MOD_HOLD_FA;
    }
    if ((state & IBUS_MOD1_MASK) && plat->config.english_hold_key == KH_HOLD_LALT) {
        ev.mods |= KH_MOD_HOLD_EN;
    }
    if ((state & IBUS_MOD1_MASK) && plat->config.persian_hold_key == KH_HOLD_LALT) {
        ev.mods |= KH_MOD_HOLD_FA;
    }
    ev.codepoint = ibus_keyval_to_unicode(keyval);

    /* Global Pause/Resume hotkey works even when paused */
    if (kh_hotkey_matches(plat->config.hk_pause_resume, ev.key, ev.mods)) {
        if (plat->cb.on_tray_toggle) plat->cb.on_tray_toggle(plat->user);
        return TRUE;
    }
    if (!plat->config.enabled) return FALSE;

    /* Selection / Smart Selection / Add-to-Exceptions hotkeys */
    if (kh_hotkey_matches(plat->config.hk_convert_selection, ev.key, ev.mods) ||
        (ev.key == KH_KEY_PAUSE && (ev.mods & KH_MOD_SHIFT))) {
        if (ibus_handle_clipboard_selection(engine, plat, false)) return TRUE;
    }
    if (kh_hotkey_matches(plat->config.hk_convert_non_dict, ev.key, ev.mods)) {
        if (ibus_handle_clipboard_selection(engine, plat, true)) return TRUE;
    }
    if (kh_hotkey_matches(plat->config.hk_add_selected_dict, ev.key, ev.mods)) {
        char word[128];
        if (kh_linux_primary_selection_get(word, sizeof(word)) && word[0] != '\0') {
            if (plat->cb.on_add_exception) plat->cb.on_add_exception(word, plat->user);
            return TRUE;
        }
    }
    if (kh_hotkey_matches(plat->config.hk_undo_last, ev.key, ev.mods)) {
        pthread_mutex_lock(&plat->lock);
        act = kh_engine_undo_last(plat->engine, plat->config.learn_from_undo);
        pthread_mutex_unlock(&plat->lock);
        if (act.learned_exception[0] != '\0' && plat->cb.on_add_exception) {
            plat->cb.on_add_exception(act.learned_exception, plat->user);
        }
        if (act.kind == KH_ACTION_REPLACE) {
            if (act.backspace_count > 0) {
                ibus_engine_delete_surrounding_text(engine, -act.backspace_count, (guint)act.backspace_count);
            }
            ibus_engine_commit_text(engine, ibus_text_new_from_string(act.replacement));
            if (act.trailing_key == KH_KEY_ENTER) {
                ibus_engine_forward_key_event(engine, 0xFF0Du, 28, 0);
            } else if (act.trailing_key == KH_KEY_TAB) {
                ibus_engine_forward_key_event(engine, 0xFF09u, 15, 0);
            }
            return TRUE;
        }
    }

    pthread_mutex_lock(&plat->lock);
    act = kh_engine_on_key_at(plat->engine, ev, kh_linux_now_ms());
    pthread_mutex_unlock(&plat->lock);

    if (act.learned_exception[0] != '\0' && plat->cb.on_add_exception) {
        plat->cb.on_add_exception(act.learned_exception, plat->user);
    }

    if (act.kind == KH_ACTION_INSERT_CHAR) {
        ibus_engine_commit_text(engine, ibus_text_new_from_string(act.replacement));
        return TRUE;
    }
    if (act.kind == KH_ACTION_SWITCH_LANG) {
        if (act.paragraph_dir == KH_PARA_RTL) {
            ibus_engine_commit_text(engine, ibus_text_new_from_string("\xE2\x80\x8F"));
        } else if (act.paragraph_dir == KH_PARA_LTR) {
            ibus_engine_commit_text(engine, ibus_text_new_from_string("\xE2\x80\x8E"));
        }
        if (plat->config.auto_switch_layout) kh_linux_switch_layout(act.to_lang);
        if (plat->cb.on_lang_changed) plat->cb.on_lang_changed(act.to_lang, plat->user);
        return act.swallow_trigger ? TRUE : FALSE;
    }
    if (act.kind == KH_ACTION_REPLACE) {
        if (act.backspace_count > 0) {
            ibus_engine_delete_surrounding_text(engine, -act.backspace_count, (guint)act.backspace_count);
        }
        if (act.paragraph_dir == KH_PARA_RTL) {
            ibus_engine_commit_text(engine, ibus_text_new_from_string("\xE2\x80\x8F"));
        } else if (act.paragraph_dir == KH_PARA_LTR) {
            ibus_engine_commit_text(engine, ibus_text_new_from_string("\xE2\x80\x8E"));
        }
        ibus_engine_commit_text(engine, ibus_text_new_from_string(act.replacement));
        if (act.trailing_key == KH_KEY_ENTER) {
            ibus_engine_forward_key_event(engine, 0xFF0Du, 28, 0);
        } else if (act.trailing_key == KH_KEY_TAB) {
            ibus_engine_forward_key_event(engine, 0xFF09u, 15, 0);
        }
        if (plat->config.auto_switch_layout && act.switch_layout && act.to_lang != KH_LANG_UNKNOWN) {
            kh_linux_switch_layout(act.to_lang);
        }
        if (plat->cb.on_conversion) {
            plat->cb.on_conversion(&act, plat->user);
        }
        return TRUE;
    }
    return FALSE;
}

static void khiyar_ibus_engine_class_init(KhiyarIBusEngineClass *klass) {
    IBusEngineClass *ec = IBUS_ENGINE_CLASS(klass);
    ec->process_key_event = khiyar_ibus_process_key;
    ec->set_content_type = khiyar_ibus_set_content_type;
    ec->focus_out = khiyar_ibus_focus_out;
}

static void khiyar_ibus_engine_init(KhiyarIBusEngine *self) {
    self->purpose = IBUS_INPUT_PURPOSE_FREE_FORM;
}

static void *ibus_thread_main(void *arg) {
    kh_platform_t *plat = (kh_platform_t *)arg;
    ibus_init();
    plat->bus = ibus_bus_new();
    if (!plat->bus || !ibus_bus_is_connected(plat->bus)) {
        return NULL;
    }
    plat->factory = ibus_factory_new(ibus_bus_get_connection(plat->bus));
    ibus_factory_add_engine(plat->factory, "khiyar", khiyar_ibus_engine_get_type());
    ibus_bus_request_name(plat->bus, "org.freedesktop.IBus.Khiyar", 0);
    ibus_main();
    return NULL;
}

#endif /* KHIYAR_HAVE_IBUS */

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
    plat->running = true;

    plat->sni = kh_linux_tray_start(cb, user);
#ifdef KHIYAR_HAVE_IBUS
    g_ibus_plat = plat;
    pthread_create(&plat->thread, NULL, ibus_thread_main, plat);
#endif
    return plat;
}

void kh_platform_stop(kh_platform_t *plat) {
    if (!plat) return;
    plat->running = false;
#ifdef KHIYAR_HAVE_IBUS
    ibus_quit();
    pthread_join(plat->thread, NULL);
    g_ibus_plat = NULL;
#endif
    kh_linux_tray_stop(plat->sni);
    plat->sni = NULL;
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

#endif /* __linux__ && !KHIYAR_LINUX_EVDEV */

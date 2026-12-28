#ifndef KHIYAR_PLATFORM_H
#define KHIYAR_PLATFORM_H

#include "khiyar/engine.h"
#include "khiyar/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kh_platform kh_platform_t;

typedef struct kh_platform_callbacks {
    void (*on_conversion)(const kh_action_t *action, void *user);
    void (*on_lang_changed)(kh_lang_t lang, void *user);
    void (*on_add_exception)(const char *word, void *user);
    void (*on_tray_show)(void *user);
    void (*on_tray_menu)(int screen_x, int screen_y, void *user);
    void (*on_tray_toggle)(void *user);
    void (*on_tray_quit)(void *user);
} kh_platform_callbacks_t;

/* Human-readable name of the compiled platform backend. */
const char *kh_platform_backend_name(void);

/* True when the platform backend can detect password fields natively. */
bool kh_platform_password_guard_supported(void);

/* Resolve default per-user config directory and config file path. */
bool kh_platform_config_dir(char *out, size_t out_cap);
bool kh_platform_default_config_path(char *out, size_t out_cap);

/* Resolve directory containing the running executable. */
bool kh_platform_exe_dir(char *out, size_t out_cap);

/* Register or unregister launch-at-login (Windows HKCU Run / Linux XDG autostart / macOS LaunchAgent). */
bool kh_platform_set_autostart(bool enabled);
bool kh_platform_get_autostart(void);

/* Single-instance guard: returns true if this is the only running instance;
 * otherwise signals the existing instance to come to the foreground and returns false. */
bool kh_platform_acquire_single_instance(void);
void kh_platform_release_single_instance(void);

/* Start OS keyboard hook / IME bridge + optional tray icon. */
kh_platform_t *kh_platform_start(kh_engine_t *engine, const kh_config_t *cfg,
                                 void *native_window,
                                 const kh_platform_callbacks_t *cb, void *user);

void kh_platform_stop(kh_platform_t *plat);
void kh_platform_sync_config(kh_platform_t *plat, const kh_config_t *cfg);
void kh_platform_lock(kh_platform_t *plat);
void kh_platform_unlock(kh_platform_t *plat);
void kh_platform_set_enabled(kh_platform_t *plat, bool enabled);
void kh_platform_hide_to_tray(kh_platform_t *plat);
void kh_platform_show_from_tray(kh_platform_t *plat);
void kh_platform_center_window(void *native_window);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_PLATFORM_H */

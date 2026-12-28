#ifndef KHIYAR_FONT_MANAGER_H
#define KHIYAR_FONT_MANAGER_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KH_MAX_BROWSER_TARGETS 8

typedef enum kh_browser_kind {
    KH_BROWSER_CHROME   = 0,
    KH_BROWSER_EDGE     = 1,
    KH_BROWSER_BRAVE    = 2,
    KH_BROWSER_CHROMIUM = 3,
    KH_BROWSER_FIREFOX  = 4
} kh_browser_kind_t;

typedef struct kh_browser_target {
    kh_browser_kind_t kind;
    char id[32];
    char display_name[64];
    char config_file[512];   /* Chromium Preferences or Firefox user.js */
    char backup_file[512];
    bool detected;
    bool has_backup;
    char current_font[64];
} kh_browser_target_t;

/* Detect installed Chromium-based browsers and Firefox profiles on Windows/Linux/macOS.
 * Returns number of targets written (up to max_targets). */
int kh_fonts_detect_browsers(const char *backup_dir, kh_browser_target_t *out, int max_targets);

/* Apply a Persian font family (e.g. "Vazirmatn") to the specified browser with automatic backup. */
bool kh_fonts_apply_browser(kh_browser_target_t *target, const char *font_family, char *err_buf, size_t err_cap);

/* Restore the original backed-up browser font config. */
bool kh_fonts_restore_browser(kh_browser_target_t *target, char *err_buf, size_t err_cap);

/* Install bundled Vazirmatn TTF fonts for the current user (no admin privileges required). */
bool kh_fonts_install_vazirmatn_user(const char *assets_fonts_dir, char *msg_buf, size_t msg_cap);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_FONT_MANAGER_H */

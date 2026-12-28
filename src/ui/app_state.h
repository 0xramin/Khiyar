#ifndef KHIYAR_APP_STATE_H
#define KHIYAR_APP_STATE_H

#include <cui/cui.h>
#include <cui/cui_app.h>

#include "khiyar/config.h"
#include "khiyar/diagnostics.h"
#include "khiyar/dict.h"
#include "khiyar/engine.h"
#include "khiyar/font_manager.h"
#include "khiyar/platform.h"
#include "khiyar/types.h"
#include "khiyar/updater.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef CRITICAL_SECTION kh_mutex_t;
static inline void kh_mutex_init(kh_mutex_t *m)    { InitializeCriticalSection(m); }
static inline void kh_mutex_destroy(kh_mutex_t *m) { DeleteCriticalSection(m); }
static inline void kh_mutex_lock(kh_mutex_t *m)    { EnterCriticalSection(m); }
static inline void kh_mutex_unlock(kh_mutex_t *m)  { LeaveCriticalSection(m); }
#else
#include <pthread.h>
typedef pthread_mutex_t kh_mutex_t;
static inline void kh_mutex_init(kh_mutex_t *m)    { pthread_mutex_init(m, NULL); }
static inline void kh_mutex_destroy(kh_mutex_t *m) { pthread_mutex_destroy(m); }
static inline void kh_mutex_lock(kh_mutex_t *m)    { pthread_mutex_lock(m); }
static inline void kh_mutex_unlock(kh_mutex_t *m)  { pthread_mutex_unlock(m); }
#endif

typedef struct kh_app_state {
    cui_app *app;
    kh_dict_t dict;
    kh_config_t cfg;
    kh_engine_t engine;
    kh_platform_t *platform;
    char config_dir[512];
    char config_path[512];

    /* UI navigation: 0=Dashboard, 1=Typing, 2=Hotkeys, 3=Dictionary, 4=Fonts, 5=System */
    int section;
    bool fonts_loaded;
    bool font_found;
    bool logo_loaded;
    float logo_dpi;
    cui_texture logo_tex;    /* 36pt DPI-matched vector raster for Dashboard Hero */
    cui_texture logo_tex_sm; /* 20pt DPI-matched vector raster for Title Bar */
    bool dirty;
    bool sidebar_collapsed;
    bool mobile_nav_open;
    float drawer_anim_t;   /* 0.0 = closed, 1.0 = open overlay drawer on narrow windows */
    char rail_tip_text[96];
    int rail_hover_id;
    double rail_hover_start;
    double rail_tip_last_shown;
    float rail_tip_y;
    float rail_tip_t;
    bool rail_tip_active;
    bool update_banner_open;
    bool font_tip_open;

    /* Expandable card states in Typing settings */
    bool card_persian_open;
    bool card_context_open;
    bool card_learning_open;
    bool card_guards_open;

    /* Live Sandbox */
    char sandbox_in[256];
    char sandbox_out[512];
    int sandbox_conversions;

    /* Dictionary/Exclusions inputs & search filters */
    char new_exception[KH_MAX_ITEM_LEN];
    char new_app[KH_MAX_ITEM_LEN];
    char filter_exception[KH_MAX_ITEM_LEN];
    char filter_app[KH_MAX_ITEM_LEN];

    /* Browser Font Manager state */
    bool browsers_scanned;
    int browser_count;
    kh_browser_target_t browsers[KH_MAX_BROWSER_TARGETS];
    int selected_font_idx;
    cui_status font_install_status;

    /* GitHub Updater state */
    kh_update_info_t update_info;

    /* CUI interactive Log View buffer */
    cui_log_buffer log_buf;
    cui_log_line log_lines[256];
    char log_text[16384];
    int last_diag_synced;

    /* Shared state updated from background threads */
    kh_mutex_t state_lock;
    kh_lang_t active_lang;
    uint64_t total_conversions;
    uint64_t conv_to_fa;
    uint64_t conv_to_en;
    float spark_values[16];
    int spark_count;
    int history_count;
    kh_history_entry_t history[KH_MAX_HISTORY];
    char pending_exception[KH_MAX_ITEM_LEN];
    bool pending_quit;
    bool pending_toggle;
    bool pending_tray_menu;
    int tray_menu_x;
    int tray_menu_y;
    struct kh_tray_menu *tray_menu;
} kh_app_state_t;

static inline const char *kh_tr(const kh_app_state_t *s, const char *fa, const char *en) {
    return (s && s->cfg.ui_lang == KH_UI_FA) ? fa : en;
}

void kh_ui_load_persian_fonts(cui_ctx *ui, kh_app_state_t *s);
cui_texture kh_ui_rasterize_logo_svg(cui_ctx *ui, int px_size);
void kh_ui_load_logo(cui_ctx *ui, kh_app_state_t *s);
void kh_ui_draw_dashboard(cui_ctx *ui, kh_app_state_t *s);
void kh_ui_draw_settings(cui_ctx *ui, kh_app_state_t *s);
void kh_ui_draw_hotkeys(cui_ctx *ui, kh_app_state_t *s);
void kh_ui_draw_dictionary(cui_ctx *ui, kh_app_state_t *s);
void kh_ui_draw_fonts(cui_ctx *ui, kh_app_state_t *s);
void kh_ui_draw_system(cui_ctx *ui, kh_app_state_t *s);

void kh_app_save_and_sync(kh_app_state_t *s, cui_ctx *ui);
void kh_app_trigger_update_check(kh_app_state_t *s);
void kh_app_sync_logs(kh_app_state_t *s);

#endif /* KHIYAR_APP_STATE_H */

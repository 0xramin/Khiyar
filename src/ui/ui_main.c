#include "app_state.h"
#include "ui_tray_menu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void load_dictionaries(kh_dict_t *dict) {
    char exe_dir[512];
    char path[768];
    static const char *const k_rel[][2] = {
        { "assets/dicts/fa_lilak.txt", "fa" },
        { "assets/dicts/fa_freq.txt",  "fa_rank" },
        { "assets/dicts/en_words.txt", "en_rank" },
        { "../assets/dicts/fa_lilak.txt", "fa" },
        { "../assets/dicts/fa_freq.txt",  "fa_rank" },
        { "../assets/dicts/en_words.txt", "en_rank" },
        { "../../assets/dicts/fa_lilak.txt", "fa" },
        { "../../assets/dicts/fa_freq.txt",  "fa_rank" },
        { "../../assets/dicts/en_words.txt", "en_rank" }
    };
    size_t i;

    kh_dict_load_builtin_seed(dict);

    for (i = 0; i < sizeof(k_rel) / sizeof(k_rel[0]); i++) {
        uint32_t flags = (k_rel[i][1][0] == 'f') ? KH_WORD_FA : KH_WORD_EN;
        bool ranked = (strstr(k_rel[i][1], "rank") != NULL);
        kh_dict_load_file(dict, k_rel[i][0], flags, ranked);
    }

    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        static const char *const k_bases[] = { "assets", "../share/khiyar/assets" };
        for (i = 0; i < 2; i++) {
            snprintf(path, sizeof(path), "%s/%s/dicts/fa_lilak.txt", exe_dir, k_bases[i]);
            kh_dict_load_file(dict, path, KH_WORD_FA, false);
            snprintf(path, sizeof(path), "%s/%s/dicts/fa_freq.txt", exe_dir, k_bases[i]);
            kh_dict_load_file(dict, path, KH_WORD_FA, true);
            snprintf(path, sizeof(path), "%s/%s/dicts/en_words.txt", exe_dir, k_bases[i]);
            kh_dict_load_file(dict, path, KH_WORD_EN, true);
        }
    }
}

void kh_app_sync_logs(kh_app_state_t *s) {
    kh_diag_entry_t entries[KH_DIAG_MAX_ENTRIES];
    int count, i;
    if (!s) return;
    count = kh_diag_get_entries(entries, KH_DIAG_MAX_ENTRIES);
    if (count == s->last_diag_synced) return;
    s->last_diag_synced = count;

    cui_log_clear(&s->log_buf);
    for (i = count - 1; i >= 0; i--) {
        cui_log_level lvl = CUI_LOG_INFO;
        if (entries[i].level == KH_DIAG_WARN) lvl = CUI_LOG_WARN;
        else if (entries[i].level == KH_DIAG_ERROR) lvl = CUI_LOG_ERROR;
        cui_log_append(&s->log_buf, lvl, "[%s] %s", entries[i].component, entries[i].message);
    }
}

static void on_platform_conversion(const kh_action_t *act, void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s || !act) return;

    kh_mutex_lock(&s->state_lock);
    s->total_conversions++;
    if (act->to_lang == KH_LANG_FA) s->conv_to_fa++;
    else if (act->to_lang == KH_LANG_EN) s->conv_to_en++;

    if (s->spark_count < 16) {
        s->spark_values[s->spark_count++] = (float)s->total_conversions;
    } else {
        memmove(&s->spark_values[0], &s->spark_values[1], 15 * sizeof(float));
        s->spark_values[15] = (float)s->total_conversions;
    }

    if (s->history_count < KH_MAX_HISTORY) {
        s->history_count++;
    }
    if (s->history_count > 1) {
        memmove(&s->history[1], &s->history[0],
                (size_t)(s->history_count - 1) * sizeof(kh_history_entry_t));
    }
    snprintf(s->history[0].from_text, sizeof(s->history[0].from_text), "%s", act->original);
    snprintf(s->history[0].to_text, sizeof(s->history[0].to_text), "%s", act->replacement);
    s->history[0].from_lang = act->from_lang;
    s->history[0].to_lang = act->to_lang;
    s->history[0].manual = act->manual;
    s->history[0].seq = s->total_conversions;
    s->active_lang = act->to_lang;
    kh_mutex_unlock(&s->state_lock);

    if (s->app) cui_app_wake(s->app);
}

static void on_platform_lang_changed(kh_lang_t lang, void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s) return;
    kh_mutex_lock(&s->state_lock);
    s->active_lang = lang;
    kh_mutex_unlock(&s->state_lock);
    if (s->app) cui_app_wake(s->app);
}

static void on_platform_add_exception(const char *word, void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s || !word || word[0] == '\0') return;
    kh_mutex_lock(&s->state_lock);
    snprintf(s->pending_exception, sizeof(s->pending_exception), "%s", word);
    kh_mutex_unlock(&s->state_lock);
    if (s->app) cui_app_wake(s->app);
}

static void on_tray_show(void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (s && s->app) cui_app_wake(s->app);
}

static void on_tray_menu(int screen_x, int screen_y, void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s) return;
    kh_mutex_lock(&s->state_lock);
    s->pending_tray_menu = true;
    s->tray_menu_x = screen_x;
    s->tray_menu_y = screen_y;
    kh_mutex_unlock(&s->state_lock);
    if (s->app) cui_app_wake(s->app);
}

static void on_tray_toggle(void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s) return;
    kh_mutex_lock(&s->state_lock);
    s->pending_toggle = true;
    kh_mutex_unlock(&s->state_lock);
    if (s->app) cui_app_wake(s->app);
}

static void on_tray_quit(void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s) return;
    kh_mutex_lock(&s->state_lock);
    s->pending_quit = true;
    kh_mutex_unlock(&s->state_lock);
    if (s->app) cui_app_wake(s->app);
}

static void on_update_result(const kh_update_info_t *info, void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    if (!s || !info) return;
    kh_mutex_lock(&s->state_lock);
    s->update_info = *info;
    if (info->status == KH_UPDATE_AVAILABLE) {
        s->update_banner_open = true;
    }
    kh_mutex_unlock(&s->state_lock);
    if (s->app) cui_app_wake(s->app);
}

void kh_app_trigger_update_check(kh_app_state_t *s) {
    if (!s) return;
    kh_mutex_lock(&s->state_lock);
    memset(&s->update_info, 0, sizeof(s->update_info));
    s->update_info.status = KH_UPDATE_CHECKING;
    snprintf(s->update_info.current_version, sizeof(s->update_info.current_version), "%s", KH_VERSION_STRING);
    kh_mutex_unlock(&s->state_lock);
    kh_updater_check_async(s->cfg.github_repo, KH_VERSION_STRING, on_update_result, s);
}

void kh_app_save_and_sync(kh_app_state_t *s, cui_ctx *ui) {
    if (!s) return;
    if (s->platform) {
        kh_platform_sync_config(s->platform, &s->cfg);
    } else {
        kh_config_apply_exceptions_to_dict(&s->cfg, &s->dict);
        kh_engine_update_config(&s->engine, &s->cfg);
    }
    kh_config_save(&s->cfg, s->config_path);
    s->dirty = false;
    if (ui) {
        cui_toast(ui, kh_tr(s, "تنظیمات ذخیره شد", "Settings saved"), .tone = CUI_TONE_SUCCESS);
    }
}

static void handle_nav_shortcuts(cui_ctx *ui, kh_app_state_t *s) {
    int k;
    for (k = 0; k < 6; k++) {
        if (cui_shortcut(ui, CUI_MOD_PRIMARY, (cui_key)(CUI_KEY_1 + k))) {
            s->section = k;
            s->mobile_nav_open = false;
        }
    }
}

static void paint_drawer_scrim(cui_ctx *ui, cui_rect r, void *user) {
    float alpha = user ? *(const float *)user : 0.0f;
    if (alpha > 0.005f) {
        cui_color c = { 0, 0, 0, (uint8_t)(alpha * 110.0f + 0.5f) };
        cui_draw_rect(ui, r, CUI_CORNERS(0), c);
    }
}

static void check_rail_hover(cui_ctx *ui, int item_id, const char *tip_text,
                             int *found_id, float *hover_cy, const char **hover_label) {
    cui_rect r = cui_last_rect(ui);
    cui_vec2 m = cui_mouse_pos(ui);
    if (r.w > 0.0f && r.h > 0.0f &&
        m.x >= r.x && m.x <= r.x + r.w &&
        m.y >= r.y && m.y <= r.y + r.h) {
        *found_id = item_id;
        *hover_cy = r.y + r.h * 0.5f;
        *hover_label = tip_text;
    }
}

static void draw_compact_rail(cui_ctx *ui, kh_app_state_t *s,
                              const char **sections, const char *const *icons,
                              bool narrow,
                              float *out_rail_top_y,
                              int *found_id, float *hover_cy, const char **hover_label) {
    int i;
    cui_column(ui, .width = CUI_PX(58), .height = CUI_FILL,
               .bg = CUI_COLOR_SURFACE, .align = CUI_ALIGN_CENTER,
               .pad_y = 10, .pad_x = 8, .gap = 6) {
        if (cui_icon_button(ui, CUI_ICON_MENU,
                            .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_MD)) {
            if (narrow) s->mobile_nav_open = !s->mobile_nav_open;
            else s->sidebar_collapsed = false;
        }
        {
            cui_rect mr = cui_last_rect(ui);
            if (mr.h > 0.0f) *out_rail_top_y = mr.y - 10.0f;
        }
        check_rail_hover(ui, 1, kh_tr(s, "باز کردن منو", "Expand menu"), found_id, hover_cy, hover_label);
        cui_separator(ui);
        for (i = 0; i < 6; i++) {
            bool sel = (s->section == i);
            if (i == 3) {
                cui_gap(ui, 4);
                cui_separator(ui);
                cui_gap(ui, 4);
            }
            cui_push_id_int(ui, 200 + i);
            if (cui_icon_button(ui, icons[i],
                                .variant = sel ? CUI_BUTTON_SECONDARY : CUI_BUTTON_GHOST,
                                .size = CUI_SIZE_MD,
                                .selected = sel,
                                .color = sel ? CUI_COLOR_ACCENT : (cui_color){ 0, 0, 0, 0 })) {
                s->section = i;
                s->mobile_nav_open = false;
            }
            check_rail_hover(ui, 10 + i, sections[i], found_id, hover_cy, hover_label);
            cui_pop_id(ui);
        }
        cui_spacer(ui);
        cui_separator(ui);
        if (cui_icon_button(ui, s->cfg.enabled ? CUI_ICON_PAUSE : CUI_ICON_PLAY,
                            .variant = s->cfg.enabled ? CUI_BUTTON_SECONDARY : CUI_BUTTON_PRIMARY,
                            .size = CUI_SIZE_SM)) {
            s->cfg.enabled = !s->cfg.enabled;
            if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
            kh_app_save_and_sync(s, ui);
        }
        check_rail_hover(ui, 20,
                         s->cfg.enabled ? kh_tr(s, "توقف موقت موتور", "Pause Engine")
                                        : kh_tr(s, "فعال‌سازی موتور", "Enable Engine"),
                         found_id, hover_cy, hover_label);
        if (cui_icon_button(ui, CUI_ICON_LOG_OUT,
                            .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            cui_app_quit(s->app);
        }
        check_rail_hover(ui, 21, kh_tr(s, "خروج کامل", "Quit Khiyar"), found_id, hover_cy, hover_label);
    }
}

static void draw_nav_menu_contents(cui_ctx *ui, kh_app_state_t *s,
                                   const char **sections, const char *const *icons,
                                   const char *badge_conv, const char *badge_dict,
                                   const char *badge_browsers, const kh_update_info_t *upd_snap,
                                   bool is_overlay) {
    int prev_section = s->section;

    cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 8, .width = CUI_FILL, .pad_bottom = 4) {
        if (cui_icon_button(ui, CUI_ICON_MENU,
                            .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_MD,
                            .tooltip = kh_tr(s, "جمع کردن منو", "Collapse menu"))) {
            if (is_overlay) s->mobile_nav_open = false;
            else s->sidebar_collapsed = true;
        }
        cui_text(ui, kh_tr(s, "خیار", "Khiyar"), .font = CUI_FONT_MEDIUM, .size = 15);
    }
    cui_separator(ui);
    cui_gap(ui, 2);

    if (cui_nav_item(ui, sections[0], .icon = icons[0], .selected = (s->section == 0),
                     .badge = badge_conv[0] ? badge_conv : NULL, .group = "kh_nav")) s->section = 0;
    if (cui_nav_item(ui, sections[1], .icon = icons[1], .selected = (s->section == 1),
                     .group = "kh_nav")) s->section = 1;
    if (cui_nav_item(ui, sections[2], .icon = icons[2], .selected = (s->section == 2),
                     .group = "kh_nav")) s->section = 2;

    cui_nav_section(ui, kh_tr(s, "ابزارها و سیستم", "TOOLS & SYSTEM"));
    if (cui_nav_item(ui, sections[3], .icon = icons[3], .selected = (s->section == 3),
                     .badge = badge_dict, .group = "kh_nav")) s->section = 3;
    if (cui_nav_item(ui, sections[4], .icon = icons[4], .selected = (s->section == 4),
                     .badge = badge_browsers[0] ? badge_browsers : NULL, .group = "kh_nav")) s->section = 4;
    if (cui_nav_item(ui, sections[5], .icon = icons[5], .selected = (s->section == 5),
                     .badge = upd_snap->status == KH_UPDATE_AVAILABLE ? "NEW" : NULL,
                     .group = "kh_nav")) s->section = 5;

    if (is_overlay && s->section != prev_section) {
        s->mobile_nav_open = false;
    }

    cui_spacer(ui);
    cui_separator(ui);
    cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
        if (cui_button(ui,
                       s->cfg.enabled ? kh_tr(s, "توقف", "Pause")
                                      : kh_tr(s, "فعال‌سازی", "Enable"),
                       .icon = s->cfg.enabled ? CUI_ICON_PAUSE : CUI_ICON_PLAY,
                       .variant = s->cfg.enabled ? CUI_BUTTON_SECONDARY : CUI_BUTTON_PRIMARY,
                       .size = CUI_SIZE_SM, .width = CUI_FILL,
                       .tooltip = s->cfg.enabled ? kh_tr(s, "توقف موقت موتور خیار", "Pause Khiyar Engine")
                                                 : kh_tr(s, "فعال‌سازی موتور خیار", "Enable Khiyar Engine"))) {
            s->cfg.enabled = !s->cfg.enabled;
            if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
            kh_app_save_and_sync(s, ui);
        }
        if (cui_button(ui, kh_tr(s, "خروج", "Quit"),
                       .icon = CUI_ICON_LOG_OUT,
                       .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                       .tooltip = kh_tr(s, "خروج کامل از برنامه", "Quit Khiyar"))) {
            cui_app_quit(s->app);
        }
    }
}

static void render_frame(cui_ctx *ui, void *user) {
    kh_app_state_t *s = (kh_app_state_t *)user;
    const char *sections_fa[] = {
        "داشبورد", "تایپ و تبدیل", "شورتکات‌ها", "دیکشنری و استثناها", "فونت مرورگرها", "سیستم و آپدیت"
    };
    const char *sections_en[] = {
        "Dashboard", "Typing", "Hotkeys", "Dictionary", "Browser Fonts", "System & Updates"
    };
    const char *icons[] = {
        CUI_ICON_LAYOUT_DASHBOARD, CUI_ICON_SLIDERS_HORIZONTAL, CUI_ICON_KEYBOARD,
        CUI_ICON_BOOKMARK, CUI_ICON_TYPE, CUI_ICON_SETTINGS
    };
    const char **sections = (s->cfg.ui_lang == KH_UI_FA) ? sections_fa : sections_en;
    cui_direction dir = (s->cfg.ui_lang == KH_UI_FA) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR;
    bool narrow = cui_viewport_size(ui).x < 860.0f;
    float dt = cui_delta_time(ui);
    float target_drawer;
    float drawer_ease;
    bool do_toggle = false;
    bool do_quit = false;
    bool do_tray_menu = false;
    int tray_x = 0, tray_y = 0;
    char new_exc[KH_MAX_ITEM_LEN];
    kh_lang_t active_lang;
    uint64_t total_conv;
    kh_update_info_t upd_snap;
    char badge_conv[24], badge_dict[24], badge_browsers[24];

    kh_ui_load_persian_fonts(ui, s);
    kh_ui_load_logo(ui, s);
    kh_app_sync_logs(s);

    kh_mutex_lock(&s->state_lock);
    do_toggle = s->pending_toggle;
    do_quit = s->pending_quit;
    do_tray_menu = s->pending_tray_menu;
    tray_x = s->tray_menu_x;
    tray_y = s->tray_menu_y;
    s->pending_toggle = false;
    s->pending_quit = false;
    s->pending_tray_menu = false;
    snprintf(new_exc, sizeof(new_exc), "%s", s->pending_exception);
    s->pending_exception[0] = '\0';
    active_lang = s->active_lang;
    total_conv = s->total_conversions;
    upd_snap = s->update_info;
    kh_mutex_unlock(&s->state_lock);

    if (new_exc[0] != '\0') {
        if (kh_config_add_exception(&s->cfg, new_exc)) {
            kh_app_save_and_sync(s, NULL);
            cui_toast(ui, kh_tr(s, "کلمه به استثناها اضافه شد", "Added word to exceptions"), .tone = CUI_TONE_SUCCESS);
        }
    }
    if (do_toggle) {
        s->cfg.enabled = !s->cfg.enabled;
        if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
        kh_app_save_and_sync(s, NULL);
        kh_diag_log(KH_DIAG_INFO, "app", "Engine toggled -> %s", s->cfg.enabled ? "active" : "paused");
    }
    if (do_tray_menu && s->tray_menu) {
        kh_tray_menu_open(s->tray_menu, tray_x, tray_y);
    }
    if (s->tray_menu) {
        kh_tray_menu_tick(s->tray_menu);
    }
    if (do_quit) {
        cui_app_quit(s->app);
        return;
    }

    if (cui_app_close_requested(s->app)) {
        if (s->cfg.close_to_tray && s->platform) {
            kh_platform_hide_to_tray(s->platform);
        } else {
            cui_app_quit(s->app);
            return;
        }
    }

    badge_conv[0] = '\0';
    if (total_conv > 0) snprintf(badge_conv, sizeof(badge_conv), "%llu", (unsigned long long)total_conv);
    snprintf(badge_dict, sizeof(badge_dict), "%d", s->cfg.exception_count + s->cfg.excluded_app_count);
    badge_browsers[0] = '\0';
    if (s->browsers_scanned && s->browser_count > 0) snprintf(badge_browsers, sizeof(badge_browsers), "%d", s->browser_count);

    if (!narrow && s->mobile_nav_open) {
        s->mobile_nav_open = false;
    }
    if (s->mobile_nav_open && cui_key_pressed(ui, CUI_KEY_ESCAPE)) {
        s->mobile_nav_open = false;
    }

    target_drawer = (narrow && s->mobile_nav_open) ? 1.0f : 0.0f;
    if (dt <= 0.0f || dt > 0.05f) dt = 1.0f / 60.0f;
    if (s->drawer_anim_t < target_drawer) {
        s->drawer_anim_t += dt / 0.16f;
        if (s->drawer_anim_t > target_drawer) s->drawer_anim_t = target_drawer;
        cui_request_redraw(ui);
    } else if (s->drawer_anim_t > target_drawer) {
        s->drawer_anim_t -= dt / 0.13f;
        if (s->drawer_anim_t < target_drawer) s->drawer_anim_t = target_drawer;
        cui_request_redraw(ui);
    }
    {
        float u = 1.0f - s->drawer_anim_t;
        drawer_ease = 1.0f - u * u * u;
    }

    /* Root window shell: Title Bar (always LTR) + Optional Update Banner + Sidebar/Content + Status Bar */
    cui_column(ui, .direction = dir, .width = CUI_FILL, .height = CUI_FILL) {
        /* 1. Integrated Custom Title Bar — keep LTR even in Persian UI so window controls never flip */
        cui_box(ui, .direction = CUI_DIRECTION_LTR, .width = CUI_FILL) {
            cui_title_bar(ui, "khiyar_titlebar",
                          .icon = s->logo_tex_sm ? NULL : CUI_ICON_SPARKLES,
                          .title = s->logo_tex_sm ? NULL : "Khiyar") {
                if (s->logo_tex_sm) {
                    cui_image(ui, s->logo_tex_sm, .width = CUI_PX(20), .height = CUI_PX(20));
                    cui_text(ui, "Khiyar", .font = CUI_FONT_MEDIUM, .size = 13);
                    cui_gap(ui, 4);
                }
                cui_badge(ui, "v" KH_VERSION_STRING, .tone = CUI_TONE_ACCENT, .size = CUI_SIZE_SM);
                cui_spacer(ui);
                if (cui_icon_button(ui, CUI_ICON_GLOBE,
                                    .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                                    .tooltip = s->cfg.ui_lang == KH_UI_FA ? "Switch to English" : "تغییر به فارسی")) {
                    s->cfg.ui_lang = (s->cfg.ui_lang == KH_UI_FA) ? KH_UI_EN : KH_UI_FA;
                    kh_app_save_and_sync(s, NULL);
                }
                if (cui_theme_toggle(ui)) {
                    bool is_dark = (cui_get_theme_mode(ui) == CUI_THEME_DARK);
                    cui_app_follow_system_theme(s->app, false);
                    s->cfg.theme_mode = is_dark ? 2 : 1;
                    kh_app_save_and_sync(s, NULL);
                }
            }
        }

        /* 2. GitHub Update Announcement Banner */
        if (upd_snap.status == KH_UPDATE_AVAILABLE && s->update_banner_open) {
            char btxt[160];
            snprintf(btxt, sizeof(btxt), "%s v%s",
                     kh_tr(s, "نسخهٔ جدید خیار در گیت‌هاب منتشر شده است:", "A new Khiyar release is available on GitHub:"),
                     upd_snap.latest_version);
            if (cui_banner(ui, btxt, &s->update_banner_open,
                           .tone = CUI_TONE_SUCCESS, .icon = CUI_ICON_DOWNLOAD,
                           .action = kh_tr(s, "مشاهده و دانلود", "View Release"), .dismissible = true)) {
                if (upd_snap.download_url[0]) cui_app_open_url(upd_snap.download_url);
                else if (upd_snap.release_url[0]) cui_app_open_url(upd_snap.release_url);
            }
        }

        /* 3. Main Body (NavigationView: Collapsible Icon Rail + Content + Edge-Anchored Overlay Drawer) */
        cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL) {
            int rail_hover_id = 0;
            float rail_top_y = 0.0f;
            float rail_hover_cy = 0.0f;
            const char *rail_hover_label = NULL;

            /* Base Layer: Sidebar or Compact Icon Rail + Scrollable Content */
            cui_row(ui, .direction = dir, .width = CUI_FILL, .height = CUI_FILL) {
                if (!narrow && !s->sidebar_collapsed) {
                    cui_column(ui, .width = CUI_PX(232), .height = CUI_FILL,
                               .bg = CUI_COLOR_SURFACE, .pad_x = 10, .pad_y = 10, .gap = 4) {
                        draw_nav_menu_contents(ui, s, sections, icons,
                                               badge_conv, badge_dict, badge_browsers, &upd_snap, false);
                    }
                } else {
                    draw_compact_rail(ui, s, sections, icons, narrow,
                                      &rail_top_y, &rail_hover_id, &rail_hover_cy, &rail_hover_label);
                }
                cui_box(ui, .width = CUI_PX(1), .height = CUI_FILL, .bg = CUI_COLOR_BORDER) {}

                /* Scrollable Page Content */
                cui_scroll(ui, .id = "khiyar_main_scroll", .width = CUI_FILL, .height = CUI_FILL, .fade_edges = true) {
                    cui_column(ui, .width = CUI_FILL,
                               .pad_x = narrow ? 16 : 28,
                               .pad_top = narrow ? 14 : 18,
                               .pad_bottom = 32,
                               .gap = 14) {
                            if (s->section > 0) {
                                const char *crumbs[2];
                                crumbs[0] = kh_tr(s, "خیار", "Khiyar");
                                crumbs[1] = sections[s->section];
                                cui_column(ui, .gap = 4) {
                                    if (cui_breadcrumb(ui, crumbs, 2) == 0) s->section = 0;
                                    cui_heading(ui, sections[s->section], 2);
                                }
                            }

                            switch (s->section) {
                                case 0: kh_ui_draw_dashboard(ui, s); break;
                                case 1: kh_ui_draw_settings(ui, s); break;
                                case 2: kh_ui_draw_hotkeys(ui, s); break;
                                case 3: kh_ui_draw_dictionary(ui, s); break;
                                case 4: kh_ui_draw_fonts(ui, s); break;
                                default: kh_ui_draw_system(ui, s); break;
                            }

                            if (s->section == 1 || s->section == 2 || s->section == 3 || s->section == 5) {
                                cui_separator(ui);
                                cui_row(ui, .gap = 10, .justify = CUI_JUSTIFY_BETWEEN, .align = CUI_ALIGN_CENTER, .wrap = true, .width = CUI_FILL) {
                                    if (cui_hold_button(ui, kh_tr(s, "نگه دار برای بازگردانی پیش‌فرض", "Hold to Reset Defaults"),
                                                        .icon = CUI_ICON_ROTATE_CCW, .duration = 0.9f, .variant = CUI_BUTTON_GHOST)) {
                                        kh_config_set_defaults(&s->cfg);
                                        kh_app_save_and_sync(s, ui);
                                    }
                                    if (cui_button(ui, kh_tr(s, "ذخیره تغییرات", "Save Changes"),
                                                   .variant = CUI_BUTTON_PRIMARY,
                                                   .icon = CUI_ICON_CHECK,
                                                   .disabled = !s->dirty)) {
                                        kh_app_save_and_sync(s, ui);
                                    }
                                }
                            }
                        }
                }
            }

            /* Overlay Layer 1 (Narrow Windows): Smooth Edge-Anchored Drawer expanding right out of the Icon Rail */
            if (s->drawer_anim_t > 0.005f) {
                float panel_w = 58.0f + (242.0f - 58.0f) * drawer_ease;
                cui_row(ui, .direction = dir, .width = CUI_FILL, .height = CUI_FILL) {
                    cui_column(ui, .width = CUI_PX(panel_w), .height = CUI_FILL,
                               .bg = CUI_COLOR_SURFACE, .elevation = CUI_ELEVATION_FLOATING,
                               .clip = true, .pad_x = 10, .pad_y = 10, .gap = 4) {
                        cui_column(ui, .width = CUI_PX(222), .height = CUI_FILL, .gap = 4) {
                            draw_nav_menu_contents(ui, s, sections, icons,
                                                   badge_conv, badge_dict, badge_browsers, &upd_snap, true);
                        }
                    }
                    cui_box(ui, .width = CUI_PX(1), .height = CUI_FILL, .bg = CUI_COLOR_BORDER) {}
                    if (cui_canvas(ui, "kh_drawer_scrim", CUI_FILL, CUI_FILL,
                                   paint_drawer_scrim, &drawer_ease, sizeof(drawer_ease)).clicked) {
                        s->mobile_nav_open = false;
                    }
                }
            }

            /* Overlay Layer 2: Side-Anchored Tooltip with natural 0.55s cold / 0s warm delay,
             * vertically centered directly in front of the hovered Rail Icon */
            {
                double now = cui_time(ui);
                bool show_tip = false;
                if (rail_hover_id != 0 && rail_hover_label && s->drawer_anim_t <= 0.01f) {
                    if (s->rail_hover_id != rail_hover_id) {
                        s->rail_hover_id = rail_hover_id;
                        s->rail_hover_start = now;
                    }
                    {
                        bool warm = (s->rail_tip_last_shown > 0.0 && (now - s->rail_tip_last_shown) < 0.40);
                        double delay = warm ? 0.0 : 0.55;
                        if (now - s->rail_hover_start >= delay) {
                            show_tip = true;
                            s->rail_tip_last_shown = now;
                        } else {
                            cui_request_redraw(ui);
                        }
                    }
                } else {
                    s->rail_hover_id = 0;
                }

                if (show_tip) {
                    float target_y = (rail_hover_cy - rail_top_y) - 14.0f;
                    if (target_y < 4.0f) target_y = 4.0f;
                    snprintf(s->rail_tip_text, sizeof(s->rail_tip_text), "%s", rail_hover_label);
                    if (!s->rail_tip_active || s->rail_tip_t <= 0.02f) {
                        s->rail_tip_y = target_y;
                    } else {
                        s->rail_tip_y += (target_y - s->rail_tip_y) * 0.32f;
                        if ((target_y - s->rail_tip_y > 0.4f) || (s->rail_tip_y - target_y > 0.4f)) {
                            cui_request_redraw(ui);
                        } else {
                            s->rail_tip_y = target_y;
                        }
                    }
                    s->rail_tip_active = true;
                    if (s->rail_tip_t < 1.0f) {
                        s->rail_tip_t += dt / 0.14f;
                        if (s->rail_tip_t > 1.0f) s->rail_tip_t = 1.0f;
                        cui_request_redraw(ui);
                    }
                } else {
                    s->rail_tip_active = false;
                    if (s->rail_tip_t > 0.0f) {
                        s->rail_tip_t -= dt / 0.10f;
                        if (s->rail_tip_t < 0.0f) s->rail_tip_t = 0.0f;
                        cui_request_redraw(ui);
                    }
                }

                if (s->rail_tip_t > 0.01f && s->rail_tip_text[0] != '\0' && s->drawer_anim_t <= 0.01f) {
                    bool dark = (cui_get_theme_mode(ui) == CUI_THEME_DARK);
                    cui_color bg = dark ? cui_oklch(0.93f, 0.0f, 0.0f, s->rail_tip_t)
                                        : cui_oklch(0.20f, 0.0f, 0.0f, s->rail_tip_t);
                    cui_color fg = dark ? cui_oklch(0.18f, 0.0f, 0.0f, s->rail_tip_t)
                                        : cui_oklch(0.98f, 0.0f, 0.0f, s->rail_tip_t);
                    float gap_x = 66.0f + (1.0f - s->rail_tip_t) * 6.0f;
                    cui_row(ui, .direction = dir, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_START) {
                        cui_box(ui, .width = CUI_PX(gap_x)) {}
                        cui_column(ui, .height = CUI_FILL) {
                            if (s->rail_tip_y > 0.5f) {
                                cui_box(ui, .height = CUI_PX(s->rail_tip_y)) {}
                            }
                            cui_box(ui, .bg = bg, .radius = 6, .pad_y = 5, .pad_x = 10,
                                    .elevation = CUI_ELEVATION_RAISED) {
                                cui_text(ui, s->rail_tip_text, .font = CUI_FONT_MEDIUM, .size = 13, .color = fg);
                            }
                        }
                    }
                }
            }
        }

        /* 4. Native Bottom Status Bar */
        cui_status_bar(ui, "khiyar_statusbar") {
            char words_buf[48];
            if (cui_status_bar_item(ui,
                                    s->cfg.enabled ? kh_tr(s, "موتور فعال", "Engine Active")
                                                   : kh_tr(s, "موتور متوقف", "Engine Paused"),
                                    .icon = s->cfg.enabled ? CUI_ICON_ZAP : CUI_ICON_PAUSE,
                                    .tone = s->cfg.enabled ? CUI_TONE_SUCCESS : CUI_TONE_WARNING,
                                    .tooltip = kh_tr(s, "کلیک برای تغییر وضعیت", "Click to pause/resume"))) {
                s->cfg.enabled = !s->cfg.enabled;
                if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
                kh_app_save_and_sync(s, NULL);
            }
            cui_status_bar_text(ui, active_lang == KH_LANG_FA ? "FA" : "EN",
                                .icon = CUI_ICON_KEYBOARD, .tone = CUI_TONE_ACCENT);
            if (s->cfg.protect_passwords && kh_platform_password_guard_supported()) {
                cui_status_bar_text(ui, kh_tr(s, "محافظ رمز عبور فعال", "Password Guard ON"),
                                    .icon = CUI_ICON_SHIELD, .tone = CUI_TONE_TEAL);
            }
            cui_status_bar_spacer(ui);
            snprintf(words_buf, sizeof(words_buf), "%luK %s",
                     (unsigned long)((s->dict.fa_count + s->dict.en_count) / 1000),
                     kh_tr(s, "واژه", "words"));
            cui_status_bar_text(ui, words_buf, .icon = CUI_ICON_BOOKMARK);
        }
    }

    handle_nav_shortcuts(ui, s);
}

int main(int argc, char **argv) {
    static kh_app_state_t state;
    cui_app_desc desc;
    kh_platform_callbacks_t cbs;
    bool start_hidden = false;
    int start_section = 0;
    const char *tray_shot_path = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--hidden") == 0 || strcmp(argv[i], "--tray") == 0 ||
            strcmp(argv[i], "--ibus") == 0) {
            start_hidden = true;
        } else if (strcmp(argv[i], "--tab") == 0 && i + 1 < argc) {
            int t = atoi(argv[++i]);
            if (t >= 0 && t <= 5) start_section = t;
        } else if (strcmp(argv[i], "--screenshot-tray") == 0 && i + 1 < argc) {
            tray_shot_path = argv[++i];
        }
    }

    if (!tray_shot_path && !kh_platform_acquire_single_instance()) {
        return 0;
    }

    memset(&state, 0, sizeof(state));
    state.section = start_section;
    kh_mutex_init(&state.state_lock);
    state.active_lang = KH_LANG_EN;
    state.font_tip_open = true;
    state.card_persian_open = true;
    state.card_context_open = false;
    state.card_learning_open = false;
    state.card_guards_open = true;
    state.spark_values[0] = 0.0f;
    state.spark_values[1] = 0.0f;
    state.spark_count = 2;

    cui_log_init(&state.log_buf, state.log_lines, 256, state.log_text, sizeof(state.log_text));

    kh_platform_config_dir(state.config_dir, sizeof(state.config_dir));
    kh_diag_init(state.config_dir);

    kh_config_set_defaults(&state.cfg);
    if (kh_platform_default_config_path(state.config_path, sizeof(state.config_path))) {
        kh_config_load(&state.cfg, state.config_path);
    }
    state.cfg.autostart = kh_platform_get_autostart();

    if (!kh_dict_init(&state.dict, 131072)) {
        return 1;
    }
    load_dictionaries(&state.dict);
    kh_diag_log(KH_DIAG_INFO, "dict", "Loaded %lu FA + %lu EN words",
                (unsigned long)state.dict.fa_count, (unsigned long)state.dict.en_count);
    kh_config_apply_exceptions_to_dict(&state.cfg, &state.dict);
    kh_engine_init(&state.engine, &state.dict, &state.cfg);

    snprintf(state.sandbox_in, sizeof(state.sandbox_in), "sghl fh git ;hv ld ;kl");
    state.sandbox_conversions = kh_engine_process_text(
        &state.engine, state.sandbox_in, KH_LANG_UNKNOWN,
        state.sandbox_out, sizeof(state.sandbox_out));

    if (tray_shot_path) {
        bool ok = kh_tray_menu_export_png(&state, tray_shot_path);
        kh_dict_free(&state.dict);
        kh_diag_shutdown();
        kh_mutex_destroy(&state.state_lock);
        return ok ? 0 : 1;
    }

    memset(&desc, 0, sizeof(desc));
    desc.title = "Khiyar";
    desc.width = 960;
    desc.height = 640;
    desc.min_width = 560;
    desc.min_height = 460;
#if defined(_WIN32) || defined(__APPLE__)
    desc.hidden = true; /* center on monitor before first paint to avoid cascade jump */
#else
    desc.hidden = start_hidden;
#endif
    desc.renderer = CUI_RENDERER_SOFTWARE;
    desc.custom_title_bar = true;
    desc.app_id = "org.khiyar.Khiyar";
    desc.follow_system_theme = (state.cfg.theme_mode == 0);
    desc.theme = (state.cfg.theme_mode == 2) ? CUI_THEME_DARK : CUI_THEME_LIGHT;
    desc.accent = (cui_accent)state.cfg.accent;

    state.app = cui_app_create_with_backdrop(&desc, CUI_BACKDROP_WINDOW, 255);
    if (!state.app) {
        state.app = cui_app_create(&desc);
    }
    if (!state.app) {
        kh_dict_free(&state.dict);
        kh_mutex_destroy(&state.state_lock);
        return 1;
    }

    kh_platform_center_window(cui_app_native_window(state.app));

    cui_app_set_intercept_close(state.app, state.cfg.close_to_tray);
    cui_app_set_live_frame(state.app, render_frame, &state);

    state.tray_menu = kh_tray_menu_create(&state);

    memset(&cbs, 0, sizeof(cbs));
    cbs.on_conversion = on_platform_conversion;
    cbs.on_lang_changed = on_platform_lang_changed;
    cbs.on_add_exception = on_platform_add_exception;
    cbs.on_tray_show = on_tray_show;
    cbs.on_tray_menu = on_tray_menu;
    cbs.on_tray_toggle = on_tray_toggle;
    cbs.on_tray_quit = on_tray_quit;

    state.platform = kh_platform_start(&state.engine, &state.cfg,
                                       cui_app_native_window(state.app),
                                       &cbs, &state);
#if defined(_WIN32) || defined(__APPLE__)
    if (!start_hidden && state.platform) {
        kh_platform_show_from_tray(state.platform);
    }
#endif

    if (state.cfg.auto_check_updates) {
        kh_app_trigger_update_check(&state);
    }

    while (cui_app_frame(state.app)) {
        render_frame(cui_app_ui(state.app), &state);
    }

    if (state.platform) kh_platform_hide_to_tray(state.platform);
    kh_tray_menu_destroy(state.tray_menu);
    state.tray_menu = NULL;
    kh_platform_stop(state.platform);
    kh_config_save(&state.cfg, state.config_path);
    if (state.logo_tex) {
        cui_image_destroy(cui_app_ui(state.app), state.logo_tex);
        state.logo_tex = 0;
    }
    if (state.logo_tex_sm) {
        cui_image_destroy(cui_app_ui(state.app), state.logo_tex_sm);
        state.logo_tex_sm = 0;
    }
    cui_app_destroy(state.app);
    kh_dict_free(&state.dict);
    kh_diag_shutdown();
    kh_mutex_destroy(&state.state_lock);
    kh_platform_release_single_instance();
    return 0;
}

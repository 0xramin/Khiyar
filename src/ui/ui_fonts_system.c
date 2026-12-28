#include "app_state.h"

#include <stdio.h>
#include <string.h>

static void setting_label(cui_ctx *ui, const char *title, const char *desc) {
    cui_column(ui, .width = CUI_FILL, .min_width = 200, .max_width = 300, .gap = 3) {
        cui_label(ui, title);
        if (desc) cui_text(ui, desc, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
    }
}

void kh_ui_draw_fonts(cui_ctx *ui, kh_app_state_t *s) {
    static const char *const k_font_choices[] = { "Vazirmatn", "Tahoma", "Segoe UI", "DejaVu Sans" };
    char backup_dir[640];
    int i;

#if defined(_WIN32)
    snprintf(backup_dir, sizeof(backup_dir), "%s\\font-backups", s->config_dir);
#else
    snprintf(backup_dir, sizeof(backup_dir), "%s/font-backups", s->config_dir);
#endif

    if (!s->browsers_scanned) {
        s->browser_count = kh_fonts_detect_browsers(backup_dir, s->browsers, KH_MAX_BROWSER_TARGETS);
        s->browsers_scanned = true;
    }

    if (s->font_tip_open) {
        if (cui_alert(ui,
                      kh_tr(s, "پشتیبان‌گیری خودکار پیش از اعمال فونت", "Automatic Backup Before Patching"),
                      .tone = CUI_TONE_INFO, .icon = CUI_ICON_INFO, .dismissible = true,
                      .description = kh_tr(s,
                          "پیش از تغییر تنظیمات هر مرورگر، نسخهٔ اصلی ذخیره می‌شود. برای بهترین نتیجه ابتدا مرورگر را ببند و سپس اعمال کن.",
                          "Original browser preferences are backed up automatically. Close your browser before clicking Apply."))) {
            s->font_tip_open = false;
        }
    }

    /* Install bundled Vazirmatn font for current user */
    cui_card(ui, .gap = 14) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 16, .wrap = true, .width = CUI_FILL) {
            cui_column(ui, .gap = 4, .width = CUI_FILL, .min_width = 240) {
                cui_heading(ui, kh_tr(s, "فونت فارسی سیستم (وزیرمتن)", "System Persian Font (Vazirmatn)"), 4);
                cui_secondary(ui, kh_tr(s,
                    "نصب فونت آزاد Vazirmatn برای کاربر فعلی بدون نیاز به دسترسی ادمین تا مرورگرها آن را بشناسند.",
                    "Installs bundled Vazirmatn TTF for the current user (no admin needed) so browsers can render it."));
            }
            if (cui_status_button(ui, kh_tr(s, "نصب Vazirmatn", "Install Vazirmatn"),
                                  s->font_install_status,
                                  .icon = CUI_ICON_DOWNLOAD,
                                  .success_label = kh_tr(s, "نصب شد", "Installed"),
                                  .error_label = kh_tr(s, "فایل پیدا نشد", "Not Found"))) {
                char exe_dir[512];
                char fonts_dir[640];
                char msg[160];
                bool ok = false;
                if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
#if defined(_WIN32)
                    snprintf(fonts_dir, sizeof(fonts_dir), "%s\\assets\\fonts", exe_dir);
#else
                    snprintf(fonts_dir, sizeof(fonts_dir), "%s/assets/fonts", exe_dir);
#endif
                    ok = kh_fonts_install_vazirmatn_user(fonts_dir, msg, sizeof(msg));
                }
                if (!ok) {
                    ok = kh_fonts_install_vazirmatn_user("assets/fonts", msg, sizeof(msg));
                }
                s->font_install_status = ok ? CUI_STATUS_SUCCESS : CUI_STATUS_ERROR;
                cui_toast(ui, msg, .tone = ok ? CUI_TONE_SUCCESS : CUI_TONE_WARNING);
            }
        }
    }

    /* Browser Font Manager Card */
    cui_card(ui, .gap = 16) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 12, .wrap = true, .width = CUI_FILL) {
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_heading(ui, kh_tr(s, "مرورگرهای شناسایی‌شده", "Detected Browsers"), 4);
                cui_secondary(ui, kh_tr(s, "فونت فارسی دلخواه را انتخاب و روی مرورگرها اعمال کن.",
                                        "Choose a Persian font family and apply or restore per browser."));
            }
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_select(ui, "browser_font", k_font_choices, 4, &s->selected_font_idx, .width = CUI_PX(160));
                if (cui_icon_button(ui, CUI_ICON_REFRESH_CW, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST,
                                    .tooltip = kh_tr(s, "جست‌وجوی مجدد", "Rescan browsers"))) {
                    s->browser_count = kh_fonts_detect_browsers(backup_dir, s->browsers, KH_MAX_BROWSER_TARGETS);
                }
            }
        }

        cui_separator(ui);

        if (s->browser_count == 0) {
            cui_empty_state(ui,
                            kh_tr(s, "مرورگری پیدا نشد", "No supported browsers detected"),
                            .icon = CUI_ICON_GLOBE,
                            .description = kh_tr(s,
                                "پروفایل‌های Chrome، Edge، Brave، Chromium و Firefox به‌صورت خودکار شناسایی می‌شوند.",
                                "Chrome, Edge, Brave, Chromium, and Firefox default profiles are auto-detected."));
        } else {
            for (i = 0; i < s->browser_count; i++) {
                kh_browser_target_t *t = &s->browsers[i];
                char sub[128];
                snprintf(sub, sizeof(sub), "%s %s",
                         kh_tr(s, "فونت فعلی:", "Current:"),
                         t->current_font[0] ? t->current_font : kh_tr(s, "پیش‌فرض مرورگر", "Browser Default"));

                cui_push_id_int(ui, i);
                cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 12, .wrap = true, .width = CUI_FILL) {
                    cui_column(ui, .gap = 4, .width = CUI_FILL, .min_width = 180) {
                        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                            cui_label(ui, t->display_name);
                            cui_status_tag(ui,
                                           t->has_backup ? kh_tr(s, "بکاپ آماده", "Backup Ready")
                                                         : kh_tr(s, "پیش‌فرض", "Default"),
                                           t->has_backup ? CUI_TAG_SUCCESS : CUI_TAG_PENDING,
                                           .size = CUI_SIZE_SM);
                        }
                        cui_secondary(ui, sub);
                    }
                    cui_button_group(ui) {
                        if (cui_button(ui, kh_tr(s, "اعمال فونت", "Apply"),
                                       .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) {
                            char err[160];
                            if (kh_fonts_apply_browser(t, k_font_choices[s->selected_font_idx], err, sizeof(err))) {
                                cui_toast(ui, kh_tr(s, "فونت مرورگر تنظیم شد", "Browser font updated"), .tone = CUI_TONE_SUCCESS);
                            } else {
                                cui_toast(ui, err[0] ? err : "Failed", .tone = CUI_TONE_DANGER);
                            }
                        }
                        if (cui_button(ui, kh_tr(s, "بازگردانی", "Restore"),
                                       .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM,
                                       .disabled = !t->has_backup && t->current_font[0] == '\0')) {
                            char err[160];
                            if (kh_fonts_restore_browser(t, err, sizeof(err))) {
                                cui_toast(ui, kh_tr(s, "تنظیمات اصلی مرورگر بازگردانی شد", "Browser backup restored"), .tone = CUI_TONE_SUCCESS);
                            } else {
                                cui_toast(ui, err[0] ? err : "Restore failed", .tone = CUI_TONE_WARNING);
                            }
                        }
                    }
                }
                if (i + 1 < s->browser_count) cui_separator(ui);
                cui_pop_id(ui);
            }
        }
    }
}

void kh_ui_draw_system(cui_ctx *ui, kh_app_state_t *s) {
    const char *ui_langs[] = { "فارسی (RTL)", "English (LTR)" };
    const char *themes_fa[] = { "سیستم", "روشن", "تیره" };
    const char *themes_en[] = { "System", "Light", "Dark" };
    const char *theme_icons[] = { CUI_ICON_MONITOR, CUI_ICON_SUN, CUI_ICON_MOON };
    static const char *accents_en[] = { "Neutral", "Violet", "Blue", "Green", "Amber", "Orange", "Coral", "Rose" };
    static const char *accents_fa[] = { "خنثی", "بنفش", "آبی", "سبز (خیاری)", "کهربایی", "نارنجی", "مرجانی", "رز" };
    int lang_idx = (int)s->cfg.ui_lang;
    kh_update_info_t upd_snap;
    cui_status upd_btn_status = CUI_STATUS_IDLE;

    kh_mutex_lock(&s->state_lock);
    upd_snap = s->update_info;
    kh_mutex_unlock(&s->state_lock);

    if (upd_snap.status == KH_UPDATE_CHECKING) upd_btn_status = CUI_STATUS_BUSY;
    else if (upd_snap.status == KH_UPDATE_UP_TO_DATE || upd_snap.status == KH_UPDATE_AVAILABLE) upd_btn_status = CUI_STATUS_SUCCESS;
    else if (upd_snap.status == KH_UPDATE_ERROR) upd_btn_status = CUI_STATUS_ERROR;

    /* 1. Appearance & System Card */
    cui_card(ui, .gap = 18) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 20, .wrap = true, .width = CUI_FILL) {
            setting_label(ui,
                          kh_tr(s, "زبان رابط کاربری", "Interface Language"),
                          kh_tr(s, "چیدمان کل پنجره به‌صورت زنده بین RTL و LTR تغییر می‌کند.",
                                "Switches the entire window live between Persian RTL and English LTR."));
            if (cui_segmented(ui, "ui_lang", ui_langs, 2, &lang_idx)) {
                s->cfg.ui_lang = (kh_ui_lang_t)lang_idx;
                s->dirty = true;
            }
        }
        cui_separator(ui);
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 20, .wrap = true, .width = CUI_FILL) {
            setting_label(ui, kh_tr(s, "تم رنگی", "Theme"), kh_tr(s, "هماهنگ با سیستم یا انتخاب دستی.", "Follow OS or choose Light/Dark."));
            if (cui_segmented(ui, "theme",
                              s->cfg.ui_lang == KH_UI_FA ? themes_fa : themes_en,
                              3, &s->cfg.theme_mode, .icons = theme_icons)) {
                if (s->cfg.theme_mode == 0) {
                    cui_app_follow_system_theme(s->app, true);
                } else {
                    cui_app_follow_system_theme(s->app, false);
                    cui_set_theme(ui, s->cfg.theme_mode == 1 ? CUI_THEME_LIGHT : CUI_THEME_DARK);
                }
                s->dirty = true;
            }
        }
        cui_separator(ui);
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 20, .wrap = true, .width = CUI_FILL) {
            setting_label(ui, kh_tr(s, "رنگ اصلی (Accent)", "Accent Color"), kh_tr(s, "پیش‌فرض خیار: سبز!", "Default for Khiyar: Green!"));
            if (cui_select(ui, "accent",
                           s->cfg.ui_lang == KH_UI_FA ? accents_fa : accents_en,
                           8, &s->cfg.accent, .width = CUI_PX(200))) {
                cui_set_accent(ui, (cui_accent)s->cfg.accent);
                s->dirty = true;
            }
        }
        cui_separator(ui);
        cui_column(ui, .gap = 12, .width = CUI_FILL) {
            if (cui_switch(ui, kh_tr(s, "اجرای خودکار هنگام روشن شدن سیستم (Autostart)", "Launch Automatically at Login"),
                           &s->cfg.autostart)) {
                if (!kh_platform_set_autostart(s->cfg.autostart)) {
                    s->cfg.autostart = kh_platform_get_autostart();
                    cui_toast(ui, kh_tr(s, "تغییر Autostart ناموفق بود", "Failed to update Autostart"), .tone = CUI_TONE_DANGER);
                } else {
                    s->dirty = true;
                }
            }
            if (cui_switch(ui, kh_tr(s, "بستن پنجره به سینی سیستم (System Tray)", "Close Window to System Tray"),
                           &s->cfg.close_to_tray)) {
                cui_app_set_intercept_close(s->app, s->cfg.close_to_tray);
                s->dirty = true;
            }
        }
        cui_separator(ui);
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 16, .wrap = true, .width = CUI_FILL) {
            setting_label(ui,
                          kh_tr(s, "پشتیبان‌گیری تنظیمات و استثناها", "Backup & Restore (Import / Export)"),
                          kh_tr(s, "ذخیره یا بازیابی فایل تنظیمات و لیست‌ها.", "Export or import your full configuration."));
            cui_button_group(ui) {
                if (cui_button(ui, kh_tr(s, "خروجی (Export)", "Export"), .icon = CUI_ICON_UPLOAD, .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) {
                    char path[512];
                    cui_file_dialog_opts opts = {
                        .kind = CUI_FILE_SAVE, .title = "Export Khiyar Settings",
                        .filter_name = "Khiyar Config (*.ini)", .filter = "ini", .default_name = "khiyar-backup.ini"
                    };
                    if (cui_app_file_dialog(s->app, &opts, path, sizeof(path))) {
                        bool ok = kh_config_export_file(&s->cfg, path);
                        cui_toast(ui, ok ? kh_tr(s, "ذخیره شد", "Exported") : kh_tr(s, "خطا در ذخیره", "Export failed"),
                                  .tone = ok ? CUI_TONE_SUCCESS : CUI_TONE_DANGER);
                    }
                }
                if (cui_button(ui, kh_tr(s, "وارد کردن (Import)", "Import"), .icon = CUI_ICON_DOWNLOAD, .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) {
                    char path[512];
                    cui_file_dialog_opts opts = {
                        .kind = CUI_FILE_OPEN, .title = "Import Khiyar Settings",
                        .filter_name = "Khiyar Config (*.ini)", .filter = "ini"
                    };
                    if (cui_app_file_dialog(s->app, &opts, path, sizeof(path))) {
                        if (kh_config_import_file(&s->cfg, path)) {
                            kh_app_save_and_sync(s, ui);
                            cui_toast(ui, kh_tr(s, "بازیابی شد", "Imported"), .tone = CUI_TONE_SUCCESS);
                        } else {
                            cui_toast(ui, kh_tr(s, "خطا در خواندن", "Import failed"), .tone = CUI_TONE_DANGER);
                        }
                    }
                }
            }
        }
    }

    /* 2. GitHub Releases Auto-Updater Card */
    cui_card(ui, .gap = 14) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 10, .wrap = true, .width = CUI_FILL) {
            cui_heading(ui, kh_tr(s, "آپدیت از گیت‌هاب (GitHub Releases)", "GitHub Releases Updater"), 4);
            cui_spacer(ui);
            cui_badge(ui, "v" KH_VERSION_STRING, .tone = CUI_TONE_ACCENT);
        }
        cui_secondary(ui, kh_tr(s,
            "خیار به‌طور پیش‌فرض کاملاً آفلاین است و فقط با کلیک تو یا فعال کردن چک خودکار به api.github.com وصل می‌شود.",
            "Khiyar is offline by default. It only queries api.github.com when you click Check or opt into auto-check."));

        cui_row(ui, .align = CUI_ALIGN_END, .gap = 12, .wrap = true, .width = CUI_FILL) {
            if (cui_input(ui, "gh_repo", s->cfg.github_repo, sizeof(s->cfg.github_repo),
                          .label = kh_tr(s, "مخزن گیت‌هاب (owner/repo)", "GitHub Repository (owner/repo)"),
                          .placeholder = "0xramin/khiyar") & CUI_CHANGED) {
                s->dirty = true;
            }
            if (cui_status_button(ui, kh_tr(s, "بررسی آپدیت", "Check GitHub"), upd_btn_status,
                                  .icon = CUI_ICON_REFRESH_CW,
                                  .busy_label = kh_tr(s, "در حال بررسی...", "Checking..."),
                                  .success_label = kh_tr(s, "بررسی شد", "Checked"),
                                  .error_label = kh_tr(s, "تلاش مجدد", "Retry"))) {
                kh_app_trigger_update_check(s);
            }
            if (upd_btn_status == CUI_STATUS_SUCCESS || upd_btn_status == CUI_STATUS_ERROR) {
                if (cui_icon_button(ui, CUI_ICON_REFRESH_CW, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST,
                                    .tooltip = kh_tr(s, "بررسی مجدد", "Check again"))) {
                    kh_app_trigger_update_check(s);
                }
            }
        }

        if (cui_switch(ui, kh_tr(s, "بررسی خودکار آپدیت هنگام شروع برنامه", "Check GitHub automatically at startup"),
                       &s->cfg.auto_check_updates)) {
            s->dirty = true;
        }

        if (upd_snap.status == KH_UPDATE_UP_TO_DATE) {
            cui_alert(ui, kh_tr(s, "خیار کاملاً به‌روز است", "Khiyar is up to date"),
                      .tone = CUI_TONE_SUCCESS, .icon = CUI_ICON_CHECK,
                      .description = upd_snap.latest_version);
        } else if (upd_snap.status == KH_UPDATE_AVAILABLE) {
            char ttl[128];
            snprintf(ttl, sizeof(ttl), "%s v%s", kh_tr(s, "نسخهٔ جدید در گیت‌هاب منتشر شد:", "New GitHub release available:"), upd_snap.latest_version);
            cui_alert(ui, ttl, .tone = CUI_TONE_SUCCESS, .icon = CUI_ICON_DOWNLOAD,
                      .description = upd_snap.notes_summary[0] ? upd_snap.notes_summary : NULL);
            cui_row(ui, .gap = 8, .wrap = true) {
                if (upd_snap.download_url[0] &&
                    cui_button(ui, kh_tr(s, "دانلود مستقیم فایل نصبی", "Download Asset"),
                               .icon = CUI_ICON_DOWNLOAD, .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) {
                    cui_app_open_url(upd_snap.download_url);
                }
                if (upd_snap.release_url[0] &&
                    cui_button(ui, kh_tr(s, "باز کردن صفحهٔ ریلیز", "Open Release Page"),
                               .icon = CUI_ICON_EXTERNAL_LINK, .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) {
                    cui_app_open_url(upd_snap.release_url);
                }
            }
        } else if (upd_snap.status == KH_UPDATE_ERROR) {
            cui_alert(ui, kh_tr(s, "خطا در بررسی آپدیت", "Update check failed"),
                      .tone = CUI_TONE_DANGER, .description = upd_snap.error_msg);
        }
    }

    /* 3. Interactive Log Console & Privacy-Safe Diagnostics Card */
    cui_card(ui, .gap = 12) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 10, .wrap = true, .width = CUI_FILL) {
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_heading(ui, kh_tr(s, "کنسول عیب‌یابی و ثبت کرش (بدون متن تایپ‌شده)", "Diagnostics Console & Crash Recorder"), 4);
                cui_secondary(ui, kh_tr(s,
                    "هیچ کلید یا متنی که تایپ می‌کنی هرگز در این لاگ ذخیره یا به جایی ارسال نمی‌شود.",
                    "Zero keystrokes or typed text are ever recorded or uploaded."));
            }
            if (cui_button(ui, kh_tr(s, "ذخیره گزارش متنی", "Export Report"),
                           .icon = CUI_ICON_FILE_TEXT, .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) {
                char path[512];
                cui_file_dialog_opts opts = {
                    .kind = CUI_FILE_SAVE, .title = "Export Diagnostic Report",
                    .filter_name = "Text Report (*.txt)", .filter = "txt", .default_name = "khiyar-diagnostics.txt"
                };
                if (cui_app_file_dialog(s->app, &opts, path, sizeof(path))) {
                    bool ok = kh_diag_export_report(path, kh_platform_backend_name(),
                                                    s->dict.fa_count, s->dict.en_count);
                    cui_toast(ui, ok ? kh_tr(s, "گزارش ذخیره شد", "Report exported") : kh_tr(s, "خطا در ذخیره", "Export failed"),
                              .tone = ok ? CUI_TONE_SUCCESS : CUI_TONE_DANGER);
                }
            }
        }

        cui_log_view(ui, "khiyar_diag_log", &s->log_buf, .height = 220, .timestamps = false, .size = 12);
    }
}

#include "app_state.h"

#include <stdio.h>
#include <string.h>

static void format_u64_commas(uint64_t v, char *out, size_t out_sz) {
    char raw[32];
    int len, i, j = 0;
    snprintf(raw, sizeof(raw), "%llu", (unsigned long long)v);
    len = (int)strlen(raw);
    for (i = 0; i < len && (size_t)j + 1 < out_sz; i++) {
        if (i > 0 && (len - i) % 3 == 0 && (size_t)j + 2 < out_sz) {
            out[j++] = ',';
        }
        out[j++] = raw[i];
    }
    out[j] = '\0';
}

static void draw_legend_entry(cui_ctx *ui, cui_color swatch, const char *label, uint64_t count, float pct) {
    char num[32], meta[48];
    format_u64_commas(count, num, sizeof(num));
    snprintf(meta, sizeof(meta), "%s (%.0f%%)", num, (double)pct);
    cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 7) {
        cui_box(ui, .width = CUI_PX(9), .height = CUI_PX(9), .radius = 3, .bg = swatch) {}
        cui_text(ui, label, .font = CUI_FONT_MEDIUM, .size = 13);
        cui_text(ui, meta, .size = 13, .color = CUI_COLOR_TEXT_SECONDARY);
    }
}

void kh_ui_draw_dashboard(cui_ctx *ui, kh_app_state_t *s) {
    kh_lang_t active_lang;
    uint64_t total_conv, to_fa, to_en;
    float spark[16];
    int spark_n;
    int hist_count;
    kh_history_entry_t hist_copy[KH_MAX_HISTORY];
    char stat_conv[32], stat_fa[32], stat_en[32];
    int i;

    kh_mutex_lock(&s->state_lock);
    active_lang = s->active_lang;
    total_conv = s->total_conversions;
    to_fa = s->conv_to_fa;
    to_en = s->conv_to_en;
    spark_n = s->spark_count;
    memcpy(spark, s->spark_values, (size_t)spark_n * sizeof(float));
    hist_count = s->history_count;
    if (hist_count > 0) {
        memcpy(hist_copy, s->history, (size_t)hist_count * sizeof(kh_history_entry_t));
    }
    kh_mutex_unlock(&s->state_lock);

    format_u64_commas(total_conv, stat_conv, sizeof(stat_conv));
    format_u64_commas((uint64_t)s->dict.fa_count, stat_fa, sizeof(stat_fa));
    format_u64_commas((uint64_t)s->dict.en_count, stat_en, sizeof(stat_en));

    /* 1. Spotlight Hero Banner with Gradient Title */
    cui_spotlight(ui, "kh_hero_spot", .pad = 18, .gap = 10, .width = CUI_FILL) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_BETWEEN, .gap = 16, .wrap = true, .width = CUI_FILL) {
            cui_column(ui, .gap = 5, .width = CUI_FILL, .min_width = 260) {
                cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER, .wrap = true) {
                    if (s->logo_tex) {
                        cui_image(ui, s->logo_tex, .width = CUI_PX(36), .height = CUI_PX(36));
                    }
                    cui_gradient_text(ui, kh_tr(s, "خیار", "Khiyar"),
                                      .font = CUI_FONT_DISPLAY, .size = 28,
                                      .from = CUI_COLOR_ACCENT, .to = CUI_COLOR_INFO);
                    cui_badge(ui,
                              s->cfg.enabled ? kh_tr(s, "آمادهٔ کار", "Running") : kh_tr(s, "متوقف", "Paused"),
                              .tone = s->cfg.enabled ? CUI_TONE_SUCCESS : CUI_TONE_WARNING, .dot = true);
                    if (s->cfg.protect_passwords && kh_platform_password_guard_supported()) {
                        cui_badge(ui, kh_tr(s, "حریم خصوصی فعال", "Privacy Guards"),
                                  .icon = CUI_ICON_SHIELD, .tone = CUI_TONE_TEAL);
                    }
                }
                cui_secondary(ui, kh_tr(s,
                    "موتور بومی C99 — اصلاح هوشمند زبان تایپ، نیم‌فاصله و محافظت حریم خصوصی",
                    kh_platform_backend_name()));
            }

            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                if (cui_button(ui,
                               s->cfg.enabled ? kh_tr(s, "توقف موقت", "Pause Engine")
                                              : kh_tr(s, "فعال‌سازی موتور", "Resume Engine"),
                               .icon = s->cfg.enabled ? CUI_ICON_PAUSE : CUI_ICON_PLAY,
                               .variant = s->cfg.enabled ? CUI_BUTTON_SECONDARY : CUI_BUTTON_PRIMARY)) {
                    s->cfg.enabled = !s->cfg.enabled;
                    if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
                    kh_app_save_and_sync(s, ui);
                }
            }
        }
    }

    /* Responsive 4 -> 2 -> 1 column grid so cards never shrink below ~212px (zero ellipsis, no awkward 3+1 orphan). */
    int grid_cols;
    {
        float vp_w = cui_viewport_size(ui).x;
        bool narrow = vp_w < 860.0f;
        float side_w = (!narrow && !s->sidebar_collapsed) ? 233.0f : 59.0f;
        float inner_w = (vp_w - side_w) - (narrow ? 32.0f : 56.0f);
        if (inner_w >= 884.0f) grid_cols = 4;
        else if (inner_w >= 440.0f) grid_cols = 2;
        else grid_cols = 1;
    }

    /* 2. Quick Control Center Tiles */
    cui_box(ui, .dir = CUI_GRID, .columns = grid_cols, .gap = 12, .width = CUI_FILL) {
        bool changed = false;
        if (cui_control_tile(ui, kh_tr(s, "تصحیح خودکار", "Auto Correct"), &s->cfg.enabled,
                             .icon = CUI_ICON_ZAP,
                             .detail = s->cfg.enabled ? kh_tr(s, "فعال در سیستم", "Active") : kh_tr(s, "خاموش", "Paused"),
                             .wide = true)) {
            if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
            changed = true;
        }
        if (cui_control_tile(ui, kh_tr(s, "نیم‌فاصله (ZWNJ)", "Auto ZWNJ"), &s->cfg.auto_zwnj,
                             .icon = CUI_ICON_SPARKLES,
                             .detail = s->cfg.auto_zwnj ? kh_tr(s, "می‌روم / کتاب‌ها", "Active") : kh_tr(s, "خاموش", "Off"),
                             .wide = true)) {
            changed = true;
        }
        if (cui_control_tile(ui, kh_tr(s, "تثبیت BiDi", "BiDi Isolate"), &s->cfg.stabilize_bidi,
                             .icon = CUI_ICON_GLOBE,
                             .detail = s->cfg.stabilize_bidi ? kh_tr(s, "متن دوزبانه", "Active") : kh_tr(s, "خاموش", "Off"),
                             .wide = true)) {
            changed = true;
        }
        if (cui_control_tile(ui, kh_tr(s, "محافظ رمز و پرداخت", "Privacy Guard"), &s->cfg.protect_passwords,
                             .icon = CUI_ICON_SHIELD,
                             .detail = s->cfg.protect_passwords ? kh_tr(s, "محافظت فعال", "Protected") : kh_tr(s, "خاموش", "Off"),
                             .wide = true)) {
            changed = true;
        }
        if (changed) kh_app_save_and_sync(s, NULL);
    }

    /* 3. Metric KPI Cards (compact uniform height; sparkline appears once conversions start) */
    cui_box(ui, .dir = CUI_GRID, .columns = grid_cols, .gap = 12, .width = CUI_FILL) {
        cui_metric(ui, kh_tr(s, "تبدیل‌های این نشست", "Session Fixes"), stat_conv,
                   .icon = CUI_ICON_SPARKLES,
                   .spark = total_conv > 0 ? spark : NULL,
                   .spark_count = total_conv > 0 ? spark_n : 0);
        cui_metric(ui, kh_tr(s, "زبان کیبورد فعلی", "Active Layout"),
                   active_lang == KH_LANG_FA ? kh_tr(s, "فارسی", "FA") : kh_tr(s, "انگلیسی", "EN"),
                   .icon = CUI_ICON_KEYBOARD);
        cui_metric(ui, kh_tr(s, "واژگان فارسی", "Persian Lexicon"), stat_fa,
                   .icon = CUI_ICON_BOOKMARK);
        cui_metric(ui, kh_tr(s, "واژگان انگلیسی", "English Lexicon"), stat_en,
                   .icon = CUI_ICON_GLOBE);
    }

    /* Split bar: Dictionary & Live Conversion Ratio (native RTL legend) */
    cui_card(ui, .pad = 14, .gap = 10) {
        bool is_rtl = (s->cfg.ui_lang == KH_UI_FA);
        cui_viz_item items[2];
        if (to_fa + to_en > 0) {
            float total = (float)(to_fa + to_en);
            cui_label(ui, kh_tr(s, "توزیع تبدیل‌های این نشست", "Session Conversion Breakdown"));
            items[is_rtl ? 1 : 0] = (cui_viz_item){ kh_tr(s, "انگلیسی ← فارسی", "EN -> FA"), (float)to_fa, CUI_COLOR_ACCENT };
            items[is_rtl ? 0 : 1] = (cui_viz_item){ kh_tr(s, "فارسی ← انگلیسی", "FA -> EN"), (float)to_en, CUI_COLOR_INFO };
            cui_split_bar(ui, "conv_split", items, 2, .height = 10, .no_legend = true);
            cui_row(ui, .gap = 20, .wrap = true, .align = CUI_ALIGN_CENTER) {
                draw_legend_entry(ui, CUI_COLOR_ACCENT, kh_tr(s, "انگلیسی ← فارسی", "EN -> FA"), to_fa, 100.0f * (float)to_fa / total);
                draw_legend_entry(ui, CUI_COLOR_INFO, kh_tr(s, "فارسی ← انگلیسی", "FA -> EN"), to_en, 100.0f * (float)to_en / total);
            }
        } else {
            uint64_t fa_c = (uint64_t)s->dict.fa_count;
            uint64_t en_c = (uint64_t)s->dict.en_count;
            float total = (float)(fa_c + en_c > 0 ? fa_c + en_c : 1);
            cui_label(ui, kh_tr(s, "ترکیب واژه‌نامهٔ بارگذاری‌شده", "Loaded Lexicon Composition"));
            items[is_rtl ? 1 : 0] = (cui_viz_item){ kh_tr(s, "واژگان فارسی (لیلاک + بسامد)", "Persian (Lilak + Freq)"), (float)fa_c, CUI_COLOR_ACCENT };
            items[is_rtl ? 0 : 1] = (cui_viz_item){ kh_tr(s, "واژگان انگلیسی + فنی", "English + Tech"), (float)en_c, CUI_COLOR_INFO };
            cui_split_bar(ui, "dict_split", items, 2, .height = 10, .no_legend = true);
            cui_row(ui, .gap = 20, .wrap = true, .align = CUI_ALIGN_CENTER) {
                draw_legend_entry(ui, CUI_COLOR_ACCENT, kh_tr(s, "واژگان فارسی (لیلاک + بسامد)", "Persian (Lilak + Freq)"), fa_c, 100.0f * (float)fa_c / total);
                draw_legend_entry(ui, CUI_COLOR_INFO, kh_tr(s, "واژگان انگلیسی + فنی", "English + Tech"), en_c, 100.0f * (float)en_c / total);
            }
        }
    }

    /* 4. Live Engine Sandbox Card */
    cui_card(ui, .pad = 16, .gap = 12) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 8, .width = CUI_FILL) {
            cui_heading(ui, kh_tr(s, "آزمایش زندهٔ موتور", "Live Engine Sandbox"), 4);
            cui_spacer(ui);
            cui_badge(ui, "C99 Core v" KH_VERSION_STRING, .tone = CUI_TONE_ACCENT);
        }

        if (cui_input(ui, "sandbox_input", s->sandbox_in, sizeof(s->sandbox_in),
                      .placeholder = kh_tr(s, "مثال: sghl fh git ;hv ld ;kl یا 1500000 تومان", "Try: sghl fh git ;hv ld ;kl"),
                      .icon = CUI_ICON_KEYBOARD) & CUI_CHANGED) {
            kh_platform_lock(s->platform);
            s->sandbox_conversions = kh_engine_process_text(
                &s->engine, s->sandbox_in, KH_LANG_UNKNOWN,
                s->sandbox_out, sizeof(s->sandbox_out));
            kh_platform_unlock(s->platform);
        }

        cui_row(ui, .gap = 8, .wrap = true) {
            if (cui_button(ui, "sghl fh git ;hv ld ;kl", .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                snprintf(s->sandbox_in, sizeof(s->sandbox_in), "sghl fh git ;hv ld ;kl");
                kh_platform_lock(s->platform);
                s->sandbox_conversions = kh_engine_process_text(&s->engine, s->sandbox_in, KH_LANG_UNKNOWN, s->sandbox_out, sizeof(s->sandbox_out));
                kh_platform_unlock(s->platform);
            }
            if (cui_button(ui, kh_tr(s, "من می روم کتاب ها", "ZWNJ Sample"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                snprintf(s->sandbox_in, sizeof(s->sandbox_in), "من می روم کتاب ها");
                kh_platform_lock(s->platform);
                s->sandbox_conversions = kh_engine_process_text(&s->engine, s->sandbox_in, KH_LANG_UNKNOWN, s->sandbox_out, sizeof(s->sandbox_out));
                kh_platform_unlock(s->platform);
            }
            if (cui_button(ui, kh_tr(s, "قیمت 1500000 تومان", "Amount Sample"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                snprintf(s->sandbox_in, sizeof(s->sandbox_in), "قیمت 1500000 تومان");
                kh_platform_lock(s->platform);
                s->sandbox_conversions = kh_engine_process_text(&s->engine, s->sandbox_in, KH_LANG_UNKNOWN, s->sandbox_out, sizeof(s->sandbox_out));
                kh_platform_unlock(s->platform);
            }
            if (cui_button(ui, kh_tr(s, "تبدیل کل متن", "Flip All"), .icon = CUI_ICON_REFRESH_CW,
                           .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) {
                kh_lang_t t = KH_LANG_UNKNOWN;
                kh_platform_lock(s->platform);
                kh_engine_convert_selection(&s->engine, s->sandbox_in, s->sandbox_out, sizeof(s->sandbox_out), &t);
                kh_platform_unlock(s->platform);
            }
        }

        cui_box(ui, .pad = 14, .radius = 10, .border = 1, .bg = CUI_COLOR_SURFACE_MUTED, .width = CUI_FILL, .gap = 6) {
            cui_row(ui, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_BETWEEN, .width = CUI_FILL) {
                cui_secondary(ui, kh_tr(s, "خروجی اصلاح‌شده:", "Corrected Output:"));
                if (s->sandbox_out[0]) {
                    cui_copy_button(ui, "copy_sandbox", s->sandbox_out);
                }
            }
            cui_text(ui,
                     s->sandbox_out[0] ? s->sandbox_out : kh_tr(s, "— منتظر ورودی —", "— waiting for input —"),
                     .font = CUI_FONT_MEDIUM, .size = 17);
        }
    }

    /* 5. Live System Conversions Table */
    cui_card(ui, .gap = 12) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .wrap = true, .gap = 8, .width = CUI_FILL) {
            cui_heading(ui, kh_tr(s, "تاریخچهٔ تبدیل‌های زنده در سیستم", "Live System Conversion History"), 4);
            cui_spacer(ui);
            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                cui_kbd(ui, "Pause");
                cui_kbd(ui, "Shift Pause");
            }
        }

        if (hist_count == 0) {
            cui_empty_state(ui,
                            kh_tr(s, "هنوز تبدیلی ثبت نشده است", "No live conversions yet"),
                            .icon = CUI_ICON_HISTORY,
                            .description = kh_tr(s,
                                "در هر برنامه‌ای مثل Notepad یا مرورگر با چیدمان اشتباه تایپ کن (یا متنی را انتخاب کرده و Shift+Pause بزن).",
                                "Type with the wrong layout in any app (or select text and press Shift+Pause) to see live entries here."));
        } else {
            cui_table_column cols[4] = {
                { kh_tr(s, "ورودی اصلی", "Original"),    CUI_FILL,    CUI_TEXT_START, false, false },
                { kh_tr(s, "اصلاح‌شده", "Corrected"),    CUI_FILL,    CUI_TEXT_START, false, false },
                { kh_tr(s, "زبان مقصد", "Target"),       CUI_PX(84),  CUI_TEXT_CENTER, false, false },
                { kh_tr(s, "حالت", "Mode"),              CUI_PX(96),  CUI_TEXT_CENTER, false, false }
            };
            int shown = hist_count > 10 ? 10 : hist_count;
            cui_table(ui, "conv_hist_tbl", cols, 4, .striped = true, .compact = true, .plain = true) {
                for (i = 0; i < shown; i++) {
                    cui_push_id_int(ui, i);
                    cui_table_row(ui, false);
                    cui_table_cell_text(ui, hist_copy[i].from_text);
                    cui_table_cell_text(ui, hist_copy[i].to_text);
                    cui_table_cell(ui);
                    cui_badge(ui, hist_copy[i].to_lang == KH_LANG_FA ? "FA" : "EN",
                              .tone = hist_copy[i].to_lang == KH_LANG_FA ? CUI_TONE_ACCENT : CUI_TONE_INFO,
                              .size = CUI_SIZE_SM);
                    cui_table_cell(ui);
                    cui_badge(ui, hist_copy[i].manual ? kh_tr(s, "دستی", "Manual") : kh_tr(s, "خودکار", "Auto"),
                              .tone = hist_copy[i].manual ? CUI_TONE_VIOLET : CUI_TONE_SUCCESS,
                              .size = CUI_SIZE_SM);
                    cui_pop_id(ui);
                }
            }
        }
    }
}

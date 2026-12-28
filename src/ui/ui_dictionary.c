#include "app_state.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool icontains(const char *hay, const char *needle) {
    size_t nlen;
    const char *p;
    if (!needle || needle[0] == '\0') return true;
    if (!hay) return false;
    nlen = strlen(needle);
    for (p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

void kh_ui_draw_dictionary(cui_ctx *ui, kh_app_state_t *s) {
    char cnt_exc[24], cnt_app[24];
    int i, shown;

    snprintf(cnt_exc, sizeof(cnt_exc), "%d", s->cfg.exception_count);
    snprintf(cnt_app, sizeof(cnt_app), "%d", s->cfg.excluded_app_count);

    /* 1. User Exceptions Card */
    cui_card(ui, .gap = 14) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 10, .wrap = true, .width = CUI_FILL) {
            cui_heading(ui, kh_tr(s, "کلمات استثنا (هرگز تبدیل نشوند)", "Exception Words (Never Convert)"), 4);
            cui_badge(ui, cnt_exc, .tone = CUI_TONE_TEAL, .size = CUI_SIZE_SM);
            cui_spacer(ui);
            cui_search(ui, "flt_exc", s->filter_exception, sizeof(s->filter_exception),
                       .placeholder = kh_tr(s, "جست‌وجو...", "Filter..."), .size = CUI_SIZE_SM, .width = CUI_PX(180));
        }
        cui_secondary(ui, kh_tr(s,
            "اسم‌های خاص، مخفف‌ها یا کلماتی که با Ctrl+Z یاد گرفته شده‌اند. روی هر تگ کلیک کن تا حذف شود.",
            "Custom names, acronyms, or Ctrl+Z learned words. Click any tag to remove it."));

        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            int flags = cui_input(ui, "new_exc", s->new_exception, sizeof(s->new_exception),
                                  .placeholder = kh_tr(s, "مثلاً: Khiyar یا 0xramin", "e.g. Khiyar or 0xramin"),
                                  .icon = CUI_ICON_TAG);
            bool submit = (flags & CUI_SUBMITTED) != 0;
            if (cui_button(ui, kh_tr(s, "افزودن", "Add"), .icon = CUI_ICON_PLUS, .variant = CUI_BUTTON_PRIMARY) || submit) {
                if (s->new_exception[0] != '\0' && kh_config_add_exception(&s->cfg, s->new_exception)) {
                    if (s->platform) kh_platform_sync_config(s->platform, &s->cfg);
                    else kh_config_apply_exceptions_to_dict(&s->cfg, &s->dict);
                    s->new_exception[0] = '\0';
                    s->dirty = true;
                }
            }
        }

        shown = 0;
        cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL) {
            for (i = 0; i < s->cfg.exception_count; i++) {
                if (!icontains(s->cfg.exceptions[i], s->filter_exception)) continue;
                shown++;
                cui_push_id_int(ui, i);
                if (cui_status_tag(ui, s->cfg.exceptions[i], CUI_TAG_CUSTOM,
                                   .icon = CUI_ICON_TAG, .tone = CUI_TONE_TEAL,
                                   .size = CUI_SIZE_SM, .removable = true)) {
                    kh_config_remove_exception(&s->cfg, i);
                    if (s->platform) kh_platform_sync_config(s->platform, &s->cfg);
                    else kh_config_apply_exceptions_to_dict(&s->cfg, &s->dict);
                    s->dirty = true;
                    cui_pop_id(ui);
                    break;
                }
                cui_pop_id(ui);
            }
        }
        if (shown == 0) {
            cui_secondary(ui, s->cfg.exception_count == 0
                                  ? kh_tr(s, "هنوز استثنایی ثبت نشده است.", "No custom exceptions yet.")
                                  : kh_tr(s, "موردی با این فیلتر پیدا نشد.", "No matching exceptions."));
        }
    }

    /* 2. Excluded Apps Card */
    cui_card(ui, .gap = 14) {
        cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 10, .wrap = true, .width = CUI_FILL) {
            cui_heading(ui, kh_tr(s, "برنامه‌های فقط-انگلیسی (مستثنی)", "Excluded Apps (English-Only)"), 4);
            cui_badge(ui, cnt_app, .tone = CUI_TONE_VIOLET, .size = CUI_SIZE_SM);
            cui_spacer(ui);
            cui_search(ui, "flt_app", s->filter_app, sizeof(s->filter_app),
                       .placeholder = kh_tr(s, "جست‌وجو...", "Filter..."), .size = CUI_SIZE_SM, .width = CUI_PX(180));
        }
        cui_secondary(ui, kh_tr(s,
            "در این برنامه‌ها (ترمینال‌ها و IDEها) موتور خودکار متوقف می‌ماند. روی هر تگ کلیک کن تا حذف شود.",
            "Automatic conversion pauses while these apps have focus. Click any tag to remove it."));

        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            int flags = cui_input(ui, "new_app", s->new_app, sizeof(s->new_app),
                                  .placeholder = kh_tr(s, "مثلاً: nvim.exe یا kitty", "e.g. nvim.exe or kitty"),
                                  .icon = CUI_ICON_TERMINAL);
            bool submit = (flags & CUI_SUBMITTED) != 0;
            if (cui_button(ui, kh_tr(s, "افزودن", "Add"), .icon = CUI_ICON_PLUS, .variant = CUI_BUTTON_PRIMARY) || submit) {
                if (s->new_app[0] != '\0' && kh_config_add_excluded_app(&s->cfg, s->new_app)) {
                    s->new_app[0] = '\0';
                    s->dirty = true;
                }
            }
        }

        shown = 0;
        cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL) {
            for (i = 0; i < s->cfg.excluded_app_count; i++) {
                if (!icontains(s->cfg.excluded_apps[i], s->filter_app)) continue;
                shown++;
                cui_push_id_int(ui, 1000 + i);
                if (cui_status_tag(ui, s->cfg.excluded_apps[i], CUI_TAG_CUSTOM,
                                   .icon = CUI_ICON_TERMINAL, .tone = CUI_TONE_VIOLET,
                                   .size = CUI_SIZE_SM, .removable = true)) {
                    kh_config_remove_excluded_app(&s->cfg, i);
                    s->dirty = true;
                    cui_pop_id(ui);
                    break;
                }
                cui_pop_id(ui);
            }
        }
        if (shown == 0) {
            cui_secondary(ui, kh_tr(s, "موردی پیدا نشد.", "No matching apps."));
        }
    }
}

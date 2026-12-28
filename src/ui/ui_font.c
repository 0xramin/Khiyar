#include "app_state.h"

#include <stdio.h>

static cui_font try_load_one(cui_ctx *ui, const char *path) {
    FILE *fp;
    if (!path || path[0] == '\0') return -1;
    fp = fopen(path, "rb");
    if (!fp) return -1;
    fclose(fp);
    return cui_font_load_file(ui, path);
}

void kh_ui_load_persian_fonts(cui_ctx *ui, kh_app_state_t *s) {
    char exe_dir[512];
    char p_reg[768];
    char p_med[768];
    cui_font reg = -1;
    cui_font med = -1;
    size_t i;

    static const char *const k_reg_candidates[] = {
        "assets/fonts/Vazirmatn-Regular.ttf",
        "../assets/fonts/Vazirmatn-Regular.ttf",
        "../../assets/fonts/Vazirmatn-Regular.ttf",
#if defined(_WIN32)
        "C:/Windows/Fonts/tahoma.ttf",
        "C:/Windows/Fonts/segoeui.ttf",
#elif defined(__APPLE__)
        "/System/Library/Fonts/GeezaPro.ttc",
        "/Library/Fonts/Arial Unicode.ttf",
#else
        "/usr/share/fonts/truetype/vazirmatn/Vazirmatn-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
#endif
    };
    static const char *const k_med_candidates[] = {
        "assets/fonts/Vazirmatn-Medium.ttf",
        "../assets/fonts/Vazirmatn-Medium.ttf",
        "../../assets/fonts/Vazirmatn-Medium.ttf",
#if defined(_WIN32)
        "C:/Windows/Fonts/tahomabd.ttf",
        "C:/Windows/Fonts/segoeuib.ttf",
#elif defined(__APPLE__)
        "/System/Library/Fonts/GeezaPro.ttc",
#else
        "/usr/share/fonts/truetype/vazirmatn/Vazirmatn-Medium.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
#endif
    };

    if (s->fonts_loaded) return;
    s->fonts_loaded = true;

    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        snprintf(p_reg, sizeof(p_reg), "%s/assets/fonts/Vazirmatn-Regular.ttf", exe_dir);
        snprintf(p_med, sizeof(p_med), "%s/assets/fonts/Vazirmatn-Medium.ttf", exe_dir);
        reg = try_load_one(ui, p_reg);
        med = try_load_one(ui, p_med);
        if (reg < 0) {
            snprintf(p_reg, sizeof(p_reg), "%s/../share/khiyar/assets/fonts/Vazirmatn-Regular.ttf", exe_dir);
            reg = try_load_one(ui, p_reg);
        }
        if (med < 0) {
            snprintf(p_med, sizeof(p_med), "%s/../share/khiyar/assets/fonts/Vazirmatn-Medium.ttf", exe_dir);
            med = try_load_one(ui, p_med);
        }
    }

    for (i = 0; reg < 0 && i < sizeof(k_reg_candidates) / sizeof(k_reg_candidates[0]); i++) {
        reg = try_load_one(ui, k_reg_candidates[i]);
    }
    for (i = 0; med < 0 && i < sizeof(k_med_candidates) / sizeof(k_med_candidates[0]); i++) {
        med = try_load_one(ui, k_med_candidates[i]);
    }
    if (med < 0) med = reg;

    if (reg >= 0) {
        /* Preserve CUI's built-in faces as fallback for any extra symbols before promoting Vazirmatn */
        cui_font_add_fallback(ui, reg, CUI_FONT_BODY);
        if (med != reg) {
            cui_font_add_fallback(ui, med, CUI_FONT_MEDIUM);
        }
        /* Make Vazirmatn the primary UI font so CUI uses Vazirmatn's real ascent/descent
         * metrics for vertical centering inside buttons, tiles, badges, and inputs. */
        cui_font_set_role(ui, CUI_FONT_BODY, reg);
        cui_font_set_role(ui, CUI_FONT_MEDIUM, med);
        cui_font_set_role(ui, CUI_FONT_DISPLAY, med);
        cui_font_add_fallback(ui, CUI_FONT_MONO, reg);
        s->font_found = true;
    }
}

void kh_ui_load_logo(cui_ctx *ui, kh_app_state_t *s) {
    char exe_dir[512];
    char p[768];
    int w = 0, h = 0;
    size_t i;
    static const char *const k_logo_candidates[] = {
        "assets/icons/khiyar.png",
        "../assets/icons/khiyar.png",
        "../../assets/icons/khiyar.png"
    };

    if (!ui || !s || s->logo_loaded) return;
    s->logo_loaded = true;

    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        snprintf(p, sizeof(p), "%s/assets/icons/khiyar.png", exe_dir);
        s->logo_tex = cui_image_load(ui, p, &w, &h);
        if (!s->logo_tex) {
            snprintf(p, sizeof(p), "%s/../share/khiyar/assets/icons/khiyar.png", exe_dir);
            s->logo_tex = cui_image_load(ui, p, &w, &h);
        }
    }
    for (i = 0; !s->logo_tex && i < sizeof(k_logo_candidates) / sizeof(k_logo_candidates[0]); i++) {
        s->logo_tex = cui_image_load(ui, k_logo_candidates[i], &w, &h);
    }
}

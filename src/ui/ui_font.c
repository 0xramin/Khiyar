#include "app_state.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ---- Crisp Exact-DPI Vector Rasterizer for assets/icons/khiyar.svg (460x460 viewBox) ----
 * CUI's cui_image_load uses GL_LINEAR without mipmaps, so downscaling a 256x256 PNG to 20px
 * looks blurry. Rasterizing the exact SVG cubic-Bezier paths at 1:1 physical pixels with 4x4 SSAA
 * produces razor-sharp edges at every size (20pt, 24pt, 36pt) and every DPI scale. */

typedef struct kh_svg_poly {
    float x[512];
    float y[512];
    int n;
    float minx, maxx, miny, maxy;
    unsigned char r, g, b;
} kh_svg_poly_t;

static void svg_poly_push(kh_svg_poly_t *p, float x, float y) {
    if (p->n >= 512) return;
    if (p->n == 0) {
        p->minx = p->maxx = x;
        p->miny = p->maxy = y;
    } else {
        if (x < p->minx) p->minx = x;
        if (x > p->maxx) p->maxx = x;
        if (y < p->miny) p->miny = y;
        if (y > p->maxy) p->maxy = y;
    }
    p->x[p->n] = x;
    p->y[p->n] = y;
    p->n++;
}

static void svg_skip_ws(const char **s) {
    while (**s == ' ' || **s == '\t' || **s == '\r' || **s == '\n' || **s == ',') (*s)++;
}

static bool svg_read_num(const char **s, float *out) {
    char *end = NULL;
    svg_skip_ws(s);
    if (**s == '\0') return false;
    *out = strtof(*s, &end);
    if (end == *s) return false;
    *s = end;
    return true;
}

static void svg_add_cubic(kh_svg_poly_t *p,
                          float x0, float y0, float x1, float y1,
                          float x2, float y2, float x3, float y3) {
    const int steps = 16;
    int i;
    for (i = 1; i <= steps; i++) {
        float t = (float)i / (float)steps;
        float u = 1.0f - t;
        float b0 = u * u * u;
        float b1 = 3.0f * u * u * t;
        float b2 = 3.0f * u * t * t;
        float b3 = t * t * t;
        svg_poly_push(p,
                      b0 * x0 + b1 * x1 + b2 * x2 + b3 * x3,
                      b0 * y0 + b1 * y1 + b2 * y2 + b3 * y3);
    }
}

static void svg_parse_path(const char *d, kh_svg_poly_t *p,
                           unsigned char r, unsigned char g, unsigned char b) {
    const char *s = d;
    char cmd = 0, prev_cmd = 0;
    float cx = 0, cy = 0, sx = 0, sy = 0;
    float prev_c2x = 0, prev_c2y = 0;

    memset(p, 0, sizeof(*p));
    p->r = r; p->g = g; p->b = b;

    while (*s) {
        svg_skip_ws(&s);
        if (*s == '\0') break;
        if (isalpha((unsigned char)*s)) {
            cmd = *s++;
        }
        if (cmd == 'Z' || cmd == 'z') {
            cx = sx; cy = sy;
            prev_cmd = cmd;
            cmd = 0;
            continue;
        }
        if (cmd == 'M' || cmd == 'm') {
            float x, y;
            if (!svg_read_num(&s, &x) || !svg_read_num(&s, &y)) break;
            if (cmd == 'm') { cx += x; cy += y; } else { cx = x; cy = y; }
            sx = cx; sy = cy;
            svg_poly_push(p, cx, cy);
            prev_cmd = cmd;
            cmd = (cmd == 'm') ? 'l' : 'L';
        } else if (cmd == 'L' || cmd == 'l') {
            float x, y;
            if (!svg_read_num(&s, &x) || !svg_read_num(&s, &y)) break;
            if (cmd == 'l') { cx += x; cy += y; } else { cx = x; cy = y; }
            svg_poly_push(p, cx, cy);
            prev_cmd = cmd;
        } else if (cmd == 'H' || cmd == 'h') {
            float x;
            if (!svg_read_num(&s, &x)) break;
            cx = (cmd == 'h') ? (cx + x) : x;
            svg_poly_push(p, cx, cy);
            prev_cmd = cmd;
        } else if (cmd == 'V' || cmd == 'v') {
            float y;
            if (!svg_read_num(&s, &y)) break;
            cy = (cmd == 'v') ? (cy + y) : y;
            svg_poly_push(p, cx, cy);
            prev_cmd = cmd;
        } else if (cmd == 'C' || cmd == 'c') {
            float x1, y1, x2, y2, x3, y3;
            if (!svg_read_num(&s, &x1) || !svg_read_num(&s, &y1) ||
                !svg_read_num(&s, &x2) || !svg_read_num(&s, &y2) ||
                !svg_read_num(&s, &x3) || !svg_read_num(&s, &y3)) break;
            if (cmd == 'c') {
                x1 += cx; y1 += cy;
                x2 += cx; y2 += cy;
                x3 += cx; y3 += cy;
            }
            svg_add_cubic(p, cx, cy, x1, y1, x2, y2, x3, y3);
            prev_c2x = x2; prev_c2y = y2;
            cx = x3; cy = y3;
            prev_cmd = cmd;
        } else if (cmd == 'S' || cmd == 's') {
            float x1, y1, x2, y2, x3, y3;
            if (!svg_read_num(&s, &x2) || !svg_read_num(&s, &y2) ||
                !svg_read_num(&s, &x3) || !svg_read_num(&s, &y3)) break;
            if (prev_cmd == 'C' || prev_cmd == 'c' || prev_cmd == 'S' || prev_cmd == 's') {
                x1 = 2.0f * cx - prev_c2x;
                y1 = 2.0f * cy - prev_c2y;
            } else {
                x1 = cx; y1 = cy;
            }
            if (cmd == 's') {
                x2 += cx; y2 += cy;
                x3 += cx; y3 += cy;
            }
            svg_add_cubic(p, cx, cy, x1, y1, x2, y2, x3, y3);
            prev_c2x = x2; prev_c2y = y2;
            cx = x3; cy = y3;
            prev_cmd = cmd;
        } else {
            break;
        }
    }
}

static bool svg_poly_contains(const kh_svg_poly_t *p, float px, float py) {
    bool inside = false;
    int i, j;
    if (px < p->minx || px > p->maxx || py < p->miny || py > p->maxy || p->n < 3) {
        return false;
    }
    for (i = 0, j = p->n - 1; i < p->n; j = i++) {
        float yi = p->y[i], yj = p->y[j];
        if ((yi > py) != (yj > py)) {
            float xi = p->x[i], xj = p->x[j];
            float xint = (xj - xi) * (py - yi) / (yj - yi) + xi;
            if (px < xint) inside = !inside;
        }
    }
    return inside;
}

cui_texture kh_ui_rasterize_logo_svg(cui_ctx *ui, int px_size) {
    /* Exact path geometry & colors from assets/icons/khiyar.svg (460x460 viewBox) */
    static const struct {
        unsigned char r, g, b;
        const char *d;
    } k_layers[7] = {
        { 18, 99, 18,
          "M229.59,459.97c-64.02,0-119.92-25.2-164.49-71.72C23.59,344.73,0,291.88,0,231.12,0,163.91,22.96,108.09,66.83,64.89,111.02,23.07,170.26,0,229.62,0s120.12,23.07,163.29,64.89c43.87,42.82,67.09,99.04,67.09,166.23,0,60.75-22.76,113.63-66.25,157.91-44.77,45.77-102.03,70.97-164.09,70.97l-.07-.03Z" },
        { 192, 235, 120,
          "M229.59,413.55c-50.37,0-97.6-21.76-132.7-58.53-32.81-34.78-51.73-77.49-51.73-123.26,0-56.29,18.92-103.41,54.82-138.62,35.52-33.38,82.86-49.59,129.58-49.59s94.58,17.1,130.08,50.36c36.67,34.46,55.52,81.57,55.52,137.82,0,46.78-18.85,90.25-54.69,125.95-36.35,35.74-82.93,55.79-130.89,55.79v.08Z" },
        { 255, 255, 255,
          "M229.77,199.44c-11.46,0-30.08-36.42-30.08-59.26s15.04-36.29,31.1-36.29,29.31,13.5,29.31,35.52c0,27.14-20.22,60.03-30.34,60.03h.01Z" },
        { 255, 255, 255,
          "M197.39,213.11c-2.05,10.5-36.86,16.9-55.49,14.85-25.92-3.33-38.59-20.74-37.89-36.86,.83-14.85,12.35-23.42,30.72-21.95,26.82,2.3,64.77,33.41,62.66,43.97h0Z" },
        { 255, 255, 255,
          "M206.69,250.16c8.26,7.17-2.05,46.21-16.7,64.19-14.4,16.19-32.06,17.92-44.29,8.64-11.78-8.96-13.89-25.66-4.61-39.68,15.04-22.78,57.15-39.81,65.6-33.15h0Z" },
        { 255, 255, 255,
          "M262.39,213.07c2.05,10.5,36.86,16.9,55.49,14.85,25.92-3.33,38.21-20.1,37.76-36.35-.45-15.36-12.22-23.74-30.14-22.4-27.14,2.18-65.22,33.28-63.1,43.9h0Z" },
        { 255, 255, 255,
          "M253.09,250.17c-8.26,7.17,2.94,46.98,17.41,64.58,13.76,15.23,31.87,17.6,43.97,8.64,12.16-9.15,13.63-25.79,4.74-39.74-15.17-23.23-57.47-40.13-66.11-33.47h0Z" }
    };
    static kh_svg_poly_t polys[7];
    static bool parsed = false;
    unsigned char *rgba;
    cui_texture tex;
    int x, y, sx, sy, li;
    float inv_scale;

    if (!ui || px_size < 8) return 0;
    if (px_size > 256) px_size = 256;

    if (!parsed) {
        for (li = 0; li < 7; li++) {
            svg_parse_path(k_layers[li].d, &polys[li], k_layers[li].r, k_layers[li].g, k_layers[li].b);
        }
        parsed = true;
    }

    rgba = (unsigned char *)calloc((size_t)px_size * (size_t)px_size * 4u, 1u);
    if (!rgba) return 0;

    inv_scale = 460.0f / (float)px_size;
    for (y = 0; y < px_size; y++) {
        for (x = 0; x < px_size; x++) {
            int sum_r = 0, sum_g = 0, sum_b = 0, sum_a = 0;
            for (sy = 0; sy < 4; sy++) {
                float vy = ((float)y + ((float)sy + 0.5f) * 0.25f) * inv_scale;
                for (sx = 0; sx < 4; sx++) {
                    float vx = ((float)x + ((float)sx + 0.5f) * 0.25f) * inv_scale;
                    for (li = 6; li >= 0; li--) {
                        if (svg_poly_contains(&polys[li], vx, vy)) {
                            sum_r += polys[li].r;
                            sum_g += polys[li].g;
                            sum_b += polys[li].b;
                            sum_a += 1;
                            break;
                        }
                    }
                }
            }
            if (sum_a > 0) {
                size_t idx = ((size_t)y * (size_t)px_size + (size_t)x) * 4u;
                rgba[idx + 0] = (unsigned char)((sum_r + sum_a / 2) / sum_a);
                rgba[idx + 1] = (unsigned char)((sum_g + sum_a / 2) / sum_a);
                rgba[idx + 2] = (unsigned char)((sum_b + sum_a / 2) / sum_a);
                rgba[idx + 3] = (unsigned char)((sum_a * 255 + 8) / 16);
            }
        }
    }

    tex = cui_image_create(ui, px_size, px_size, rgba);
    free(rgba);
    return tex;
}

void kh_ui_load_logo(cui_ctx *ui, kh_app_state_t *s) {
    float dpi;
    int px_hero, px_bar;
    if (!ui || !s) return;
    dpi = cui_dpi_scale(ui);
    if (dpi < 1.0f) dpi = 1.0f;
    if (s->logo_loaded && fabsf(dpi - s->logo_dpi) < 0.01f) return;

    if (s->logo_tex) { cui_image_destroy(ui, s->logo_tex); s->logo_tex = 0; }
    if (s->logo_tex_sm) { cui_image_destroy(ui, s->logo_tex_sm); s->logo_tex_sm = 0; }

    px_hero = (int)(36.0f * dpi + 0.5f);
    px_bar  = (int)(20.0f * dpi + 0.5f);
    s->logo_tex    = kh_ui_rasterize_logo_svg(ui, px_hero);
    s->logo_tex_sm = kh_ui_rasterize_logo_svg(ui, px_bar);
    s->logo_dpi = dpi;
    s->logo_loaded = true;
}

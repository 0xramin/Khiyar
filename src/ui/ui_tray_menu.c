#include "ui_tray_menu.h"

#include <cui/cui_render.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#elif defined(__linux__)
#include <dlfcn.h>
#include <stdint.h>
#endif

/* Logical dimensions:
 * - Concentric radii: outer card radius = 16pt, pad = 10pt, inner cards/controls = 8..10pt
 * - Shadow padding exceeds 3*sigma of the ambient shadow (blur=18 -> 3*sigma=27pt, off_y=8 -> 35pt bottom)
 *   so shadow alpha is strictly 0 before every window edge. */
#define KH_TRAY_PAD_X      32
#define KH_TRAY_PAD_TOP    24
#define KH_TRAY_PAD_BOTTOM 40
#define KH_TRAY_CARD_W     288
#define KH_TRAY_CARD_H     384
#define KH_TRAY_CARD_RAD   16.0f
#define KH_TRAY_WIN_W      (KH_TRAY_CARD_W + KH_TRAY_PAD_X * 2)
#define KH_TRAY_WIN_H      (KH_TRAY_CARD_H + KH_TRAY_PAD_TOP + KH_TRAY_PAD_BOTTOM)

struct kh_tray_menu {
    kh_app_state_t *state;
    cui_ctx *ui;
    cui_sw_renderer *sw;
    cui_texture logo_tex;
    bool assets_loaded;
    bool visible;
    bool closing;
    bool close_after_frame;
    float anim_t;         /* 0.0 (hidden) -> 1.0 (fully open) */
    uint64_t last_tick_ms;
    int anchor_x, anchor_y;
    int slide_dir;        /* +1 slides up from taskbar, -1 slides down from top bar */
    float scale;
    unsigned char *pixels;
    int px_w, px_h;

#if defined(_WIN32)
    HWND hwnd;
    HDC mem_dc;
    HBITMAP dib;
    void *dib_bits;
    int dib_w, dib_h;
    bool tracking_mouse;
#elif defined(__linux__)
    void *x11_lib;
    void *x11_dpy;
    unsigned long x11_win;
    void *x11_gc;
    int x11_depth;
    void *x11_visual;
#elif defined(__APPLE__)
    void *mac_popup;
#endif
};

static uint64_t tray_now_ms(void) {
#if defined(_WIN32)
    return (uint64_t)GetTickCount64();
#else
    return 0;
#endif
}

static float ease_out_cubic(float t) {
    float u;
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    u = 1.0f - t;
    return 1.0f - u * u * u;
}

static void load_tray_assets(kh_tray_menu_t *tm) {
    char exe_dir[512];
    char p_reg[768], p_med[768], p_logo[768];
    cui_font reg = -1, med = -1;
    int lw = 0, lh = 0;
    size_t i;
    static const char *const k_reg[] = {
        "assets/fonts/Vazirmatn-Regular.ttf",
        "../assets/fonts/Vazirmatn-Regular.ttf",
        "../../assets/fonts/Vazirmatn-Regular.ttf"
    };
    static const char *const k_med[] = {
        "assets/fonts/Vazirmatn-Medium.ttf",
        "../assets/fonts/Vazirmatn-Medium.ttf",
        "../../assets/fonts/Vazirmatn-Medium.ttf"
    };
    static const char *const k_logo[] = {
        "assets/icons/khiyar.png",
        "../assets/icons/khiyar.png",
        "../../assets/icons/khiyar.png"
    };

    if (!tm || !tm->ui || tm->assets_loaded) return;
    tm->assets_loaded = true;

    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        snprintf(p_reg, sizeof(p_reg), "%s/assets/fonts/Vazirmatn-Regular.ttf", exe_dir);
        snprintf(p_med, sizeof(p_med), "%s/assets/fonts/Vazirmatn-Medium.ttf", exe_dir);
        snprintf(p_logo, sizeof(p_logo), "%s/assets/icons/khiyar.png", exe_dir);
        reg = cui_font_load_file(tm->ui, p_reg);
        med = cui_font_load_file(tm->ui, p_med);
        tm->logo_tex = cui_image_load(tm->ui, p_logo, &lw, &lh);
    }
    for (i = 0; reg < 0 && i < sizeof(k_reg) / sizeof(k_reg[0]); i++) {
        reg = cui_font_load_file(tm->ui, k_reg[i]);
    }
    for (i = 0; med < 0 && i < sizeof(k_med) / sizeof(k_med[0]); i++) {
        med = cui_font_load_file(tm->ui, k_med[i]);
    }
    if (med < 0) med = reg;
    if (reg >= 0) {
        cui_font_add_fallback(tm->ui, reg, CUI_FONT_BODY);
        if (med != reg) cui_font_add_fallback(tm->ui, med, CUI_FONT_MEDIUM);
        cui_font_set_role(tm->ui, CUI_FONT_BODY, reg);
        cui_font_set_role(tm->ui, CUI_FONT_MEDIUM, med);
        cui_font_set_role(tm->ui, CUI_FONT_DISPLAY, med);
        cui_font_add_fallback(tm->ui, CUI_FONT_MONO, reg);
    }
    for (i = 0; !tm->logo_tex && i < sizeof(k_logo) / sizeof(k_logo[0]); i++) {
        tm->logo_tex = cui_image_load(tm->ui, k_logo[i], &lw, &lh);
    }
}

static void sync_tray_theme(kh_tray_menu_t *tm) {
    kh_app_state_t *s;
    cui_theme_mode mode;
    if (!tm || !tm->ui || !tm->state) return;
    s = tm->state;
    if (s->app) {
        mode = cui_get_theme_mode(cui_app_ui(s->app));
    } else {
        mode = (s->cfg.theme_mode == 2) ? CUI_THEME_DARK : CUI_THEME_LIGHT;
    }
    if (cui_get_theme_mode(tm->ui) != mode) {
        cui_set_theme(tm->ui, mode);
    }
    if (cui_get_accent(tm->ui) != (cui_accent)s->cfg.accent) {
        cui_set_accent(tm->ui, (cui_accent)s->cfg.accent);
    }
}

static void show_main_window_at(kh_tray_menu_t *tm, int section) {
    kh_app_state_t *s = tm->state;
    if (!s) return;
    if (section >= 0) s->section = section;
    if (s->platform) kh_platform_show_from_tray(s->platform);
    if (s->app) cui_app_wake(s->app);
    tm->close_after_frame = true;
}

static void paint_tray_card_backdrop(cui_ctx *ui, cui_rect win_r, void *user) {
    int is_dark = user ? *(const int *)user : 0;
    cui_rect r = {
        win_r.x + (float)KH_TRAY_PAD_X,
        win_r.y + (float)KH_TRAY_PAD_TOP,
        (float)KH_TRAY_CARD_W,
        (float)KH_TRAY_CARD_H
    };
    cui_corners rad = CUI_CORNERS(KH_TRAY_CARD_RAD);
    /* Calibrated dual-layer OS desktop flyout shadow: crisp contact + soft ambient drop */
    cui_color c_ambient = { 0, 0, 0, (uint8_t)(is_dark ? 52 : 30) };
    cui_color c_contact = { 0, 0, 0, (uint8_t)(is_dark ? 68 : 38) };
    cui_draw_shadow(ui, r, rad, 18.0f, -2.0f, (cui_vec2){ 0.0f, 8.0f }, c_ambient);
    cui_draw_shadow(ui, r, rad, 6.0f, 0.0f, (cui_vec2){ 0.0f, 2.0f }, c_contact);
    /* Uniform 1px border all around all 4 edges & corners (no mismatched top-edge rim) */
    cui_draw_rect_border(ui, r, rad, CUI_COLOR_SURFACE, CUI_COLOR_BORDER, 1.0f);
}

static void draw_tray_menu_ui(kh_tray_menu_t *tm) {
    cui_ctx *ui = tm->ui;
    kh_app_state_t *s = tm->state;
    cui_direction dir = (s->cfg.ui_lang == KH_UI_FA) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR;
    kh_lang_t active_lang;
    uint64_t total_conv;
    bool is_dark = (cui_get_theme_mode(ui) == CUI_THEME_DARK);
    int dark_flag = is_dark ? 1 : 0;

    kh_mutex_lock(&s->state_lock);
    active_lang = s->active_lang;
    total_conv = s->total_conversions;
    kh_mutex_unlock(&s->state_lock);
    (void)total_conv;

    cui_box(ui, .dir = CUI_STACK, .width = CUI_PX(KH_TRAY_WIN_W), .height = CUI_PX(KH_TRAY_WIN_H)) {
        /* Layer 0: Unclipped full-window shadow + uniform rounded card surface */
        cui_canvas(ui, "kh_tray_bg", CUI_PX(KH_TRAY_WIN_W), CUI_PX(KH_TRAY_WIN_H),
                   paint_tray_card_backdrop, &dark_flag, sizeof(dark_flag));

        /* Layer 1: Interactive CUI content aligned inside the card rect */
        cui_column(ui, .direction = dir, .width = CUI_PX(KH_TRAY_WIN_W), .height = CUI_PX(KH_TRAY_WIN_H),
                   .pad_left = KH_TRAY_PAD_X, .pad_right = KH_TRAY_PAD_X,
                   .pad_top = KH_TRAY_PAD_TOP, .pad_bottom = KH_TRAY_PAD_BOTTOM) {
            cui_column(ui, .width = CUI_PX(KH_TRAY_CARD_W), .height = CUI_PX(KH_TRAY_CARD_H),
                       .pad = 12, .gap = 10) {
            /* 1. Brand Header: Cucumber Logo + Name + Live Status + Layout Pill */
            cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 8, .width = CUI_FILL) {
                if (tm->logo_tex) {
                    cui_image(ui, tm->logo_tex, .width = CUI_PX(24), .height = CUI_PX(24));
                }
                cui_column(ui, .gap = 1) {
                    cui_text(ui, kh_tr(s, "خیار", "Khiyar"), .font = CUI_FONT_MEDIUM, .size = 14);
                    cui_text(ui,
                             s->cfg.enabled ? kh_tr(s, "دستیار تایپ فعال", "Smart Typing Active")
                                            : kh_tr(s, "موتور متوقف است", "Engine Paused"),
                             .size = 11,
                             .color = s->cfg.enabled ? CUI_COLOR_ACCENT : CUI_COLOR_TEXT_SECONDARY);
                }
                cui_spacer(ui);
                cui_badge(ui, active_lang == KH_LANG_FA ? "FA" : "EN",
                          .tone = active_lang == KH_LANG_FA ? CUI_TONE_ACCENT : CUI_TONE_INFO,
                          .size = CUI_SIZE_SM);
            }

            /* 2. Primary Pause / Resume CTA */
            if (cui_button(ui,
                           s->cfg.enabled ? kh_tr(s, "توقف موقت موتور", "Pause Engine")
                                          : kh_tr(s, "فعال‌سازی موتور", "Enable Engine"),
                           .icon = s->cfg.enabled ? CUI_ICON_PAUSE : CUI_ICON_PLAY,
                           .variant = s->cfg.enabled ? CUI_BUTTON_SECONDARY : CUI_BUTTON_PRIMARY,
                           .size = CUI_SIZE_SM, .full_width = true)) {
                s->cfg.enabled = !s->cfg.enabled;
                if (s->platform) kh_platform_set_enabled(s->platform, s->cfg.enabled);
                kh_app_save_and_sync(s, NULL);
                if (s->app) cui_app_wake(s->app);
            }

            /* 3. Quick Toggles Inset Box (concentric 8pt radius inside 16pt card with 10pt pad) */
            cui_column(ui, .width = CUI_FILL, .bg = CUI_COLOR_SURFACE_MUTED,
                       .radius = 8, .border = 1, .border_color = CUI_COLOR_BORDER_SUBTLE,
                       .pad = 10, .gap = 8) {
                bool changed = false;
                cui_row(ui, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                    cui_text(ui, kh_tr(s, "نیم‌فاصلهٔ خودکار (ZWNJ)", "Auto Half-space (ZWNJ)"), .size = 12);
                    cui_spacer(ui);
                    if (cui_switch(ui, "##tray_zwnj", &s->cfg.auto_zwnj)) changed = true;
                }
                cui_row(ui, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                    cui_text(ui, kh_tr(s, "تثبیت متن دوزبانه (BiDi)", "BiDi Mixed-Text Isolate"), .size = 12);
                    cui_spacer(ui);
                    if (cui_switch(ui, "##tray_bidi", &s->cfg.stabilize_bidi)) changed = true;
                }
                cui_row(ui, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                    cui_text(ui, kh_tr(s, "محافظ رمز و پرداخت", "Password & Payment Guard"), .size = 12);
                    cui_spacer(ui);
                    if (cui_switch(ui, "##tray_guard", &s->cfg.protect_passwords)) changed = true;
                }
                if (changed) {
                    kh_app_save_and_sync(s, NULL);
                    if (s->app) cui_app_wake(s->app);
                }
            }

            cui_separator(ui);

            /* 4. Quick Navigation Items */
            cui_column(ui, .width = CUI_FILL, .gap = 2) {
                if (cui_nav_item(ui, kh_tr(s, "باز کردن پنجرهٔ خیار", "Open Khiyar Dashboard"),
                                 .icon = CUI_ICON_LAYOUT_DASHBOARD)) {
                    show_main_window_at(tm, 0);
                }
                if (cui_nav_item(ui, kh_tr(s, "تنظیمات تایپ و شورتکات‌ها", "Typing & Hotkey Settings"),
                                 .icon = CUI_ICON_SLIDERS_HORIZONTAL)) {
                    show_main_window_at(tm, 1);
                }
                if (cui_nav_item(ui, kh_tr(s, "مدیریت فونت مرورگرها", "Browser Font Manager"),
                                 .icon = CUI_ICON_TYPE)) {
                    show_main_window_at(tm, 4);
                }
            }

            cui_spacer(ui);
            cui_separator(ui);

            /* 5. Bottom Utility Bar: Language Toggle + Theme Toggle + Quit */
            cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 6, .width = CUI_FILL) {
                if (cui_icon_button(ui, CUI_ICON_GLOBE, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                                    .tooltip = s->cfg.ui_lang == KH_UI_FA ? "Switch to English" : "تغییر به فارسی")) {
                    s->cfg.ui_lang = (s->cfg.ui_lang == KH_UI_FA) ? KH_UI_EN : KH_UI_FA;
                    kh_app_save_and_sync(s, NULL);
                    if (s->app) cui_app_wake(s->app);
                }
                if (cui_icon_button(ui, is_dark ? CUI_ICON_SUN : CUI_ICON_MOON,
                                    .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                                    .tooltip = kh_tr(s, "تغییر تم روشن / تیره", "Toggle Light / Dark Theme"))) {
                    cui_theme_mode next_m = is_dark ? CUI_THEME_LIGHT : CUI_THEME_DARK;
                    s->cfg.theme_mode = (next_m == CUI_THEME_DARK) ? 2 : 1;
                    if (s->app) {
                        cui_app_follow_system_theme(s->app, false);
                        cui_set_theme(cui_app_ui(s->app), next_m);
                    }
                    cui_set_theme(ui, next_m);
                    kh_app_save_and_sync(s, NULL);
                    if (s->app) cui_app_wake(s->app);
                }
                cui_spacer(ui);
                if (cui_button(ui, kh_tr(s, "خروج کامل", "Quit"),
                               .icon = CUI_ICON_LOG_OUT,
                               .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                    tm->close_after_frame = true;
                    if (s->app) cui_app_quit(s->app);
                }
            }
            }
        }
    }
}

/* Note: cui_sw_render natively outputs premultiplied alpha (matching Win32 ULW_ALPHA
 * and macOS kCGImageAlphaPremultipliedLast). Never premultiply a second time! */
static bool render_tray_buffer(kh_tray_menu_t *tm, cui_sw_format fmt, float dt) {
    const cui_draw_data *dd_orig;
    cui_draw_data dd;
    int pw, ph;
    size_t needed;

    if (!tm || !tm->ui || !tm->sw) return false;
    load_tray_assets(tm);
    sync_tray_theme(tm);

    if (tm->scale < 1.0f) tm->scale = 1.0f;
    pw = (int)(KH_TRAY_WIN_W * tm->scale + 0.5f);
    ph = (int)(KH_TRAY_WIN_H * tm->scale + 0.5f);
    if (pw <= 0 || ph <= 0) return false;

    needed = (size_t)pw * (size_t)ph * 4u;
    if (pw != tm->px_w || ph != tm->px_h || !tm->pixels) {
        unsigned char *nb = (unsigned char *)realloc(tm->pixels, needed);
        if (!nb) return false;
        tm->pixels = nb;
        tm->px_w = pw;
        tm->px_h = ph;
    }

    cui_set_viewport(tm->ui, (float)KH_TRAY_WIN_W, (float)KH_TRAY_WIN_H, tm->scale);
    cui_begin_frame(tm->ui, dt > 0.0f ? dt : (1.0f / 60.0f));
    draw_tray_menu_ui(tm);
    cui_end_frame(tm->ui);

    dd_orig = cui_get_draw_data(tm->ui);
    if (!dd_orig) return false;
    dd = *dd_orig;
    /* Transparent canvas outside the floating rounded card */
    dd.clear_color = (cui_color){ 0, 0, 0, 0 };

    cui_sw_render(tm->sw, &dd, tm->pixels, pw, ph, pw * 4, fmt);
    return true;
}

#if defined(_WIN32)

static void win32_present_popup(kh_tray_menu_t *tm, float dt) {
    HDC screen_dc;
    POINT src_pt = { 0, 0 };
    POINT dst_pt;
    SIZE sz;
    BLENDFUNCTION bf;
    float eased;
    int slide_px;

    if (!tm || !tm->hwnd || !tm->visible) return;

    if (tm->closing) {
        tm->anim_t -= dt / 0.11f;
        if (tm->anim_t <= 0.0f) {
            tm->anim_t = 0.0f;
            tm->closing = false;
            tm->visible = false;
            KillTimer(tm->hwnd, 1);
            ShowWindow(tm->hwnd, SW_HIDE);
            return;
        }
    } else if (tm->anim_t < 1.0f) {
        tm->anim_t += dt / 0.16f;
        if (tm->anim_t > 1.0f) tm->anim_t = 1.0f;
    }

    if (!render_tray_buffer(tm, CUI_SW_BGRA, dt)) return;

    if (tm->dib_w != tm->px_w || tm->dib_h != tm->px_h || !tm->dib) {
        BITMAPINFO bmi;
        if (tm->dib) { DeleteObject(tm->dib); tm->dib = NULL; }
        if (!tm->mem_dc) {
            HDC sdc = GetDC(NULL);
            tm->mem_dc = CreateCompatibleDC(sdc);
            ReleaseDC(NULL, sdc);
        }
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = tm->px_w;
        bmi.bmiHeader.biHeight = -tm->px_h; /* top-down DIB */
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        tm->dib = CreateDIBSection(tm->mem_dc, &bmi, DIB_RGB_COLORS, &tm->dib_bits, NULL, 0);
        if (!tm->dib || !tm->dib_bits) return;
        SelectObject(tm->mem_dc, tm->dib);
        tm->dib_w = tm->px_w;
        tm->dib_h = tm->px_h;
    }

    memcpy(tm->dib_bits, tm->pixels, (size_t)tm->px_w * (size_t)tm->px_h * 4u);

    eased = ease_out_cubic(tm->anim_t);
    slide_px = (int)((1.0f - eased) * 14.0f * tm->scale + 0.5f) * tm->slide_dir;
    dst_pt.x = tm->anchor_x;
    dst_pt.y = tm->anchor_y + slide_px;

    screen_dc = GetDC(NULL);
    sz.cx = tm->px_w;
    sz.cy = tm->px_h;
    memset(&bf, 0, sizeof(bf));
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = (BYTE)(eased * 255.0f + 0.5f);
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(tm->hwnd, screen_dc, &dst_pt, &sz, tm->mem_dc, &src_pt, 0, &bf, ULW_ALPHA);
    ReleaseDC(NULL, screen_dc);

    if (tm->close_after_frame) {
        tm->close_after_frame = false;
        kh_tray_menu_close(tm);
    }
}

static float win32_step_dt(kh_tray_menu_t *tm) {
    uint64_t now = tray_now_ms();
    float dt = 1.0f / 60.0f;
    if (tm->last_tick_ms > 0 && now >= tm->last_tick_ms) {
        dt = (float)(now - tm->last_tick_ms) / 1000.0f;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.05f) dt = 0.05f;
    }
    tm->last_tick_ms = now;
    return dt;
}

static LRESULT CALLBACK win32_tray_popup_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    kh_tray_menu_t *tm = (kh_tray_menu_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!tm) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && tm->visible && !tm->closing) {
                kh_tray_menu_close(tm);
            }
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                kh_tray_menu_close(tm);
                return 0;
            }
            break;
        case WM_MOUSEMOVE: {
            float x = (float)GET_X_LPARAM(lp) / tm->scale;
            float y = (float)GET_Y_LPARAM(lp) / tm->scale;
            if (!tm->tracking_mouse) {
                TRACKMOUSEEVENT tme;
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                tme.dwHoverTime = 0;
                TrackMouseEvent(&tme);
                tm->tracking_mouse = true;
            }
            cui_input_mouse_move(tm->ui, x, y);
            win32_present_popup(tm, win32_step_dt(tm));
            return 0;
        }
        case WM_MOUSELEAVE:
            tm->tracking_mouse = false;
            cui_input_mouse_leave(tm->ui);
            win32_present_popup(tm, win32_step_dt(tm));
            return 0;
        case WM_LBUTTONDOWN: {
            float x = (float)GET_X_LPARAM(lp) / tm->scale;
            float y = (float)GET_Y_LPARAM(lp) / tm->scale;
            SetCapture(hwnd);
            cui_input_mouse_move(tm->ui, x, y);
            cui_input_mouse_button(tm->ui, CUI_MOUSE_LEFT, true);
            win32_present_popup(tm, win32_step_dt(tm));
            return 0;
        }
        case WM_LBUTTONUP: {
            float x = (float)GET_X_LPARAM(lp) / tm->scale;
            float y = (float)GET_Y_LPARAM(lp) / tm->scale;
            ReleaseCapture();
            cui_input_mouse_move(tm->ui, x, y);
            cui_input_mouse_button(tm->ui, CUI_MOUSE_LEFT, false);
            win32_present_popup(tm, win32_step_dt(tm));
            if (tm->visible && !tm->closing) win32_present_popup(tm, 0.004f);
            return 0;
        }
        case WM_TIMER:
            if (wp == 1 && tm->visible) {
                if (tm->closing || tm->anim_t < 1.0f || cui_needs_redraw(tm->ui)) {
                    win32_present_popup(tm, win32_step_dt(tm));
                }
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

#elif defined(__APPLE__)

static void mac_tray_mouse_cb(void *ctx, float x, float y, int event_kind, int button) {
    kh_tray_menu_t *tm = (kh_tray_menu_t *)ctx;
    if (!tm || !tm->ui) return;
    if (event_kind == 0) {
        cui_input_mouse_move(tm->ui, x, y);
    } else if (event_kind == 1) {
        cui_input_mouse_move(tm->ui, x, y);
        cui_input_mouse_button(tm->ui, (cui_mouse_button)button, true);
    } else if (event_kind == 2) {
        cui_input_mouse_move(tm->ui, x, y);
        cui_input_mouse_button(tm->ui, (cui_mouse_button)button, false);
    } else if (event_kind == 3) {
        cui_input_mouse_leave(tm->ui);
    } else if (event_kind == 4) {
        kh_tray_menu_close(tm);
        return;
    }
    if (render_tray_buffer(tm, CUI_SW_RGBA, 1.0f / 60.0f)) {
        kh_mac_popup_present_rgba(tm->mac_popup, tm->pixels, tm->px_w, tm->px_h);
    }
    if (tm->close_after_frame) {
        tm->close_after_frame = false;
        kh_tray_menu_close(tm);
    }
}

#endif

kh_tray_menu_t *kh_tray_menu_create(kh_app_state_t *s) {
    kh_tray_menu_t *tm;
    cui_ctx_desc cd;

    if (!s) return NULL;
    tm = (kh_tray_menu_t *)calloc(1, sizeof(*tm));
    if (!tm) return NULL;
    tm->state = s;
    tm->scale = 1.0f;

    tm->sw = cui_sw_create();
    if (!tm->sw) {
        free(tm);
        return NULL;
    }
    cui_sw_set_threads(tm->sw, 1);

    memset(&cd, 0, sizeof(cd));
    cd.renderer = cui_sw_iface(tm->sw);
    cd.theme = (s->cfg.theme_mode == 2) ? CUI_THEME_DARK : CUI_THEME_LIGHT;
    cd.accent = (cui_accent)s->cfg.accent;
    tm->ui = cui_create(&cd);
    if (!tm->ui) {
        cui_sw_destroy(tm->sw);
        free(tm);
        return NULL;
    }

#if defined(_WIN32)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = win32_tray_popup_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"KhiyarTrayPopupClass";
        RegisterClassExW(&wc);

        tm->hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, L"KhiyarTrayMenu",
            WS_POPUP | WS_CLIPSIBLINGS,
            0, 0, KH_TRAY_WIN_W, KH_TRAY_WIN_H,
            NULL, NULL, wc.hInstance, NULL);
        if (tm->hwnd) {
            SetWindowLongPtrW(tm->hwnd, GWLP_USERDATA, (LONG_PTR)tm);
        }
    }
#elif defined(__APPLE__)
    tm->mac_popup = kh_mac_popup_create(KH_TRAY_WIN_W, KH_TRAY_WIN_H, mac_tray_mouse_cb, tm);
#endif
    return tm;
}

void kh_tray_menu_destroy(kh_tray_menu_t *tm) {
    if (!tm) return;
    kh_tray_menu_close(tm);
#if defined(_WIN32)
    if (tm->hwnd) { DestroyWindow(tm->hwnd); tm->hwnd = NULL; }
    if (tm->dib) { DeleteObject(tm->dib); tm->dib = NULL; }
    if (tm->mem_dc) { DeleteDC(tm->mem_dc); tm->mem_dc = NULL; }
#elif defined(__APPLE__)
    if (tm->mac_popup) { kh_mac_popup_destroy(tm->mac_popup); tm->mac_popup = NULL; }
#endif
    if (tm->logo_tex && tm->ui) {
        cui_image_destroy(tm->ui, tm->logo_tex);
        tm->logo_tex = 0;
    }
    if (tm->ui) cui_destroy(tm->ui);
    if (tm->sw) cui_sw_destroy(tm->sw);
    free(tm->pixels);
    free(tm);
}

void kh_tray_menu_open(kh_tray_menu_t *tm, int screen_x, int screen_y) {
    if (!tm) return;
    if (tm->visible && !tm->closing) {
        kh_tray_menu_close(tm);
        return;
    }

#if defined(_WIN32)
    if (!tm->hwnd) return;
    {
        POINT pt = { screen_x, screen_y };
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi;
        typedef UINT (WINAPI *get_dpi_win_fn)(HWND);
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        get_dpi_win_fn fn_dpi = u32 ? (get_dpi_win_fn)(void *)GetProcAddress(u32, "GetDpiForWindow") : NULL;
        int dpi = fn_dpi ? (int)fn_dpi(tm->hwnd) : 0;
        int w_px, h_px, x, y, pad_x, pad_top, pad_bot;
        if (dpi <= 0) {
            HDC sdc = GetDC(NULL);
            dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
            if (sdc) ReleaseDC(NULL, sdc);
        }
        tm->scale = dpi > 0 ? ((float)dpi / 96.0f) : 1.0f;
        if (tm->scale < 1.0f) tm->scale = 1.0f;

        w_px = (int)(KH_TRAY_WIN_W * tm->scale + 0.5f);
        h_px = (int)(KH_TRAY_WIN_H * tm->scale + 0.5f);
        pad_x   = (int)(KH_TRAY_PAD_X * tm->scale + 0.5f);
        pad_top = (int)(KH_TRAY_PAD_TOP * tm->scale + 0.5f);
        pad_bot = (int)(KH_TRAY_PAD_BOTTOM * tm->scale + 0.5f);
        tm->slide_dir = 1; /* slide upward from bottom taskbar */

        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            RECT wa = mi.rcWork;
            /* Position visible card cleanly above the taskbar with an 8pt breathing gap */
            int card_gap = (int)(8.0f * tm->scale + 0.5f);
            x = screen_x - w_px / 2;
            y = wa.bottom - h_px + pad_bot - card_gap;
            if (screen_y < (wa.top + wa.bottom) / 2) {
                /* Taskbar is at the top of the screen: slide downward */
                y = wa.top - pad_top + card_gap;
                tm->slide_dir = -1;
            }
            if (x + w_px - pad_x > wa.right - card_gap) x = wa.right - card_gap - w_px + pad_x;
            if (x + pad_x < wa.left + card_gap) x = wa.left + card_gap - pad_x;
        } else {
            x = screen_x - w_px / 2;
            y = screen_y - h_px;
        }

        tm->anchor_x = x;
        tm->anchor_y = y;
        tm->visible = true;
        tm->closing = false;
        tm->close_after_frame = false;
        tm->anim_t = 0.01f;
        tm->last_tick_ms = tray_now_ms();
        /* Warm layout once before presenting frame 1 */
        render_tray_buffer(tm, CUI_SW_BGRA, 1.0f / 60.0f);
        SetWindowPos(tm->hwnd, HWND_TOPMOST, x, y, w_px, h_px, SWP_NOACTIVATE);
        win32_present_popup(tm, 0.001f);
        ShowWindow(tm->hwnd, SW_SHOW);
        SetForegroundWindow(tm->hwnd);
        SetTimer(tm->hwnd, 1, 16, NULL);
    }
#elif defined(__APPLE__)
    if (tm->mac_popup) {
        tm->scale = kh_mac_popup_scale(tm->mac_popup);
        tm->visible = true;
        tm->close_after_frame = false;
        render_tray_buffer(tm, CUI_SW_RGBA, 1.0f / 60.0f);
        if (render_tray_buffer(tm, CUI_SW_RGBA, 1.0f / 60.0f)) {
            kh_mac_popup_present_rgba(tm->mac_popup, tm->pixels, tm->px_w, tm->px_h);
        }
        kh_mac_popup_show(tm->mac_popup, screen_x, screen_y);
    }
#else
    /* Linux: toggle main window / compact tray view (works on both X11 & Wayland) */
    (void)screen_x;
    (void)screen_y;
    show_main_window_at(tm, -1);
#endif
}

void kh_tray_menu_close(kh_tray_menu_t *tm) {
    if (!tm || !tm->visible) return;
    tm->close_after_frame = false;
#if defined(_WIN32)
    if (tm->hwnd && !tm->closing) {
        tm->closing = true;
        tm->last_tick_ms = tray_now_ms();
        SetTimer(tm->hwnd, 1, 16, NULL);
        return;
    }
    tm->visible = false;
    tm->closing = false;
    if (tm->hwnd) {
        KillTimer(tm->hwnd, 1);
        ShowWindow(tm->hwnd, SW_HIDE);
    }
#elif defined(__APPLE__)
    tm->visible = false;
    if (tm->mac_popup) kh_mac_popup_hide(tm->mac_popup);
#else
    tm->visible = false;
#endif
}

bool kh_tray_menu_is_open(const kh_tray_menu_t *tm) {
    return tm && tm->visible;
}

void kh_tray_menu_tick(kh_tray_menu_t *tm) {
    if (!tm || !tm->visible) return;
#if defined(_WIN32)
    if (tm->closing || tm->anim_t < 1.0f || cui_needs_redraw(tm->ui)) {
        win32_present_popup(tm, win32_step_dt(tm));
    }
#elif defined(__APPLE__)
    if (tm->mac_popup && kh_mac_popup_is_visible(tm->mac_popup) && cui_needs_redraw(tm->ui)) {
        if (render_tray_buffer(tm, CUI_SW_RGBA, 1.0f / 60.0f)) {
            kh_mac_popup_present_rgba(tm->mac_popup, tm->pixels, tm->px_w, tm->px_h);
        }
    }
#endif
}

bool kh_tray_menu_export_png(kh_app_state_t *s, const char *png_path) {
    kh_tray_menu_t *tm;
    bool ok = false;
    int f;
    if (!s || !png_path || !png_path[0]) return false;
    tm = kh_tray_menu_create(s);
    if (!tm) return false;
    tm->scale = 2.0f;
    for (f = 0; f < 4; f++) {
        ok = render_tray_buffer(tm, CUI_SW_RGBA, 1.0f / 60.0f);
    }
    if (ok && tm->pixels) {
        /* Un-premultiply RGBA for straight-alpha PNG output */
        size_t i, n = (size_t)tm->px_w * (size_t)tm->px_h * 4u;
        for (i = 0; i < n; i += 4) {
            unsigned int a = tm->pixels[i + 3];
            if (a > 0 && a < 255) {
                unsigned int r = (tm->pixels[i + 0] * 255u + a / 2u) / a;
                unsigned int g = (tm->pixels[i + 1] * 255u + a / 2u) / a;
                unsigned int b = (tm->pixels[i + 2] * 255u + a / 2u) / a;
                tm->pixels[i + 0] = (unsigned char)(r > 255u ? 255u : r);
                tm->pixels[i + 1] = (unsigned char)(g > 255u ? 255u : g);
                tm->pixels[i + 2] = (unsigned char)(b > 255u ? 255u : b);
            }
        }
        ok = cui_write_png(png_path, tm->pixels, tm->px_w, tm->px_h, tm->px_w * 4);
    }
    kh_tray_menu_destroy(tm);
    return ok;
}

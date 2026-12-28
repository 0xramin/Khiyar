#ifndef KHIYAR_UI_TRAY_MENU_H
#define KHIYAR_UI_TRAY_MENU_H

#include "app_state.h"

typedef struct kh_tray_menu kh_tray_menu_t;

kh_tray_menu_t *kh_tray_menu_create(kh_app_state_t *s);
void kh_tray_menu_destroy(kh_tray_menu_t *tm);

/* Open the CUI-styled floating tray popover anchored near (screen_x, screen_y). */
void kh_tray_menu_open(kh_tray_menu_t *tm, int screen_x, int screen_y);
void kh_tray_menu_close(kh_tray_menu_t *tm);
bool kh_tray_menu_is_open(const kh_tray_menu_t *tm);

/* Pump popup events / render animation frames (called from UI loop). */
void kh_tray_menu_tick(kh_tray_menu_t *tm);

/* Render one crisp frame of the tray menu directly to a PNG file (for visual verification). */
bool kh_tray_menu_export_png(kh_app_state_t *s, const char *png_path);

#if defined(__APPLE__)
/* Implemented in src/platform/macos/tray_macos.m */
typedef void (*kh_mac_tray_mouse_fn)(void *ctx, float x, float y, int event_kind, int button);
void *kh_mac_popup_create(int logical_w, int logical_h, kh_mac_tray_mouse_fn cb, void *ctx);
void  kh_mac_popup_destroy(void *handle);
void  kh_mac_popup_show(void *handle, int screen_x, int screen_y);
void  kh_mac_popup_hide(void *handle);
bool  kh_mac_popup_is_visible(void *handle);
void  kh_mac_popup_present_rgba(void *handle, const void *rgba, int px_w, int px_h);
float kh_mac_popup_scale(void *handle);
#endif

#endif /* KHIYAR_UI_TRAY_MENU_H */

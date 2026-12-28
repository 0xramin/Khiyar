#ifndef KHIYAR_KEYMAP_H
#define KHIYAR_KEYMAP_H

#include "khiyar/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Map physical key + shift to US QWERTY codepoint (0 if not printable). */
uint32_t kh_keymap_to_en(kh_key_t key, bool shift);

/* Map physical key + shift to Persian codepoint for the chosen layout profile (0 if not printable). */
uint32_t kh_keymap_to_fa(kh_layout_profile_t profile, kh_key_t key, bool shift);

/* Reverse-lookup a Unicode codepoint in US QWERTY. Returns KH_KEY_NONE if not found. */
kh_key_t kh_keymap_from_en(uint32_t cp, bool *out_shift);

/* Reverse-lookup a Unicode codepoint in the specified Persian layout. Returns KH_KEY_NONE if not found. */
kh_key_t kh_keymap_from_fa(kh_layout_profile_t profile, uint32_t cp, bool *out_shift);

/* Convert a UTF-8 string typed on English layout to Persian (and vice versa). */
size_t kh_keymap_en_to_fa_str(kh_layout_profile_t profile, const char *en, char *out, size_t out_cap);
size_t kh_keymap_fa_to_en_str(kh_layout_profile_t profile, const char *fa, char *out, size_t out_cap);

/* Human-readable profile name. */
const char *kh_keymap_profile_name(kh_layout_profile_t profile, kh_ui_lang_t ui_lang);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_KEYMAP_H */

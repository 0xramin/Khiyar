#include "khiyar/keymap.h"
#include "khiyar/utf8.h"

#include <string.h>

typedef struct kh_key_pair {
    kh_key_t key;
    uint32_t en_normal;
    uint32_t en_shift;
    uint32_t fa_isiri;
    uint32_t fa_isiri_shift;
    uint32_t fa_win_legacy;
    uint32_t fa_win_legacy_shift;
    uint32_t fa_macos;
    uint32_t fa_macos_shift;
} kh_key_pair_t;

/* Complete mapping for US QWERTY <-> ISIRI 9147 / Windows Legacy / macOS Persian. */
static const kh_key_pair_t g_keymap[] = {
    /* Top letter row */
    { KH_KEY_Q, 'q', 'Q', 0x0636, 0x0652, 0x0636, 0x0652, 0x0636, 0x0652 }, /* ض */
    { KH_KEY_W, 'w', 'W', 0x0635, 0x064C, 0x0635, 0x064C, 0x0635, 0x064C }, /* ص */
    { KH_KEY_E, 'e', 'E', 0x062B, 0x064D, 0x062B, 0x064D, 0x062B, 0x064D }, /* ث */
    { KH_KEY_R, 'r', 'R', 0x0642, 0x064B, 0x0642, 0x064B, 0x0642, 0x064B }, /* ق */
    { KH_KEY_T, 't', 'T', 0x0641, 0x064F, 0x0641, 0x064F, 0x0641, 0x064F }, /* ف */
    { KH_KEY_Y, 'y', 'Y', 0x063A, 0x0650, 0x063A, 0x0650, 0x063A, 0x0650 }, /* غ */
    { KH_KEY_U, 'u', 'U', 0x0639, 0x064E, 0x0639, 0x064E, 0x0639, 0x064E }, /* ع */
    { KH_KEY_I, 'i', 'I', 0x0647, 0x0651, 0x0647, 0x0651, 0x0647, 0x0651 }, /* ه */
    { KH_KEY_O, 'o', 'O', 0x062E, ']',    0x062E, ']',    0x062E, ']'    }, /* خ */
    { KH_KEY_P, 'p', 'P', 0x062D, '[',    0x062D, '[',    0x062D, '['    }, /* ح */
    { KH_KEY_LBRACKET, '[', '{', 0x062C, '}', 0x062C, '}', 0x062C, '}'   }, /* ج */
    { KH_KEY_RBRACKET, ']', '}', 0x0686, '{', 0x0686, '{', 0x0686, '{'   }, /* چ */
    { KH_KEY_BACKSLASH, '\\', '|', 0x067E, '|', 0x067E, '|', 0x067E, '|' }, /* پ */

    /* Home row */
    { KH_KEY_A, 'a', 'A', 0x0634, 0x0624, 0x0634, 0x0624, 0x0634, 0x0624 }, /* ش */
    { KH_KEY_S, 's', 'S', 0x0633, 0x0626, 0x0633, 0x0626, 0x0633, 0x0626 }, /* س */
    { KH_KEY_D, 'd', 'D', 0x06CC, 0x064A, 0x06CC, 0x064A, 0x06CC, 0x064A }, /* ی */
    { KH_KEY_F, 'f', 'F', 0x0628, 0x0625, 0x0628, 0x0625, 0x0628, 0x0625 }, /* ب */
    { KH_KEY_G, 'g', 'G', 0x0644, 0x0623, 0x0644, 0x0623, 0x0644, 0x0623 }, /* ل */
    { KH_KEY_H, 'h', 'H', 0x0627, 0x0622, 0x0627, 0x0622, 0x0627, 0x0622 }, /* ا / آ */
    { KH_KEY_J, 'j', 'J', 0x062A, 0x0629, 0x062A, 0x0640, 0x062A, 0x0640 }, /* ت */
    { KH_KEY_K, 'k', 'K', 0x0646, 0x00AB, 0x0646, 0x00AB, 0x0646, 0x00AB }, /* ن */
    { KH_KEY_L, 'l', 'L', 0x0645, 0x00BB, 0x0645, 0x00BB, 0x0645, 0x00BB }, /* م */
    { KH_KEY_SEMICOLON, ';', ':', 0x06A9, ':', 0x06A9, ':', 0x06A9, ':'  }, /* ک */
    { KH_KEY_APOSTROPHE, '\'', '"', 0x06AF, 0x061B, 0x06AF, 0x061B, 0x06AF, 0x061B }, /* گ */

    /* Bottom row */
    { KH_KEY_Z, 'z', 'Z', 0x0638, 0x0629, 0x0638, 0x0643, 0x0638, 0x0698 }, /* ظ (macOS Shift+Z = ژ) */
    { KH_KEY_X, 'x', 'X', 0x0637, 0x064A, 0x0637, 0x0653, 0x0637, 0x0653 }, /* ط */
    { KH_KEY_C, 'c', 'C', 0x0632, 0x0698, 0x0632, 0x0698, 0x0632, 0x0698 }, /* ز / ژ */
    { KH_KEY_V, 'v', 'V', 0x0631, 0x0670, 0x0631, 0x0624, 0x0631, 0x0624 }, /* ر */
    { KH_KEY_B, 'b', 'B', 0x0630, 0x200C, 0x0630, 0x200C, 0x0630, 0x200C }, /* ذ / ZWNJ */
    { KH_KEY_N, 'n', 'N', 0x062F, 0x0623, 0x062F, 0x0622, 0x062F, 0x0622 }, /* د */
    { KH_KEY_M, 'm', 'M', 0x0626, 0x0621, 0x067E, 0x0621, 0x067E, 0x0621 }, /* ISIRI: ئ / Win+macOS: پ */
    { KH_KEY_COMMA, ',', '<', 0x0648, '>', 0x0648, '>', 0x0648, '>'      }, /* و */
    { KH_KEY_PERIOD, '.', '>', '.', '<', '.', '<', '.', '<'              },
    { KH_KEY_SLASH, '/', '?', '/', 0x061F, '/', 0x061F, '/', 0x061F      }, /* / / ؟ */

    /* Number row */
    { KH_KEY_GRAVE, '`', '~', 0x200D, 0x00F7, 0x067E, 0x00F7, 0x200C, 0x00F7 },
    { KH_KEY_1, '1', '!', 0x06F1, '!', 0x06F1, '!', 0x06F1, '!' },
    { KH_KEY_2, '2', '@', 0x06F2, 0x066C, 0x06F2, '@', 0x06F2, '@' },
    { KH_KEY_3, '3', '#', 0x06F3, 0x066B, 0x06F3, '#', 0x06F3, '#' },
    { KH_KEY_4, '4', '$', 0x06F4, 0xFDFC, 0x06F4, '$', 0x06F4, '$' },
    { KH_KEY_5, '5', '%', 0x06F5, 0x066A, 0x06F5, '%', 0x06F5, '%' },
    { KH_KEY_6, '6', '^', 0x06F6, 0x00D7, 0x06F6, '^', 0x06F6, '^' },
    { KH_KEY_7, '7', '&', 0x06F7, 0x060C, 0x06F7, '&', 0x06F7, '&' },
    { KH_KEY_8, '8', '*', 0x06F8, '*', 0x06F8, '*', 0x06F8, '*' },
    { KH_KEY_9, '9', '(', 0x06F9, ')', 0x06F9, ')', 0x06F9, ')' },
    { KH_KEY_0, '0', ')', 0x06F0, '(', 0x06F0, '(', 0x06F0, '(' },
    { KH_KEY_MINUS, '-', '_', '-', '_', '-', '_', '-', '_' },
    { KH_KEY_EQUAL, '=', '+', '=', '+', '=', '+', '=', '+' }
};

static const size_t g_keymap_count = sizeof(g_keymap) / sizeof(g_keymap[0]);

uint32_t kh_keymap_to_en(kh_key_t key, bool shift) {
    size_t i;
    for (i = 0; i < g_keymap_count; i++) {
        if (g_keymap[i].key == key) {
            return shift ? g_keymap[i].en_shift : g_keymap[i].en_normal;
        }
    }
    return 0;
}

uint32_t kh_keymap_to_fa(kh_layout_profile_t profile, kh_key_t key, bool shift) {
    size_t i;
    for (i = 0; i < g_keymap_count; i++) {
        if (g_keymap[i].key == key) {
            switch (profile) {
                case KH_LAYOUT_WIN_LEGACY:
                    return shift ? g_keymap[i].fa_win_legacy_shift : g_keymap[i].fa_win_legacy;
                case KH_LAYOUT_MACOS_FA:
                    return shift ? g_keymap[i].fa_macos_shift : g_keymap[i].fa_macos;
                case KH_LAYOUT_ISIRI_9147:
                default:
                    return shift ? g_keymap[i].fa_isiri_shift : g_keymap[i].fa_isiri;
            }
        }
    }
    return 0;
}

kh_key_t kh_keymap_from_en(uint32_t cp, bool *out_shift) {
    size_t i;
    for (i = 0; i < g_keymap_count; i++) {
        if (g_keymap[i].en_normal == cp) {
            if (out_shift) *out_shift = false;
            return g_keymap[i].key;
        }
        if (g_keymap[i].en_shift == cp) {
            if (out_shift) *out_shift = true;
            return g_keymap[i].key;
        }
    }
    return KH_KEY_NONE;
}

kh_key_t kh_keymap_from_fa(kh_layout_profile_t profile, uint32_t cp, bool *out_shift) {
    size_t i;
    /* Normalize Arabic Yeh/Kaf before reverse lookup. */
    if (cp == 0x064Au) cp = 0x06CCu;
    if (cp == 0x0643u) cp = 0x06A9u;

    for (i = 0; i < g_keymap_count; i++) {
        uint32_t n_cp, s_cp;
        switch (profile) {
            case KH_LAYOUT_WIN_LEGACY:
                n_cp = g_keymap[i].fa_win_legacy;
                s_cp = g_keymap[i].fa_win_legacy_shift;
                break;
            case KH_LAYOUT_MACOS_FA:
                n_cp = g_keymap[i].fa_macos;
                s_cp = g_keymap[i].fa_macos_shift;
                break;
            case KH_LAYOUT_ISIRI_9147:
            default:
                n_cp = g_keymap[i].fa_isiri;
                s_cp = g_keymap[i].fa_isiri_shift;
                break;
        }
        if (n_cp == cp) {
            if (out_shift) *out_shift = false;
            return g_keymap[i].key;
        }
        if (s_cp == cp) {
            if (out_shift) *out_shift = true;
            return g_keymap[i].key;
        }
    }
    return KH_KEY_NONE;
}

size_t kh_keymap_en_to_fa_str(kh_layout_profile_t profile, const char *en, char *out, size_t out_cap) {
    size_t in_len, i = 0, out_len = 0;
    if (!en || !out || out_cap == 0) return 0;
    out[0] = '\0';
    in_len = strlen(en);

    while (i < in_len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(en + i, in_len - i, &cp);
        bool shift = false;
        kh_key_t k;
        if (step == 0) break;
        i += step;

        k = kh_keymap_from_en(cp, &shift);
        if (k != KH_KEY_NONE) {
            uint32_t fa_cp = kh_keymap_to_fa(profile, k, shift);
            out_len = kh_utf8_append_cp(out, out_len, out_cap, fa_cp ? fa_cp : cp);
        } else {
            out_len = kh_utf8_append_cp(out, out_len, out_cap, cp);
        }
    }
    return out_len;
}

size_t kh_keymap_fa_to_en_str(kh_layout_profile_t profile, const char *fa, char *out, size_t out_cap) {
    size_t in_len, i = 0, out_len = 0;
    if (!fa || !out || out_cap == 0) return 0;
    out[0] = '\0';
    in_len = strlen(fa);

    while (i < in_len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(fa + i, in_len - i, &cp);
        bool shift = false;
        kh_key_t k;
        if (step == 0) break;
        i += step;

        k = kh_keymap_from_fa(profile, cp, &shift);
        if (k != KH_KEY_NONE) {
            uint32_t en_cp = kh_keymap_to_en(k, shift);
            out_len = kh_utf8_append_cp(out, out_len, out_cap, en_cp ? en_cp : cp);
        } else {
            out_len = kh_utf8_append_cp(out, out_len, out_cap, cp);
        }
    }
    return out_len;
}

const char *kh_keymap_profile_name(kh_layout_profile_t profile, kh_ui_lang_t ui_lang) {
    if (ui_lang == KH_UI_FA) {
        switch (profile) {
            case KH_LAYOUT_WIN_LEGACY: return "فارسی قدیمی ویندوز";
            case KH_LAYOUT_MACOS_FA:   return "فارسی macOS";
            case KH_LAYOUT_ISIRI_9147:
            default:                   return "فارسی استاندارد (ISIRI 9147)";
        }
    }
    switch (profile) {
        case KH_LAYOUT_WIN_LEGACY: return "Windows Legacy Persian";
        case KH_LAYOUT_MACOS_FA:   return "macOS Persian";
        case KH_LAYOUT_ISIRI_9147:
        default:                   return "Persian Standard (ISIRI 9147)";
    }
}

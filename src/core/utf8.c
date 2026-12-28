#include "khiyar/utf8.h"

#include <string.h>

size_t kh_utf8_encode(uint32_t cp, char out[4]) {
    if (cp <= 0x7Fu) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp <= 0x7FFu) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp <= 0xFFFFu) {
        if (cp >= 0xD800u && cp <= 0xDFFFu) return 0;
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    if (cp <= 0x10FFFFu) {
        out[0] = (char)(0xF0u | (cp >> 18));
        out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        return 4;
    }
    return 0;
}

size_t kh_utf8_decode(const char *s, size_t len, uint32_t *out_cp) {
    const unsigned char *p = (const unsigned char *)s;
    if (!s || len == 0) {
        if (out_cp) *out_cp = 0;
        return 0;
    }
    if (p[0] < 0x80u) {
        if (out_cp) *out_cp = p[0];
        return 1;
    }
    if ((p[0] & 0xE0u) == 0xC0u && len >= 2 && (p[1] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(p[0] & 0x1Fu) << 6) | (uint32_t)(p[1] & 0x3Fu);
        if (out_cp) *out_cp = cp;
        return 2;
    }
    if ((p[0] & 0xF0u) == 0xE0u && len >= 3 &&
        (p[1] & 0xC0u) == 0x80u && (p[2] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(p[0] & 0x0Fu) << 12) |
                      ((uint32_t)(p[1] & 0x3Fu) << 6) |
                      (uint32_t)(p[2] & 0x3Fu);
        if (out_cp) *out_cp = cp;
        return 3;
    }
    if ((p[0] & 0xF8u) == 0xF0u && len >= 4 &&
        (p[1] & 0xC0u) == 0x80u && (p[2] & 0xC0u) == 0x80u && (p[3] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(p[0] & 0x07u) << 18) |
                      ((uint32_t)(p[1] & 0x3Fu) << 12) |
                      ((uint32_t)(p[2] & 0x3Fu) << 6) |
                      (uint32_t)(p[3] & 0x3Fu);
        if (out_cp) *out_cp = cp;
        return 4;
    }
    if (out_cp) *out_cp = 0xFFFDu;
    return 1;
}

size_t kh_utf8_char_count(const char *s) {
    size_t count = 0;
    size_t len;
    size_t i = 0;
    if (!s) return 0;
    len = strlen(s);
    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(s + i, len - i, &cp);
        if (step == 0) break;
        i += step;
        count++;
    }
    return count;
}

size_t kh_utf8_append_cp(char *buf, size_t len, size_t cap, uint32_t cp) {
    char tmp[4];
    size_t n = kh_utf8_encode(cp, tmp);
    if (!buf || cap == 0 || n == 0) return len;
    if (len + n >= cap) return len;
    memcpy(buf + len, tmp, n);
    len += n;
    buf[len] = '\0';
    return len;
}

bool kh_is_persian_letter(uint32_t cp) {
    if (cp >= 0x0621u && cp <= 0x064Au) return true; /* Arabic/Persian base letters */
    if (cp == 0x067Eu || cp == 0x0686u || cp == 0x0698u ||
        cp == 0x06A9u || cp == 0x06AFu || cp == 0x06CCu ||
        cp == 0x06C0u || cp == 0x0671u) return true;
    return false;
}

bool kh_is_persian_digit(uint32_t cp) {
    return (cp >= 0x06F0u && cp <= 0x06F9u) || (cp >= 0x0660u && cp <= 0x0669u);
}

bool kh_is_latin_letter(uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

bool kh_is_ascii_digit(uint32_t cp) {
    return (cp >= '0' && cp <= '9');
}

bool kh_is_arabic_diacritic(uint32_t cp) {
    return (cp >= 0x064Bu && cp <= 0x065Fu) || cp == 0x0670u || cp == 0x0640u;
}

size_t kh_normalize_persian(const char *in, char *out, size_t out_cap, bool strip_diacritics) {
    size_t in_len;
    size_t i = 0;
    size_t out_len = 0;
    if (!in || !out || out_cap == 0) return 0;
    out[0] = '\0';
    in_len = strlen(in);

    while (i < in_len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(in + i, in_len - i, &cp);
        if (step == 0) break;
        i += step;

        if (strip_diacritics && kh_is_arabic_diacritic(cp)) {
            continue;
        }
        switch (cp) {
            case 0x064Au: /* Arabic Yeh -> Persian Yeh */
            case 0x0649u: /* Alef Maksura -> Persian Yeh */
            case 0x06D2u:
                cp = 0x06CCu;
                break;
            case 0x0643u: /* Arabic Kaf -> Persian Kaf */
                cp = 0x06A9u;
                break;
            case 0x0629u: /* Teh Marbuta -> Heh */
                cp = 0x0647u;
                break;
            case 0x06C0u: /* Heh with Yeh above -> Heh + ZWNJ + Yeh? Keep Heh for lookup */
                cp = 0x0647u;
                break;
            case 0x0623u: /* Alef with Hamza above -> Alef */
            case 0x0625u: /* Alef with Hamza below -> Alef */
            case 0x0671u:
                cp = 0x0627u;
                break;
            case 0x0624u: /* Waw with Hamza -> Waw */
                cp = 0x0648u;
                break;
            default:
                break;
        }
        out_len = kh_utf8_append_cp(out, out_len, out_cap, cp);
    }
    return out_len;
}

size_t kh_ascii_tolower(const char *in, char *out, size_t out_cap) {
    size_t i = 0;
    if (!in || !out || out_cap == 0) return 0;
    while (in[i] != '\0' && i + 1 < out_cap) {
        unsigned char c = (unsigned char)in[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        out[i] = (char)c;
        i++;
    }
    out[i] = '\0';
    return i;
}

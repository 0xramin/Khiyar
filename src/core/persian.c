#include "khiyar/persian.h"
#include "khiyar/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t append_str_safe(char *dst, size_t pos, size_t cap, const char *src) {
    size_t slen, avail;
    if (!dst || cap == 0 || !src) return pos;
    if (pos >= cap - 1) {
        dst[cap - 1] = '\0';
        return cap - 1;
    }
    slen = strlen(src);
    avail = (cap - 1) - pos;
    if (slen > avail) slen = avail;
    memcpy(dst + pos, src, slen);
    pos += slen;
    dst[pos] = '\0';
    return pos;
}

static bool is_right_only_letter(uint32_t cp) {
    switch (cp) {
        case 0x0622u: /* آ */
        case 0x0623u: /* أ */
        case 0x0625u: /* إ */
        case 0x0627u: /* ا */
        case 0x062Fu: /* د */
        case 0x0630u: /* ذ */
        case 0x0631u: /* ر */
        case 0x0632u: /* ز */
        case 0x0698u: /* ژ */
        case 0x0648u: /* و */
        case 0x0624u: /* ؤ */
            return true;
        default:
            return false;
    }
}

static bool has_persian_letters(const char *s) {
    size_t len = strlen(s);
    size_t i = 0;
    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(s + i, len - i, &cp);
        if (step == 0) break;
        i += step;
        if (kh_is_persian_letter(cp)) return true;
    }
    return false;
}

bool kh_persian_ends_with_connector(const char *word) {
    size_t len;
    size_t i = 0;
    uint32_t last_cp = 0;
    if (!word || word[0] == '\0') return false;
    len = strlen(word);
    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(word + i, len - i, &cp);
        if (step == 0) break;
        i += step;
        if (kh_is_persian_letter(cp)) last_cp = cp;
    }
    if (last_cp == 0) return false;
    return !is_right_only_letter(last_cp);
}

static bool is_zwnj_prefix(const char *norm_prev) {
    return strcmp(norm_prev, "می") == 0 || strcmp(norm_prev, "نمی") == 0;
}

static bool is_zwnj_suffix(const char *norm_curr) {
    static const char *const k_suffixes[] = {
        "ها", "های", "هایی", "هایم", "هایت", "هایش", "هایمان", "هایتان", "هایشان",
        "تر", "تری", "ترین",
        "ام", "ای", "ایم", "اید", "اند"
    };
    size_t i;
    for (i = 0; i < sizeof(k_suffixes) / sizeof(k_suffixes[0]); i++) {
        if (strcmp(norm_curr, k_suffixes[i]) == 0) return true;
    }
    return false;
}

bool kh_persian_try_join_zwnj(const char *prev_word, const char *curr_word, char *out, size_t out_cap) {
    char p_norm[128];
    char c_norm[128];
    if (!prev_word || !curr_word || !out || out_cap == 0) return false;
    if (prev_word[0] == '\0' || curr_word[0] == '\0') return false;
    if (!has_persian_letters(prev_word) || !has_persian_letters(curr_word)) return false;

    kh_normalize_persian(prev_word, p_norm, sizeof(p_norm), false);
    kh_normalize_persian(curr_word, c_norm, sizeof(c_norm), false);

    if (is_zwnj_prefix(p_norm) && kh_utf8_char_count(c_norm) >= 2) {
        int n = snprintf(out, out_cap, "%s\xE2\x80\x8C%s", prev_word, curr_word);
        return (n > 0 && (size_t)n < out_cap);
    }

    if (is_zwnj_suffix(c_norm) && kh_utf8_char_count(p_norm) >= 2 &&
        strcmp(p_norm, "که") != 0 && strcmp(p_norm, "به") != 0 &&
        strcmp(p_norm, "از") != 0 && strcmp(p_norm, "در") != 0 &&
        strcmp(p_norm, "با") != 0 && strcmp(p_norm, "تا") != 0 &&
        strcmp(p_norm, "یا") != 0 && strcmp(p_norm, "را") != 0 &&
        strcmp(p_norm, "هم") != 0 && strcmp(p_norm, "نه") != 0 &&
        strcmp(p_norm, "می") != 0 && strcmp(p_norm, "نمی") != 0) {
        int n = snprintf(out, out_cap, "%s\xE2\x80\x8C%s", prev_word, curr_word);
        return (n > 0 && (size_t)n < out_cap);
    }

    return false;
}

size_t kh_persian_convert_digits(const char *in, char *out, size_t out_cap, bool to_persian) {
    size_t len, i = 0, out_len = 0;
    if (!in || !out || out_cap == 0) return 0;
    out[0] = '\0';
    len = strlen(in);

    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(in + i, len - i, &cp);
        if (step == 0) break;
        i += step;

        if (to_persian) {
            if (cp >= '0' && cp <= '9') {
                cp = 0x06F0u + (cp - '0');
            } else if (cp >= 0x0660u && cp <= 0x0669u) {
                cp = 0x06F0u + (cp - 0x0660u);
            }
        } else {
            if (cp >= 0x06F0u && cp <= 0x06F9u) {
                cp = '0' + (cp - 0x06F0u);
            } else if (cp >= 0x0660u && cp <= 0x0669u) {
                cp = '0' + (cp - 0x0660u);
            }
        }
        out_len = kh_utf8_append_cp(out, out_len, out_cap, cp);
    }
    return out_len;
}

bool kh_persian_is_currency_word(const char *word) {
    static const char *const k_units[] = {
        "تومان", "تومن", "ریال", "هزار", "میلیون", "میلیارد",
        "دلار", "یورو", "پوند", "درهم", "لیر", "تتـر", "تتر"
    };
    char norm[128];
    size_t i;
    if (!word || word[0] == '\0') return false;
    kh_normalize_persian(word, norm, sizeof(norm), true);
    for (i = 0; i < sizeof(k_units) / sizeof(k_units[0]); i++) {
        if (strcmp(norm, k_units[i]) == 0) return true;
    }
    return false;
}

bool kh_persian_format_amount(const char *token, char *out, size_t out_cap,
                              bool persian_digits, bool force_short) {
    char ascii[64];
    char int_part[48];
    char frac_part[24];
    size_t alen, i, int_len = 0, frac_len = 0;
    bool seen_dot = false;
    size_t out_len = 0;

    if (!token || !out || out_cap == 0) return false;
    kh_persian_convert_digits(token, ascii, sizeof(ascii), false);
    alen = strlen(ascii);
    if (alen == 0 || alen >= sizeof(int_part)) return false;

    for (i = 0; i < alen; i++) {
        char c = ascii[i];
        if (c >= '0' && c <= '9') {
            if (!seen_dot) {
                if (int_len + 1 >= sizeof(int_part)) return false;
                int_part[int_len++] = c;
            } else {
                if (frac_len + 1 >= sizeof(frac_part)) return false;
                frac_part[frac_len++] = c;
            }
        } else if (c == '.' && !seen_dot && int_len > 0) {
            seen_dot = true;
        } else {
            return false; /* Contains non-numeric characters (e.g. date, code). */
        }
    }
    int_part[int_len] = '\0';
    frac_part[frac_len] = '\0';

    /* Never format leading-zero numbers (phone numbers like 0912..., postal codes)
     * or 16+ digit bank card numbers. */
    if (int_len > 1 && int_part[0] == '0') return false;
    if (int_len >= 16) return false;

    /* Skip short numbers (<4 digits), 4-digit years unless currency-forced,
     * and 10-digit national IDs / mobiles without leading zero unless currency-forced. */
    if (int_len < 4) return false;
    if (!force_short && int_len == 10) return false;
    if (int_len == 4 && !force_short) {
        int val = atoi(int_part);
        if ((val >= 1300 && val <= 1500) || (val >= 1900 && val <= 2100)) {
            return false;
        }
        return false; /* Without currency context, only auto-group >= 5 digits (10,000+). */
    }

    out[0] = '\0';
    for (i = 0; i < int_len; i++) {
        size_t rem = int_len - i;
        uint32_t d = persian_digits ? (0x06F0u + (uint32_t)(int_part[i] - '0'))
                                    : (uint32_t)(unsigned char)int_part[i];
        if (i > 0 && (rem % 3 == 0)) {
            out_len = kh_utf8_append_cp(out, out_len, out_cap, persian_digits ? 0x066Cu : ',');
        }
        out_len = kh_utf8_append_cp(out, out_len, out_cap, d);
    }
    if (seen_dot && frac_len > 0) {
        out_len = kh_utf8_append_cp(out, out_len, out_cap, persian_digits ? 0x066Bu : '.');
        for (i = 0; i < frac_len; i++) {
            uint32_t d = persian_digits ? (0x06F0u + (uint32_t)(frac_part[i] - '0'))
                                        : (uint32_t)(unsigned char)frac_part[i];
            out_len = kh_utf8_append_cp(out, out_len, out_cap, d);
        }
    }
    return out_len > 0;
}

size_t kh_persian_format_sentence_ex(const char *in, char *out, size_t out_cap,
                                     bool apply_zwnj, bool normalize_arabic, bool convert_punct,
                                     bool convert_digits, bool format_amounts) {
    char tmp[2048];
    char tokens[128][128];
    int tok_count = 0;
    size_t i = 0, len;
    size_t out_len = 0;

    if (!in || !out || out_cap == 0) return 0;
    out[0] = '\0';

    if (normalize_arabic) {
        kh_normalize_persian(in, tmp, sizeof(tmp), false);
    } else {
        snprintf(tmp, sizeof(tmp), "%s", in);
    }

    if (convert_punct) {
        char pbuf[2048];
        size_t plen = 0;
        size_t tlen = strlen(tmp);
        size_t j = 0;
        pbuf[0] = '\0';
        while (j < tlen) {
            uint32_t cp = 0;
            size_t step = kh_utf8_decode(tmp + j, tlen - j, &cp);
            if (step == 0) break;
            j += step;
            if (cp == '?') cp = 0x061Fu;
            else if (cp == ',') cp = 0x060Cu;
            else if (cp == ';') cp = 0x061Bu;
            plen = kh_utf8_append_cp(pbuf, plen, sizeof(pbuf), cp);
        }
        snprintf(tmp, sizeof(tmp), "%s", pbuf);
    }

    if (!apply_zwnj && !convert_digits && !format_amounts) {
        snprintf(out, out_cap, "%s", tmp);
        return strlen(out);
    }

    /* Split on ASCII spaces and apply ZWNJ + digit/amount rules. */
    len = strlen(tmp);
    while (i < len && tok_count < 128) {
        size_t start;
        while (i < len && tmp[i] == ' ') i++;
        if (i >= len) break;
        start = i;
        while (i < len && tmp[i] != ' ') i++;
        {
            size_t tlen = i - start;
            if (tlen >= sizeof(tokens[0])) tlen = sizeof(tokens[0]) - 1;
            memcpy(tokens[tok_count], tmp + start, tlen);
            tokens[tok_count][tlen] = '\0';
            tok_count++;
        }
    }

    for (i = 0; (int)i < tok_count; i++) {
        char joined[256];
        char formatted[256];
        bool next_is_currency = ((int)i + 1 < tok_count) && kh_persian_is_currency_word(tokens[i + 1]);

        if (format_amounts && next_is_currency &&
            kh_persian_format_amount(tokens[i], formatted, sizeof(formatted),
                                     convert_digits, true)) {
            if (out_len > 0 && out_len + 1 < out_cap) out[out_len++] = ' ';
            out_len = append_str_safe(out, out_len, out_cap, formatted);
        } else if (apply_zwnj && (int)i + 1 < tok_count &&
                   kh_persian_try_join_zwnj(tokens[i], tokens[i + 1], joined, sizeof(joined))) {
            if (out_len > 0 && out_len + 1 < out_cap) out[out_len++] = ' ';
            out_len = append_str_safe(out, out_len, out_cap, joined);
            i++;
        } else {
            const char *tok_out = tokens[i];
            if (convert_digits) {
                kh_persian_convert_digits(tokens[i], formatted, sizeof(formatted), true);
                tok_out = formatted;
            }
            if (out_len > 0 && out_len + 1 < out_cap) out[out_len++] = ' ';
            out_len = append_str_safe(out, out_len, out_cap, tok_out);
        }
        if (out_len >= out_cap - 1) break;
    }
    out[out_len < out_cap ? out_len : out_cap - 1] = '\0';
    return strlen(out);
}

size_t kh_persian_stabilize_bidi(const char *in, char *out, size_t out_cap) {
    size_t len, i = 0, out_len = 0;
    bool has_fa = false, has_lat = false;
    if (!in || !out || out_cap == 0) return 0;
    out[0] = '\0';
    len = strlen(in);

    /* Quick scan: only wrap if text is truly mixed Persian + Latin and not already isolated. */
    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(in + i, len - i, &cp);
        if (step == 0) break;
        i += step;
        if (cp == 0x2066u || cp == 0x2067u) {
            snprintf(out, out_cap, "%s", in);
            return strlen(out);
        }
        if (kh_is_persian_letter(cp)) has_fa = true;
        else if (kh_is_latin_letter(cp)) has_lat = true;
    }
    if (!has_fa || !has_lat) {
        snprintf(out, out_cap, "%s", in);
        return strlen(out);
    }

    /* Isolate contiguous Latin/technical runs with LRI (U+2066) ... PDI (U+2069). */
    i = 0;
    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(in + i, len - i, &cp);
        if (step == 0) break;

        if (kh_is_latin_letter(cp)) {
            size_t run_start = i;
            size_t run_end = i + step;
            size_t scan = run_end;
            /* Extend run through Latin letters, digits, dots, dashes, slashes, plus, underscore, and internal spaces between Latin tokens. */
            while (scan < len) {
                uint32_t ncp = 0;
                size_t nstep = kh_utf8_decode(in + scan, len - scan, &ncp);
                if (nstep == 0) break;
                if (kh_is_latin_letter(ncp) || kh_is_ascii_digit(ncp) ||
                    ncp == '.' || ncp == '-' || ncp == '_' || ncp == '/' || ncp == '+' || ncp == ':') {
                    scan += nstep;
                    run_end = scan;
                } else if (ncp == ' ') {
                    /* Look ahead: include space only if followed by another Latin letter. */
                    uint32_t after = 0;
                    if (scan + nstep < len && kh_utf8_decode(in + scan + nstep, len - (scan + nstep), &after) > 0 &&
                        kh_is_latin_letter(after)) {
                        scan += nstep;
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }
            /* Trim trailing punctuation like '.' at end of sentence from the isolated run. */
            while (run_end > run_start && (in[run_end - 1] == '.' || in[run_end - 1] == ':' || in[run_end - 1] == '-')) {
                run_end--;
            }
            out_len = kh_utf8_append_cp(out, out_len, out_cap, 0x2066u); /* LRI */
            while (run_start < run_end && out_len + 1 < out_cap) {
                out[out_len++] = in[run_start++];
            }
            out[out_len < out_cap ? out_len : out_cap - 1] = '\0';
            out_len = kh_utf8_append_cp(out, out_len, out_cap, 0x2069u); /* PDI */
            i = run_end;
        } else {
            out_len = kh_utf8_append_cp(out, out_len, out_cap, cp);
            i += step;
        }
    }
    return out_len;
}

size_t kh_persian_format_sentence(const char *in, char *out, size_t out_cap,
                                  bool apply_zwnj, bool normalize_arabic, bool convert_punct) {
    return kh_persian_format_sentence_ex(in, out, out_cap, apply_zwnj, normalize_arabic,
                                         convert_punct, false, false);
}

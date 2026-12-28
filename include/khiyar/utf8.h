#ifndef KHIYAR_UTF8_H
#define KHIYAR_UTF8_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KH_CP_ZWNJ 0x200Cu

/* Encode a single Unicode codepoint to UTF-8. Returns bytes written (1..4), or 0 on error. */
size_t kh_utf8_encode(uint32_t cp, char out[4]);

/* Decode a single UTF-8 codepoint from s[0..len). Returns bytes consumed (1..4), or 0 on empty. */
size_t kh_utf8_decode(const char *s, size_t len, uint32_t *out_cp);

/* Count Unicode codepoints in a NUL-terminated UTF-8 string. */
size_t kh_utf8_char_count(const char *s);

/* Append a codepoint to a NUL-terminated buffer with capacity cap. Returns new byte length. */
size_t kh_utf8_append_cp(char *buf, size_t len, size_t cap, uint32_t cp);

/* Character classification helpers. */
bool kh_is_persian_letter(uint32_t cp);
bool kh_is_persian_digit(uint32_t cp);
bool kh_is_latin_letter(uint32_t cp);
bool kh_is_ascii_digit(uint32_t cp);
bool kh_is_arabic_diacritic(uint32_t cp);

/* Normalize Arabic/Persian variants (ي->ی, ك->ک, ة->ه, etc.) and optionally strip diacritics. */
size_t kh_normalize_persian(const char *in, char *out, size_t out_cap, bool strip_diacritics);

/* Lowercase ASCII letters in a UTF-8 string. */
size_t kh_ascii_tolower(const char *in, char *out, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_UTF8_H */

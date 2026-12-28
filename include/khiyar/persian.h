#ifndef KHIYAR_PERSIAN_H
#define KHIYAR_PERSIAN_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Check whether two adjacent Persian words (separated by a space) should be joined with ZWNJ. */
bool kh_persian_try_join_zwnj(const char *prev_word, const char *curr_word, char *out, size_t out_cap);

/* Convert ASCII digits ('0'..'9') <-> Persian digits (U+06F0..U+06F9). */
size_t kh_persian_convert_digits(const char *in, char *out, size_t out_cap, bool to_persian);

/* Return true if word is a Persian currency/magnitude unit (تومان، ریال، میلیون، هزار، دلار...). */
bool kh_persian_is_currency_word(const char *word);

/* Format a numeric token with thousands separators (٬ U+066C in Persian, ',' in ASCII).
 * Skips leading-zero phone/ID numbers (e.g. "09123456789") and 4-digit years unless force_short.
 * Returns true if formatted and written to out. */
bool kh_persian_format_amount(const char *token, char *out, size_t out_cap,
                              bool persian_digits, bool force_short);

/* Stabilize mixed Persian + Latin text by isolating embedded Latin runs with Unicode LRI..PDI. */
size_t kh_persian_stabilize_bidi(const char *in, char *out, size_t out_cap);

/* Apply Persian text rules across a UTF-8 sentence. */
size_t kh_persian_format_sentence(const char *in, char *out, size_t out_cap,
                                  bool apply_zwnj, bool normalize_arabic, bool convert_punct);

size_t kh_persian_format_sentence_ex(const char *in, char *out, size_t out_cap,
                                     bool apply_zwnj, bool normalize_arabic, bool convert_punct,
                                     bool convert_digits, bool format_amounts);

/* Return true if the last Persian letter of word connects to a following letter. */
bool kh_persian_ends_with_connector(const char *word);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_PERSIAN_H */

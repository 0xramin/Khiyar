#ifndef KHIYAR_DICT_H
#define KHIYAR_DICT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    KH_WORD_NONE    = 0u,
    KH_WORD_FA      = 1u << 0,
    KH_WORD_EN      = 1u << 1,
    KH_WORD_TECH    = 1u << 2,
    KH_WORD_IGNORE  = 1u << 3,
    KH_WORD_USER_FA = 1u << 4,
    KH_WORD_USER_EN = 1u << 5
};

typedef struct kh_dict_entry {
    char *key;
    uint32_t hash;
    uint32_t flags;
    uint32_t fa_rank; /* Lower = more frequent (1 = most common, 0 = unranked). */
    uint32_t en_rank;
} kh_dict_entry_t;

typedef struct kh_dict {
    kh_dict_entry_t *slots;
    size_t capacity;
    size_t count;
    size_t fa_count;
    size_t en_count;
} kh_dict_t;

typedef struct kh_dict_info {
    uint32_t flags;
    uint32_t fa_rank;
    uint32_t en_rank;
} kh_dict_info_t;

bool kh_dict_init(kh_dict_t *dict, size_t initial_capacity);
void kh_dict_free(kh_dict_t *dict);

/* Insert or update flags/rank for a word (normalized automatically based on flags). */
bool kh_dict_add(kh_dict_t *dict, const char *word, uint32_t flags, uint32_t rank);

/* Clear a flag bit from an existing word (e.g. removing a user exception). */
void kh_dict_clear_flag(kh_dict_t *dict, const char *word, uint32_t flag);

/* Clear a flag bit from every entry in the dictionary. */
void kh_dict_clear_all_flag(kh_dict_t *dict, uint32_t flag);

/* Lookup exact (normalized) word. Returns true if found. */
bool kh_dict_lookup(const kh_dict_t *dict, const char *word, kh_dict_info_t *out_info);

/* Morphological Persian lookup: recognizes inflected stems + Persian prefixes/suffixes
 * (e.g. کتابم، کتابش، می‌خواندم، زیباترین) when the base stem exists in the Persian dictionary. */
bool kh_dict_lookup_fa_morph(const kh_dict_t *dict, const char *fa_word, kh_dict_info_t *out_info);

/* Load words from a UTF-8 file (one word per line; optional tab/space frequency rank).
 * Returns number of words loaded, or 0 if file could not be opened. */
size_t kh_dict_load_file(kh_dict_t *dict, const char *path, uint32_t flags, bool line_order_is_rank);

/* Populate built-in seed vocabulary (common Persian, English, and technical terms). */
void kh_dict_load_builtin_seed(kh_dict_t *dict);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_DICT_H */

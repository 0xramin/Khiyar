#ifndef KHIYAR_ENGINE_H
#define KHIYAR_ENGINE_H

#include "khiyar/dict.h"
#include "khiyar/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kh_action_kind {
    KH_ACTION_NONE        = 0,
    KH_ACTION_REPLACE     = 1,
    KH_ACTION_SWITCH_LANG = 2, /* Toggle layout (e.g. CapsLock switch mode) */
    KH_ACTION_INSERT_CHAR = 3  /* Emit temporary character (e.g. English Hold-Key) */
} kh_action_kind_t;

typedef struct kh_action {
    kh_action_kind_t kind;
    int backspace_count;               /* Exact codepoints ALREADY in editor to erase before inserting replacement. */
    char original[128];
    char replacement[KH_MAX_WORD_BYTES];
    kh_lang_t from_lang;
    kh_lang_t to_lang;
    bool switch_layout;
    bool swallow_trigger;              /* If true, OS hook should block the triggering key. */
    kh_key_t trailing_key;             /* Optional Enter/Tab key to re-emit after replacement is inserted. */
    kh_para_dir_t paragraph_dir;       /* Optional RTL/LTR paragraph direction hint. */
    bool manual;
    char learned_exception[KH_MAX_ITEM_LEN]; /* Non-empty when Undo/Ctrl+Z learned an exception to persist. */
} kh_action_t;

typedef struct kh_engine {
    kh_dict_t *dict;
    kh_config_t config;
    kh_lang_t active_lang;

    /* Current word physical key buffer. */
    kh_key_event_t keys[KH_MAX_WORD_KEYS];
    int key_count;
    bool dirty;

    /* Current numeric token buffer (for live digit conversion & amount formatting). */
    char num_buf[64];
    int num_len;
    char prev_num[64];
    bool prev_was_num_space;

    /* Rolling bilingual sentence context (last KH_CONTEXT_WINDOW committed word languages). */
    kh_lang_t recent_langs[KH_CONTEXT_WINDOW];
    int recent_lang_count;
    bool at_paragraph_start;

    /* Previous committed Persian word (for ZWNJ prefix/suffix joining across Space). */
    char prev_fa_word[128];
    bool prev_was_space;

    /* Last committed word (for manual convert hotkey right after Space or mid-word). */
    kh_key_event_t last_keys[KH_MAX_WORD_KEYS];
    int last_key_count;
    bool last_had_trailing_space;
    uint32_t last_trailing_cp;

    /* Last automatic conversion (for Undo + learning + Backspace undo window). */
    bool has_last_auto;
    char last_auto_original[128];
    char last_auto_replaced[KH_MAX_WORD_BYTES];
    kh_lang_t last_auto_from_lang;
    int last_auto_trailing_chars;
    uint32_t last_auto_trailing_cp;
    kh_key_t last_auto_trailing_key;
    uint64_t last_auto_time_ms;
} kh_engine_t;

void kh_engine_init(kh_engine_t *eng, kh_dict_t *dict, const kh_config_t *cfg);
void kh_engine_update_config(kh_engine_t *eng, const kh_config_t *cfg);
void kh_engine_reset(kh_engine_t *eng);
void kh_engine_set_active_lang(kh_engine_t *eng, kh_lang_t lang);

/* Push a committed word language into the contextual bilingual history window. */
void kh_engine_push_context_lang(kh_engine_t *eng, kh_lang_t lang);

/* Feed a single physical key press (with optional millisecond timestamp for Backspace undo window). */
kh_action_t kh_engine_on_key(kh_engine_t *eng, kh_key_event_t ev);
kh_action_t kh_engine_on_key_at(kh_engine_t *eng, kh_key_event_t ev, uint64_t now_ms);

/* Handle standalone Left/Right Shift tap when shift_lang_switch is enabled. */
kh_action_t kh_engine_on_shift_tap(kh_engine_t *eng, bool is_right_shift);

/* Hotkey matching & human-readable formatting helpers. */
bool kh_hotkey_matches(kh_hotkey_t hk, kh_key_t key, uint32_t mods);
size_t kh_hotkey_format(kh_hotkey_t hk, char *out, size_t out_cap);

/* Trigger manual conversion of the current or immediately preceding word. */
kh_action_t kh_engine_manual_convert(kh_engine_t *eng);

/* Undo the last automatic conversion and optionally learn the original word as an exception. */
kh_action_t kh_engine_undo_last(kh_engine_t *eng, bool learn_exception);

/* Evaluate a single token directly (uses dictionary, morphology, ranks, and sentence context). */
bool kh_engine_decide_word(const kh_engine_t *eng, const char *en_word, const char *fa_word,
                           kh_lang_t assumed_lang, kh_lang_t *out_target);

/* Convert a full UTF-8 sentence (for CLI and Live Sandbox testing). */
int kh_engine_process_text(const kh_engine_t *eng, const char *input, kh_lang_t assumed_lang,
                           char *out, size_t out_cap);

/* Convert an entire selected text block (multi-line supported).
 * If smart_non_dict_only is true, keeps valid dictionary English/Persian words intact and converts only mistyped ones. */
bool kh_engine_convert_selection(const kh_engine_t *eng, const char *selection,
                                 char *out, size_t out_cap, kh_lang_t *out_target_lang);
bool kh_engine_convert_selection_smart(const kh_engine_t *eng, const char *selection,
                                       bool smart_non_dict_only,
                                       char *out, size_t out_cap, kh_lang_t *out_target_lang);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_ENGINE_H */

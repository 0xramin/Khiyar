#include "khiyar/engine.h"
#include "khiyar/keymap.h"
#include "khiyar/persian.h"
#include "khiyar/utf8.h"

#include <stdio.h>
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

static bool is_word_key(kh_key_t k) {
    if (k >= KH_KEY_A && k <= KH_KEY_Z) return true;
    switch (k) {
        case KH_KEY_LBRACKET:
        case KH_KEY_RBRACKET:
        case KH_KEY_BACKSLASH:
        case KH_KEY_SEMICOLON:
        case KH_KEY_APOSTROPHE:
        case KH_KEY_COMMA:
            return true;
        default:
            return false;
    }
}

static bool is_digit_key(kh_key_t k, char *out_ch) {
    if (k >= KH_KEY_0 && k <= KH_KEY_9) {
        if (out_ch) *out_ch = (char)('0' + (k - KH_KEY_0));
        return true;
    }
    return false;
}

static bool is_boundary_key(const kh_engine_t *eng, kh_key_t k, bool shift, uint32_t *out_cp) {
    if (k == KH_KEY_SPACE)  { if (out_cp) *out_cp = ' ';  return true; }
    if (k == KH_KEY_ENTER)  { if (out_cp) *out_cp = '\n'; return true; }
    if (k == KH_KEY_TAB && eng && eng->config.correct_on_tab) { if (out_cp) *out_cp = '\t'; return true; }
    if (k == KH_KEY_PERIOD) { if (out_cp) *out_cp = shift ? '>' : '.'; return true; }
    if (k == KH_KEY_SLASH)  { if (out_cp) *out_cp = shift ? '?' : '/'; return true; }
    if (k == KH_KEY_1 && shift) { if (out_cp) *out_cp = '!'; return true; }
    return false;
}

static bool is_reset_key(const kh_engine_t *eng, kh_key_t k) {
    if (k == KH_KEY_TAB) return !(eng && eng->config.correct_on_tab);
    switch (k) {
        case KH_KEY_ESCAPE:
        case KH_KEY_LEFT:
        case KH_KEY_RIGHT:
        case KH_KEY_UP:
        case KH_KEY_DOWN:
        case KH_KEY_HOME:
        case KH_KEY_END:
        case KH_KEY_DELETE:
            return true;
        default:
            return false;
    }
}

static bool is_all_caps_latin(const char *s) {
    size_t i;
    size_t letters = 0;
    if (!s) return false;
    for (i = 0; s[i] != '\0'; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') {
            letters++;
        } else {
            return false;
        }
    }
    return letters >= 2;
}

static bool has_code_or_url_shape(const char *s) {
    size_t i;
    bool has_digit = false;
    bool has_letter = false;
    if (!s) return false;
    if (strstr(s, "http") == s || strstr(s, "www.") == s) return true;
    for (i = 0; s[i] != '\0'; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= '0' && c <= '9') has_digit = true;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) has_letter = true;
        if (c == '@' || c == '_' || c == '/' || c == ':' || c == '=' || c == '#') return true;
    }
    return has_digit && has_letter;
}

static void build_candidates_from_keys(const kh_engine_t *eng,
                                       const kh_key_event_t *keys, int count,
                                       char *en_out, size_t en_cap,
                                       char *fa_out, size_t fa_cap) {
    size_t en_len = 0, fa_len = 0;
    int i;
    en_out[0] = '\0';
    fa_out[0] = '\0';
    for (i = 0; i < count; i++) {
        bool shift = (keys[i].mods & KH_MOD_SHIFT) != 0;
        bool caps = (keys[i].mods & KH_MOD_CAPS) != 0;
        bool en_upper = (keys[i].key >= KH_KEY_A && keys[i].key <= KH_KEY_Z) ? (shift ^ caps) : shift;
        uint32_t en_cp = kh_keymap_to_en(keys[i].key, en_upper);
        uint32_t fa_cp = kh_keymap_to_fa(eng->config.layout_profile, keys[i].key, shift);
        if (en_cp) en_len = kh_utf8_append_cp(en_out, en_len, en_cap, en_cp);
        if (fa_cp) fa_len = kh_utf8_append_cp(fa_out, fa_len, fa_cap, fa_cp);
    }
}

static int score_word(const kh_dict_info_t *info, bool found, bool is_fa) {
    uint32_t rank;
    if (!found || !info) return 0;
    if (is_fa) {
        if (!(info->flags & (KH_WORD_FA | KH_WORD_USER_FA))) return 0;
        rank = info->fa_rank;
    } else {
        if (!(info->flags & (KH_WORD_EN | KH_WORD_USER_EN | KH_WORD_TECH))) return 0;
        rank = info->en_rank;
    }
    if (rank == 0) return 50;
    if (rank <= 500) return 120;
    if (rank <= 3000) return 100;
    if (rank <= 15000) return 80;
    return 65;
}

static void count_context_langs(const kh_engine_t *eng, int *out_fa, int *out_en) {
    int i, fa = 0, en = 0;
    for (i = 0; i < eng->recent_lang_count; i++) {
        if (eng->recent_langs[i] == KH_LANG_FA) fa++;
        else if (eng->recent_langs[i] == KH_LANG_EN) en++;
    }
    if (out_fa) *out_fa = fa;
    if (out_en) *out_en = en;
}

bool kh_hotkey_matches(kh_hotkey_t hk, kh_key_t key, uint32_t mods) {
    uint32_t mask = KH_MOD_SHIFT | KH_MOD_CTRL | KH_MOD_ALT | KH_MOD_SUPER;
    if (hk.key == KH_KEY_NONE) return false;
    return (hk.key == key) && ((mods & mask) == (hk.mods & mask));
}

static const char *key_short_name(kh_key_t k) {
    static char single[2];
    if (k >= KH_KEY_A && k <= KH_KEY_Z) {
        single[0] = (char)('A' + (k - KH_KEY_A));
        single[1] = '\0';
        return single;
    }
    switch (k) {
        case KH_KEY_SPACE: return "Space";
        case KH_KEY_ENTER: return "Enter";
        case KH_KEY_PAUSE: return "Pause";
        case KH_KEY_TAB:   return "Tab";
        default:           return "None";
    }
}

size_t kh_hotkey_format(kh_hotkey_t hk, char *out, size_t out_cap) {
    size_t pos = 0;
    if (!out || out_cap == 0) return 0;
    out[0] = '\0';
    if (hk.key == KH_KEY_NONE) {
        return append_str_safe(out, 0, out_cap, "Disabled");
    }
    if (hk.mods & KH_MOD_CTRL)  pos = append_str_safe(out, pos, out_cap, "Ctrl+");
    if (hk.mods & KH_MOD_ALT)   pos = append_str_safe(out, pos, out_cap, "Alt+");
    if (hk.mods & KH_MOD_SHIFT) pos = append_str_safe(out, pos, out_cap, "Shift+");
    if (hk.mods & KH_MOD_SUPER) pos = append_str_safe(out, pos, out_cap, "Win+");
    pos = append_str_safe(out, pos, out_cap, key_short_name(hk.key));
    return pos;
}

void kh_engine_push_context_lang(kh_engine_t *eng, kh_lang_t lang) {
    int i;
    if (!eng || lang == KH_LANG_UNKNOWN) return;
    if (eng->recent_lang_count < KH_CONTEXT_WINDOW) {
        eng->recent_langs[eng->recent_lang_count++] = lang;
    } else {
        for (i = 0; i + 1 < KH_CONTEXT_WINDOW; i++) {
            eng->recent_langs[i] = eng->recent_langs[i + 1];
        }
        eng->recent_langs[KH_CONTEXT_WINDOW - 1] = lang;
    }
}

void kh_engine_init(kh_engine_t *eng, kh_dict_t *dict, const kh_config_t *cfg) {
    if (!eng) return;
    memset(eng, 0, sizeof(*eng));
    eng->dict = dict;
    if (cfg) eng->config = *cfg;
    eng->active_lang = KH_LANG_EN;
    eng->at_paragraph_start = true;
}

void kh_engine_update_config(kh_engine_t *eng, const kh_config_t *cfg) {
    if (!eng || !cfg) return;
    eng->config = *cfg;
}

void kh_engine_reset(kh_engine_t *eng) {
    if (!eng) return;
    eng->key_count = 0;
    eng->dirty = false;
    eng->num_len = 0;
    eng->num_buf[0] = '\0';
    eng->prev_num[0] = '\0';
    eng->prev_was_num_space = false;
    eng->prev_fa_word[0] = '\0';
    eng->prev_was_space = false;
    eng->last_key_count = 0;
    eng->last_had_trailing_space = false;
    eng->last_trailing_cp = 0;
    eng->has_last_auto = false;
    eng->last_auto_original[0] = '\0';
    eng->last_auto_replaced[0] = '\0';
    eng->last_auto_trailing_chars = 0;
    eng->last_auto_trailing_cp = 0;
    eng->last_auto_trailing_key = KH_KEY_NONE;
    eng->recent_lang_count = 0;
    eng->at_paragraph_start = true;
}

void kh_engine_set_active_lang(kh_engine_t *eng, kh_lang_t lang) {
    if (!eng) return;
    if (lang != KH_LANG_UNKNOWN) {
        eng->active_lang = lang;
    }
}

bool kh_engine_decide_word(const kh_engine_t *eng, const char *en_word, const char *fa_word,
                           kh_lang_t assumed_lang, kh_lang_t *out_target) {
    kh_dict_info_t en_info, fa_info;
    bool en_found, fa_found;
    int en_score, fa_score;
    size_t en_chars, fa_chars;

    if (!eng || !eng->dict || !en_word || !fa_word || !out_target) return false;
    *out_target = assumed_lang;

    en_chars = kh_utf8_char_count(en_word);
    fa_chars = kh_utf8_char_count(fa_word);
    if (en_chars < 2 || fa_chars < 2) return false;

    if (assumed_lang == KH_LANG_EN && has_code_or_url_shape(en_word)) return false;

    if (assumed_lang == KH_LANG_EN &&
        (eng->config.capslock_mode == KH_CAPS_DEFAULT || eng->config.capslock_mode == KH_CAPS_FORCE_EN) &&
        is_all_caps_latin(en_word)) {
        return false;
    }

    memset(&en_info, 0, sizeof(en_info));
    memset(&fa_info, 0, sizeof(fa_info));
    en_found = kh_dict_lookup(eng->dict, en_word, &en_info);
    fa_found = eng->config.word_form_recognition
                   ? kh_dict_lookup_fa_morph(eng->dict, fa_word, &fa_info)
                   : kh_dict_lookup(eng->dict, fa_word, &fa_info);

    if ((en_found && (en_info.flags & KH_WORD_IGNORE)) ||
        (fa_found && (fa_info.flags & KH_WORD_IGNORE))) {
        return false;
    }

    if (assumed_lang == KH_LANG_EN && eng->config.ignore_technical &&
        en_found && (en_info.flags & KH_WORD_TECH)) {
        return false;
    }

    en_score = score_word(&en_info, en_found, false);
    fa_score = score_word(&fa_info, fa_found, true);

    if (assumed_lang == KH_LANG_EN && en_score == 0 && fa_score > 0) {
        *out_target = KH_LANG_FA;
        return true;
    }
    if (assumed_lang == KH_LANG_FA && fa_score == 0 && en_score > 0) {
        *out_target = KH_LANG_EN;
        return true;
    }

    if (en_score > 0 && fa_score > 0) {
        int fa_ctx = 0, en_ctx = 0;
        switch (eng->config.ambiguous_policy) {
            case KH_AMBIG_PREFER_CURRENT:
                return false;
            case KH_AMBIG_PREFER_FA:
                if (assumed_lang == KH_LANG_EN) {
                    *out_target = KH_LANG_FA;
                    return true;
                }
                return false;
            case KH_AMBIG_PREFER_EN:
                if (assumed_lang == KH_LANG_FA) {
                    *out_target = KH_LANG_EN;
                    return true;
                }
                return false;
            case KH_AMBIG_CONTEXTUAL:
            default:
                count_context_langs(eng, &fa_ctx, &en_ctx);
                if (assumed_lang == KH_LANG_EN &&
                    ((fa_ctx > en_ctx && fa_score + 20 >= en_score) ||
                     (fa_ctx >= 1 && fa_score >= en_score + 35))) {
                    *out_target = KH_LANG_FA;
                    return true;
                }
                if (assumed_lang == KH_LANG_FA &&
                    ((en_ctx > fa_ctx && en_score + 20 >= fa_score) ||
                     (en_ctx >= 1 && en_score >= fa_score + 35))) {
                    *out_target = KH_LANG_EN;
                    return true;
                }
                return false;
        }
    }

    return false;
}

static uint32_t maybe_convert_trailing_punct(const kh_engine_t *eng, uint32_t cp, kh_lang_t target_lang) {
    if (!eng->config.convert_punctuation) return cp;
    if (target_lang == KH_LANG_FA) {
        if (cp == '?') return 0x061Fu;
        if (cp == ',') return 0x060Cu;
        if (cp == ';') return 0x061Bu;
    } else if (target_lang == KH_LANG_EN) {
        if (cp == 0x061Fu) return '?';
        if (cp == 0x060Cu) return ',';
        if (cp == 0x061Bu) return ';';
    }
    return cp;
}

kh_action_t kh_engine_on_shift_tap(kh_engine_t *eng, bool is_right_shift) {
    kh_action_t act;
    kh_lang_t target;
    memset(&act, 0, sizeof(act));
    if (!eng || !eng->config.enabled || !eng->config.shift_lang_switch) return act;

    target = is_right_shift ? KH_LANG_FA : KH_LANG_EN;
    if (eng->active_lang == target) return act;

    act.kind = KH_ACTION_SWITCH_LANG;
    act.from_lang = eng->active_lang;
    act.to_lang = target;
    act.switch_layout = true;
    if (eng->config.auto_paragraph_dir && eng->at_paragraph_start) {
        act.paragraph_dir = (target == KH_LANG_FA) ? KH_PARA_RTL : KH_PARA_LTR;
    }
    eng->active_lang = target;
    eng->key_count = 0;
    eng->dirty = false;
    return act;
}

kh_action_t kh_engine_on_key(kh_engine_t *eng, kh_key_event_t ev) {
    return kh_engine_on_key_at(eng, ev, 0);
}

kh_action_t kh_engine_on_key_at(kh_engine_t *eng, kh_key_event_t ev, uint64_t now_ms) {
    kh_action_t act;
    uint32_t boundary_cp = 0;
    bool shift;
    char dch = 0;

    memset(&act, 0, sizeof(act));
    if (!eng || !eng->config.enabled) return act;

    /* Smart CapsLock: Switch Language mode */
    if (ev.key == KH_KEY_CAPSLOCK) {
        if (eng->config.capslock_mode == KH_CAPS_SWITCH_LANG) {
            kh_lang_t target = (eng->active_lang == KH_LANG_FA) ? KH_LANG_EN : KH_LANG_FA;
            act.kind = KH_ACTION_SWITCH_LANG;
            act.from_lang = eng->active_lang;
            act.to_lang = target;
            act.switch_layout = true;
            act.swallow_trigger = true;
            if (eng->config.auto_paragraph_dir && eng->at_paragraph_start) {
                act.paragraph_dir = (target == KH_LANG_FA) ? KH_PARA_RTL : KH_PARA_LTR;
            }
            eng->active_lang = target;
            eng->key_count = 0;
            eng->dirty = false;
            return act;
        }
        return act;
    }

    /* Temporary English Hold-Key while in Persian mode */
    if ((ev.mods & KH_MOD_HOLD_EN) && eng->config.english_hold_key != KH_HOLD_NONE &&
        eng->active_lang == KH_LANG_FA) {
        bool en_shift = ((ev.mods & KH_MOD_SHIFT) != 0) ^ ((ev.mods & KH_MOD_CAPS) != 0);
        uint32_t en_cp = kh_keymap_to_en(ev.key, en_shift);
        if (en_cp != 0) {
            act.kind = KH_ACTION_INSERT_CHAR;
            act.swallow_trigger = true;
            act.from_lang = KH_LANG_FA;
            act.to_lang = KH_LANG_EN;
            kh_utf8_append_cp(act.replacement, 0, sizeof(act.replacement), en_cp);
            eng->key_count = 0;
            eng->dirty = false;
            eng->prev_fa_word[0] = '\0';
            eng->prev_was_space = false;
            return act;
        }
    }

    /* Temporary Persian Hold-Key while in English mode */
    if ((ev.mods & KH_MOD_HOLD_FA) && eng->config.persian_hold_key != KH_HOLD_NONE &&
        eng->active_lang == KH_LANG_EN) {
        bool fa_shift = (ev.mods & KH_MOD_SHIFT) != 0;
        uint32_t fa_cp = kh_keymap_to_fa(eng->config.layout_profile, ev.key, fa_shift);
        if (fa_cp != 0) {
            act.kind = KH_ACTION_INSERT_CHAR;
            act.swallow_trigger = true;
            act.from_lang = KH_LANG_EN;
            act.to_lang = KH_LANG_FA;
            kh_utf8_append_cp(act.replacement, 0, sizeof(act.replacement), fa_cp);
            eng->key_count = 0;
            eng->dirty = false;
            return act;
        }
    }

    /* Smart CapsLock: Force English mode when CapsLock is ON */
    if (eng->config.capslock_mode == KH_CAPS_FORCE_EN && (ev.mods & KH_MOD_CAPS)) {
        if (eng->active_lang == KH_LANG_FA && !(ev.mods & (KH_MOD_CTRL | KH_MOD_ALT | KH_MOD_SUPER))) {
            bool en_shift = (ev.mods & KH_MOD_SHIFT) == 0;
            uint32_t en_cp = kh_keymap_to_en(ev.key, en_shift);
            if (en_cp != 0) {
                act.kind = KH_ACTION_INSERT_CHAR;
                act.swallow_trigger = true;
                act.from_lang = KH_LANG_FA;
                act.to_lang = KH_LANG_EN;
                kh_utf8_append_cp(act.replacement, 0, sizeof(act.replacement), en_cp);
                eng->key_count = 0;
                eng->dirty = false;
                return act;
            }
        }
        if (eng->active_lang == KH_LANG_EN) {
            if (ev.key == KH_KEY_SPACE || ev.key == KH_KEY_ENTER) {
                eng->key_count = 0;
                eng->dirty = false;
            }
            return act;
        }
    }

    /* Customizable global hotkeys handled by the core engine */
    if (kh_hotkey_matches(eng->config.hk_convert_word, ev.key, ev.mods) ||
        (ev.key == KH_KEY_SPACE && (ev.mods & KH_MOD_CTRL) && (ev.mods & KH_MOD_SHIFT))) {
        act = kh_engine_manual_convert(eng);
        act.swallow_trigger = true;
        return act;
    }
    if (kh_hotkey_matches(eng->config.hk_undo_last, ev.key, ev.mods)) {
        act = kh_engine_undo_last(eng, eng->config.learn_from_undo);
        act.swallow_trigger = (act.kind != KH_ACTION_NONE);
        return act;
    }

    /* Ctrl/Alt/Super combinations reset the word buffer */
    if (ev.mods & (KH_MOD_CTRL | KH_MOD_ALT | KH_MOD_SUPER)) {
        if ((ev.key == KH_KEY_Z) && (ev.mods & KH_MOD_CTRL) && eng->has_last_auto) {
            if (eng->config.learn_from_undo && eng->last_auto_original[0]) {
                if (eng->dict) {
                    kh_dict_add(eng->dict, eng->last_auto_original, KH_WORD_IGNORE, 0);
                }
                snprintf(act.learned_exception, sizeof(act.learned_exception), "%s", eng->last_auto_original);
            }
            eng->has_last_auto = false;
        }
        kh_engine_reset(eng);
        return act;
    }

    if (ev.key == KH_KEY_PAUSE) {
        return kh_engine_manual_convert(eng);
    }

    if (is_reset_key(eng, ev.key)) {
        kh_engine_reset(eng);
        return act;
    }

    if (ev.key == KH_KEY_BACKSPACE) {
        if (eng->key_count > 0) {
            eng->key_count--;
        } else if (eng->num_len > 0) {
            eng->num_buf[--eng->num_len] = '\0';
        } else if (eng->config.undo_on_backspace && eng->has_last_auto) {
            bool within_win = (now_ms == 0) ||
                              (now_ms >= eng->last_auto_time_ms &&
                               (now_ms - eng->last_auto_time_ms) <= (uint64_t)eng->config.undo_backspace_window_ms);
            if (within_win) {
                act = kh_engine_undo_last(eng, eng->config.learn_from_undo);
                act.swallow_trigger = true;
                return act;
            }
            eng->has_last_auto = false;
        } else {
            eng->prev_fa_word[0] = '\0';
            eng->prev_was_space = false;
            eng->prev_num[0] = '\0';
            eng->prev_was_num_space = false;
        }
        return act;
    }

    shift = (ev.mods & KH_MOD_SHIFT) != 0;

    if (!shift && is_digit_key(ev.key, &dch) && eng->key_count == 0 && !eng->dirty) {
        if (eng->num_len + 1 < (int)sizeof(eng->num_buf)) {
            eng->num_buf[eng->num_len++] = dch;
            eng->num_buf[eng->num_len] = '\0';
        }
        return act;
    }

    if (is_word_key(ev.key)) {
        eng->has_last_auto = false;
        if (eng->num_len > 0) {
            eng->dirty = true;
            eng->num_len = 0;
            eng->num_buf[0] = '\0';
            return act;
        }
        if (eng->key_count < KH_MAX_WORD_KEYS) {
            eng->keys[eng->key_count++] = ev;
        } else {
            eng->dirty = true;
        }
        return act;
    }

    /* Check word boundary (Space, Enter, optional Tab, ., ?, !). */
    if (is_boundary_key(eng, ev.key, shift, &boundary_cp)) {
        char en_word[128];
        char fa_word[128];
        kh_lang_t target_lang = eng->active_lang;
        bool non_char_boundary = (ev.key == KH_KEY_ENTER || ev.key == KH_KEY_TAB);

        if (eng->num_len > 0 && eng->key_count == 0 && !eng->dirty) {
            /* Only live-convert ASCII digits when convert_digits is explicitly enabled.
             * Amount grouping is NEVER applied to standalone numbers (avoids corrupting
             * bank card numbers, national IDs, OTPs, and phone numbers); it only triggers
             * in step 1b when followed by a currency word (e.g. تومان / ریال). */
            if (eng->active_lang == KH_LANG_FA && eng->config.convert_digits) {
                char formatted[128];
                kh_persian_convert_digits(eng->num_buf, formatted, sizeof(formatted), true);
                if (strcmp(formatted, eng->num_buf) != 0) {
                    size_t rlen;
                    uint32_t out_boundary = maybe_convert_trailing_punct(eng, boundary_cp, KH_LANG_FA);
                    act.kind = KH_ACTION_REPLACE;
                    act.swallow_trigger = true;
                    act.backspace_count = eng->num_len;
                    snprintf(act.original, sizeof(act.original), "%s", eng->num_buf);
                    snprintf(act.replacement, sizeof(act.replacement), "%s", formatted);
                    rlen = strlen(act.replacement);
                    if (!non_char_boundary) {
                        kh_utf8_append_cp(act.replacement, rlen, sizeof(act.replacement), out_boundary);
                    } else {
                        act.trailing_key = ev.key;
                    }
                    act.from_lang = KH_LANG_FA;
                    act.to_lang = KH_LANG_FA;
                }
            }
            if (ev.key == KH_KEY_SPACE) {
                snprintf(eng->prev_num, sizeof(eng->prev_num), "%s", eng->num_buf);
                eng->prev_was_num_space = true;
            } else {
                eng->prev_num[0] = '\0';
                eng->prev_was_num_space = false;
            }
            eng->num_len = 0;
            eng->num_buf[0] = '\0';
            eng->last_key_count = 0;
            eng->last_had_trailing_space = false;
            eng->has_last_auto = false;
            if (ev.key == KH_KEY_ENTER) eng->at_paragraph_start = true;
            return act;
        }

        if (eng->key_count == 0 || eng->dirty) {
            /* Any repeated boundary (including a 2nd Space) breaks ZWNJ/amount/Pause adjacency. */
            eng->key_count = 0;
            eng->dirty = false;
            eng->num_len = 0;
            eng->num_buf[0] = '\0';
            eng->prev_fa_word[0] = '\0';
            eng->prev_was_space = false;
            eng->prev_num[0] = '\0';
            eng->prev_was_num_space = false;
            eng->last_key_count = 0;
            eng->last_had_trailing_space = false;
            eng->has_last_auto = false;
            if (ev.key == KH_KEY_ENTER || ev.key == KH_KEY_TAB) {
                eng->recent_lang_count = 0;
                eng->at_paragraph_start = true;
            }
            return act;
        }

        build_candidates_from_keys(eng, eng->keys, eng->key_count,
                                   en_word, sizeof(en_word), fa_word, sizeof(fa_word));

        if (!non_char_boundary) {
            memcpy(eng->last_keys, eng->keys, (size_t)eng->key_count * sizeof(kh_key_event_t));
            eng->last_key_count = eng->key_count;
            eng->last_had_trailing_space = (ev.key == KH_KEY_SPACE || ev.key == KH_KEY_PERIOD ||
                                            ev.key == KH_KEY_SLASH || (ev.key == KH_KEY_1 && shift));
            eng->last_trailing_cp = boundary_cp;
        } else {
            eng->last_key_count = 0;
            eng->last_had_trailing_space = false;
            eng->last_trailing_cp = 0;
        }

        /* 1. Automatic layout correction */
        if (eng->config.mode == KH_MODE_AUTO &&
            kh_engine_decide_word(eng, en_word, fa_word, eng->active_lang, &target_lang)) {
            const char *src_word = (eng->active_lang == KH_LANG_EN) ? en_word : fa_word;
            const char *dst_word = (target_lang == KH_LANG_FA) ? fa_word : en_word;
            uint32_t out_boundary = maybe_convert_trailing_punct(eng, boundary_cp, target_lang);
            size_t rlen;

            act.kind = KH_ACTION_REPLACE;
            act.swallow_trigger = true;
            act.backspace_count = (int)kh_utf8_char_count(src_word);
            snprintf(act.original, sizeof(act.original), "%s", src_word);
            snprintf(act.replacement, sizeof(act.replacement), "%s", dst_word);
            rlen = strlen(act.replacement);
            if (!non_char_boundary) {
                kh_utf8_append_cp(act.replacement, rlen, sizeof(act.replacement), out_boundary);
            } else {
                act.trailing_key = ev.key;
            }
            act.from_lang = eng->active_lang;
            act.to_lang = target_lang;
            act.switch_layout = eng->config.auto_switch_layout;
            act.manual = false;
            if (eng->config.auto_paragraph_dir && eng->at_paragraph_start) {
                act.paragraph_dir = (target_lang == KH_LANG_FA) ? KH_PARA_RTL : KH_PARA_LTR;
            }

            eng->has_last_auto = true;
            eng->last_auto_time_ms = now_ms;
            snprintf(eng->last_auto_original, sizeof(eng->last_auto_original), "%s", src_word);
            snprintf(eng->last_auto_replaced, sizeof(eng->last_auto_replaced), "%s", act.replacement);
            eng->last_auto_from_lang = eng->active_lang;
            eng->last_auto_trailing_chars = non_char_boundary ? 0 : 1;
            eng->last_auto_trailing_cp = non_char_boundary ? 0 : boundary_cp;
            eng->last_auto_trailing_key = non_char_boundary ? ev.key : KH_KEY_NONE;

            kh_engine_push_context_lang(eng, target_lang);
            eng->at_paragraph_start = non_char_boundary;

            if (target_lang == KH_LANG_FA) {
                snprintf(eng->prev_fa_word, sizeof(eng->prev_fa_word), "%s", dst_word);
                eng->prev_was_space = (ev.key == KH_KEY_SPACE);
            } else {
                eng->prev_fa_word[0] = '\0';
                eng->prev_was_space = false;
            }
            if (eng->config.auto_switch_layout) {
                eng->active_lang = target_lang;
            }
            eng->key_count = 0;
            eng->dirty = false;
            eng->prev_num[0] = '\0';
            eng->prev_was_num_space = false;
            return act;
        }

        /* 1b. Currency-followed amount formatting (safe: only triggers after currency word) */
        if (eng->config.format_amounts && eng->active_lang == KH_LANG_FA &&
            eng->prev_was_num_space && eng->prev_num[0] != '\0' &&
            kh_persian_is_currency_word(fa_word)) {
            char fmt_num[64];
            if (kh_persian_format_amount(eng->prev_num, fmt_num, sizeof(fmt_num),
                                         eng->config.convert_digits, true)) {
                size_t prev_chars = kh_utf8_char_count(eng->prev_num);
                size_t curr_chars = kh_utf8_char_count(fa_word);
                uint32_t out_boundary = maybe_convert_trailing_punct(eng, boundary_cp, KH_LANG_FA);
                size_t rlen;

                act.kind = KH_ACTION_REPLACE;
                act.swallow_trigger = true;
                act.backspace_count = (int)(prev_chars + 1 + curr_chars);
                snprintf(act.original, sizeof(act.original), "%s %s", eng->prev_num, fa_word);
                snprintf(act.replacement, sizeof(act.replacement), "%s %s", fmt_num, fa_word);
                rlen = strlen(act.replacement);
                if (!non_char_boundary) {
                    kh_utf8_append_cp(act.replacement, rlen, sizeof(act.replacement), out_boundary);
                } else {
                    act.trailing_key = ev.key;
                }
                act.from_lang = KH_LANG_FA;
                act.to_lang = KH_LANG_FA;
                eng->prev_num[0] = '\0';
                eng->prev_was_num_space = false;
                eng->key_count = 0;
                eng->dirty = false;
                kh_engine_push_context_lang(eng, KH_LANG_FA);
                eng->at_paragraph_start = non_char_boundary;
                return act;
            }
        }

        /* 2. ZWNJ join with previous Persian word */
        if (eng->config.auto_zwnj && eng->active_lang == KH_LANG_FA &&
            eng->prev_was_space && eng->prev_fa_word[0] != '\0') {
            char joined[256];
            if (kh_persian_try_join_zwnj(eng->prev_fa_word, fa_word, joined, sizeof(joined))) {
                size_t prev_chars = kh_utf8_char_count(eng->prev_fa_word);
                size_t curr_chars = kh_utf8_char_count(fa_word);
                uint32_t out_boundary = maybe_convert_trailing_punct(eng, boundary_cp, KH_LANG_FA);
                size_t rlen;

                act.kind = KH_ACTION_REPLACE;
                act.swallow_trigger = true;
                act.backspace_count = (int)(prev_chars + 1 + curr_chars);
                snprintf(act.original, sizeof(act.original), "%s %s", eng->prev_fa_word, fa_word);
                snprintf(act.replacement, sizeof(act.replacement), "%s", joined);
                rlen = strlen(act.replacement);
                if (!non_char_boundary) {
                    kh_utf8_append_cp(act.replacement, rlen, sizeof(act.replacement), out_boundary);
                } else {
                    act.trailing_key = ev.key;
                }
                act.from_lang = KH_LANG_FA;
                act.to_lang = KH_LANG_FA;
                act.switch_layout = false;
                act.manual = false;

                snprintf(eng->prev_fa_word, sizeof(eng->prev_fa_word), "%s", joined);
                eng->prev_was_space = (ev.key == KH_KEY_SPACE);
                eng->key_count = 0;
                eng->dirty = false;
                kh_engine_push_context_lang(eng, KH_LANG_FA);
                eng->at_paragraph_start = non_char_boundary;
                return act;
            }
        }

        kh_engine_push_context_lang(eng, eng->active_lang);
        if (non_char_boundary || boundary_cp == '.' || boundary_cp == '?' || boundary_cp == '!') {
            eng->recent_lang_count = 0;
        }
        eng->at_paragraph_start = non_char_boundary;

        if (eng->active_lang == KH_LANG_FA && ev.key == KH_KEY_SPACE) {
            snprintf(eng->prev_fa_word, sizeof(eng->prev_fa_word), "%s", fa_word);
            eng->prev_was_space = true;
        } else {
            eng->prev_fa_word[0] = '\0';
            eng->prev_was_space = false;
        }

        eng->prev_num[0] = '\0';
        eng->prev_was_num_space = false;
        eng->key_count = 0;
        eng->dirty = false;
        return act;
    }

    eng->dirty = true;
    eng->num_len = 0;
    eng->num_buf[0] = '\0';
    eng->prev_fa_word[0] = '\0';
    eng->prev_was_space = false;
    return act;
}

kh_action_t kh_engine_manual_convert(kh_engine_t *eng) {
    kh_action_t act;
    const kh_key_event_t *keys = NULL;
    int count = 0;
    bool had_trailing = false;
    uint32_t trailing_cp = 0;
    char en_word[128];
    char fa_word[128];
    kh_lang_t target;

    memset(&act, 0, sizeof(act));
    if (!eng) return act;

    if (eng->key_count > 0 && !eng->dirty) {
        keys = eng->keys;
        count = eng->key_count;
    } else if (eng->last_key_count > 0) {
        keys = eng->last_keys;
        count = eng->last_key_count;
        had_trailing = eng->last_had_trailing_space;
        trailing_cp = eng->last_trailing_cp;
    } else {
        return act;
    }

    build_candidates_from_keys(eng, keys, count, en_word, sizeof(en_word), fa_word, sizeof(fa_word));
    target = (eng->active_lang == KH_LANG_FA) ? KH_LANG_EN : KH_LANG_FA;

    {
        const char *src_word = (eng->active_lang == KH_LANG_EN) ? en_word : fa_word;
        const char *dst_word = (target == KH_LANG_FA) ? fa_word : en_word;
        size_t rlen;

        act.kind = KH_ACTION_REPLACE;
        act.swallow_trigger = true;
        act.backspace_count = (int)kh_utf8_char_count(src_word) + (had_trailing ? 1 : 0);
        snprintf(act.original, sizeof(act.original), "%s", src_word);
        snprintf(act.replacement, sizeof(act.replacement), "%s", dst_word);
        rlen = strlen(act.replacement);
        if (had_trailing && trailing_cp) {
            uint32_t out_cp = maybe_convert_trailing_punct(eng, trailing_cp, target);
            kh_utf8_append_cp(act.replacement, rlen, sizeof(act.replacement), out_cp);
        }
        act.from_lang = eng->active_lang;
        act.to_lang = target;
        act.switch_layout = eng->config.auto_switch_layout;
        act.manual = true;

        if (eng->config.auto_switch_layout) {
            eng->active_lang = target;
        }
        kh_engine_push_context_lang(eng, target);
        eng->key_count = 0;
        eng->dirty = false;
    }
    return act;
}

kh_action_t kh_engine_undo_last(kh_engine_t *eng, bool learn_exception) {
    kh_action_t act;
    memset(&act, 0, sizeof(act));
    if (!eng || !eng->has_last_auto) return act;

    act.kind = KH_ACTION_REPLACE;
    act.swallow_trigger = true;
    act.backspace_count = (int)kh_utf8_char_count(eng->last_auto_replaced) +
                          (eng->last_auto_trailing_key != KH_KEY_NONE ? 1 : 0);
    act.trailing_key = eng->last_auto_trailing_key;
    snprintf(act.original, sizeof(act.original), "%s", eng->last_auto_replaced);
    snprintf(act.replacement, sizeof(act.replacement), "%s", eng->last_auto_original);
    if (eng->last_auto_trailing_chars > 0) {
        uint32_t cp = eng->last_auto_trailing_cp ? eng->last_auto_trailing_cp : ' ';
        kh_utf8_append_cp(act.replacement, strlen(act.replacement), sizeof(act.replacement), cp);
    }
    act.from_lang = eng->active_lang;
    act.to_lang = eng->last_auto_from_lang;
    act.switch_layout = eng->config.auto_switch_layout;
    act.manual = true;

    if (learn_exception && eng->last_auto_original[0]) {
        if (eng->dict) {
            kh_dict_add(eng->dict, eng->last_auto_original, KH_WORD_IGNORE, 0);
        }
        snprintf(act.learned_exception, sizeof(act.learned_exception), "%s", eng->last_auto_original);
    }
    eng->active_lang = eng->last_auto_from_lang;
    eng->has_last_auto = false;
    return act;
}

int kh_engine_process_text(const kh_engine_t *eng, const char *input, kh_lang_t assumed_lang,
                           char *out, size_t out_cap) {
    kh_engine_t local;
    char work[2048];
    char fmt[2048];
    size_t in_len, i = 0, wlen = 0;
    int conversions = 0;
    bool has_persian_out = false;

    if (!eng || !input || !out || out_cap == 0) return 0;
    local = *eng;
    local.recent_lang_count = 0;
    out[0] = '\0';
    work[0] = '\0';
    in_len = strlen(input);

    while (i < in_len) {
        if (input[i] == ' ' || input[i] == '\t' || input[i] == '\n') {
            if (input[i] == '\n') local.recent_lang_count = 0;
            if (wlen + 1 < sizeof(work)) work[wlen++] = input[i];
            i++;
            continue;
        }
        {
            char tok[128];
            char core_tok[128];
            char trailing[16];
            size_t tlen = 0, clen = 0, trlen = 0;
            char en_cand[128], fa_cand[128];
            kh_lang_t target = assumed_lang;
            bool is_fa_input = false;
            const char *chosen;

            while (i < in_len && input[i] != ' ' && input[i] != '\t' && input[i] != '\n') {
                if (tlen + 1 < sizeof(tok)) tok[tlen++] = input[i];
                i++;
            }
            tok[tlen] = '\0';

            clen = tlen;
            while (clen > 0 && (tok[clen - 1] == '.' || tok[clen - 1] == '?' || tok[clen - 1] == '!')) {
                clen--;
            }
            memcpy(core_tok, tok, clen);
            core_tok[clen] = '\0';
            trlen = tlen - clen;
            if (trlen >= sizeof(trailing)) trlen = sizeof(trailing) - 1;
            memcpy(trailing, tok + clen, trlen);
            trailing[trlen] = '\0';

            {
                uint32_t first_cp = 0;
                kh_utf8_decode(core_tok, clen, &first_cp);
                is_fa_input = kh_is_persian_letter(first_cp);
            }
            {
                kh_lang_t tok_lang = (assumed_lang != KH_LANG_UNKNOWN)
                                         ? assumed_lang
                                         : (is_fa_input ? KH_LANG_FA : KH_LANG_EN);
                if (tok_lang == KH_LANG_FA) {
                    snprintf(fa_cand, sizeof(fa_cand), "%s", core_tok);
                    kh_keymap_fa_to_en_str(local.config.layout_profile, core_tok, en_cand, sizeof(en_cand));
                } else {
                    snprintf(en_cand, sizeof(en_cand), "%s", core_tok);
                    kh_keymap_en_to_fa_str(local.config.layout_profile, core_tok, fa_cand, sizeof(fa_cand));
                }

                if (kh_engine_decide_word(&local, en_cand, fa_cand, tok_lang, &target)) {
                    chosen = (target == KH_LANG_FA) ? fa_cand : en_cand;
                    conversions++;
                    kh_engine_push_context_lang(&local, target);
                    if (target == KH_LANG_FA) has_persian_out = true;
                } else {
                    chosen = core_tok;
                    kh_engine_push_context_lang(&local, tok_lang);
                    if (tok_lang == KH_LANG_FA) has_persian_out = true;
                }
            }

            wlen = append_str_safe(work, wlen, sizeof(work), chosen);
            if (trlen > 0 && wlen < sizeof(work) - 4) {
                size_t k;
                for (k = 0; k < trlen; k++) {
                    uint32_t cp = (unsigned char)trailing[k];
                    if (has_persian_out) cp = maybe_convert_trailing_punct(&local, cp, KH_LANG_FA);
                    wlen = kh_utf8_append_cp(work, wlen, sizeof(work), cp);
                }
            }
        }
    }
    work[wlen < sizeof(work) ? wlen : sizeof(work) - 1] = '\0';

    if (has_persian_out) {
        kh_persian_format_sentence_ex(work, fmt, sizeof(fmt),
                                      local.config.auto_zwnj,
                                      local.config.normalize_arabic,
                                      false,
                                      local.config.convert_digits,
                                      local.config.format_amounts);
        if (local.config.stabilize_bidi) {
            kh_persian_stabilize_bidi(fmt, out, out_cap);
        } else {
            snprintf(out, out_cap, "%s", fmt);
        }
    } else {
        snprintf(out, out_cap, "%s", work);
    }
    return conversions;
}

bool kh_engine_convert_selection_smart(const kh_engine_t *eng, const char *selection,
                                       bool smart_non_dict_only,
                                       char *out, size_t out_cap, kh_lang_t *out_target_lang) {
    size_t len, i = 0, fa_letters = 0, en_letters = 0;
    kh_lang_t target;
    size_t out_len = 0;

    if (!eng || !selection || !out || out_cap == 0) return false;
    out[0] = '\0';
    len = strlen(selection);
    if (len == 0) return false;

    while (i < len) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(selection + i, len - i, &cp);
        if (step == 0) break;
        i += step;
        if (kh_is_persian_letter(cp)) fa_letters++;
        else if (kh_is_latin_letter(cp)) en_letters++;
    }
    if (fa_letters == 0 && en_letters == 0) return false;

    target = (fa_letters >= en_letters) ? KH_LANG_EN : KH_LANG_FA;
    if (out_target_lang) *out_target_lang = target;

    i = 0;
    while (i < len && out_len + 1 < out_cap) {
        size_t line_start = i;
        char line_in[1024];
        char line_conv[1024];
        char line_fmt[1024];
        char line_bidi[1280];
        size_t line_len;
        bool has_cr = false;
        bool has_lf = false;

        while (i < len && selection[i] != '\r' && selection[i] != '\n') i++;
        line_len = i - line_start;
        if (line_len >= sizeof(line_in)) line_len = sizeof(line_in) - 1;
        memcpy(line_in, selection + line_start, line_len);
        line_in[line_len] = '\0';

        if (i < len && selection[i] == '\r') { has_cr = true; i++; }
        if (i < len && selection[i] == '\n') { has_lf = true; i++; }

        if (smart_non_dict_only) {
            /* Only flip tokens that are not valid in their current script (keeps valid English & Persian intact). */
            kh_engine_process_text(eng, line_in, KH_LANG_UNKNOWN, line_bidi, sizeof(line_bidi));
        } else if (target == KH_LANG_FA) {
            if (eng->config.protect_english_in_selection) {
                /* Convert mistyped tokens to FA while preserving valid dictionary English/tech words. */
                size_t p = 0, llen = strlen(line_in), clen = 0;
                line_conv[0] = '\0';
                while (p < llen) {
                    if (line_in[p] == ' ' || line_in[p] == '\t') {
                        if (clen + 1 < sizeof(line_conv)) line_conv[clen++] = line_in[p];
                        p++;
                        continue;
                    }
                    {
                        char tok[128];
                        char fa_tok[128];
                        size_t tl = 0;
                        kh_dict_info_t info;
                        bool keep_en = false;
                        while (p < llen && line_in[p] != ' ' && line_in[p] != '\t') {
                            if (tl + 1 < sizeof(tok)) tok[tl++] = line_in[p];
                            p++;
                        }
                        tok[tl] = '\0';
                        if (has_code_or_url_shape(tok) || is_all_caps_latin(tok)) {
                            keep_en = true;
                        } else if (eng->dict && kh_dict_lookup(eng->dict, tok, &info) &&
                                   (info.flags & (KH_WORD_TECH | KH_WORD_EN)) &&
                                   (info.en_rank > 0 && info.en_rank <= 8000)) {
                            /* Keep common/technical English words untouched during whole-text flip. */
                            keep_en = true;
                        }
                        if (keep_en) {
                            clen = append_str_safe(line_conv, clen, sizeof(line_conv), tok);
                        } else {
                            kh_keymap_en_to_fa_str(eng->config.layout_profile, tok, fa_tok, sizeof(fa_tok));
                            clen = append_str_safe(line_conv, clen, sizeof(line_conv), fa_tok);
                        }
                    }
                }
                line_conv[clen < sizeof(line_conv) ? clen : sizeof(line_conv) - 1] = '\0';
            } else {
                kh_keymap_en_to_fa_str(eng->config.layout_profile, line_in, line_conv, sizeof(line_conv));
            }
            kh_persian_format_sentence_ex(line_conv, line_fmt, sizeof(line_fmt),
                                          eng->config.auto_zwnj,
                                          eng->config.normalize_arabic,
                                          eng->config.convert_punctuation,
                                          eng->config.convert_digits,
                                          eng->config.format_amounts);
            if (eng->config.stabilize_bidi) {
                kh_persian_stabilize_bidi(line_fmt, line_bidi, sizeof(line_bidi));
            } else {
                snprintf(line_bidi, sizeof(line_bidi), "%s", line_fmt);
            }
        } else {
            kh_keymap_fa_to_en_str(eng->config.layout_profile, line_in, line_bidi, sizeof(line_bidi));
        }

        out_len = append_str_safe(out, out_len, out_cap, line_bidi);
        if (has_cr && out_len + 1 < out_cap) out[out_len++] = '\r';
        if (has_lf && out_len + 1 < out_cap) out[out_len++] = '\n';
        out[out_len < out_cap ? out_len : out_cap - 1] = '\0';
    }
    return out_len > 0;
}

bool kh_engine_convert_selection(const kh_engine_t *eng, const char *selection,
                                 char *out, size_t out_cap, kh_lang_t *out_target_lang) {
    return kh_engine_convert_selection_smart(eng, selection, false, out, out_cap, out_target_lang);
}

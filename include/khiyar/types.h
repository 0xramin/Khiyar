#ifndef KHIYAR_TYPES_H
#define KHIYAR_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KH_VERSION_STRING  "0.3.0"
#define KH_MAX_WORD_KEYS   64
#define KH_MAX_WORD_BYTES  256
#define KH_MAX_LIST_ITEMS  64
#define KH_MAX_ITEM_LEN    64
#define KH_MAX_HISTORY     32
#define KH_CONTEXT_WINDOW  4

typedef enum kh_lang {
    KH_LANG_UNKNOWN = 0,
    KH_LANG_EN = 1,
    KH_LANG_FA = 2
} kh_lang_t;

typedef enum kh_layout_profile {
    KH_LAYOUT_ISIRI_9147 = 0,
    KH_LAYOUT_WIN_LEGACY = 1,
    KH_LAYOUT_MACOS_FA   = 2
} kh_layout_profile_t;

typedef enum kh_mode {
    KH_MODE_AUTO = 0,
    KH_MODE_MANUAL_ONLY = 1
} kh_mode_t;

typedef enum kh_ui_lang {
    KH_UI_FA = 0,
    KH_UI_EN = 1
} kh_ui_lang_t;

typedef enum kh_ambiguous_policy {
    KH_AMBIG_CONTEXTUAL      = 0,
    KH_AMBIG_PREFER_CURRENT  = 1,
    KH_AMBIG_PREFER_FA       = 2,
    KH_AMBIG_PREFER_EN       = 3
} kh_ambiguous_policy_t;

typedef enum kh_hold_key {
    KH_HOLD_NONE   = 0,
    KH_HOLD_RALT   = 1,
    KH_HOLD_RSHIFT = 2,
    KH_HOLD_RCTRL  = 3,
    KH_HOLD_LALT   = 4
} kh_hold_key_t;

typedef enum kh_capslock_mode {
    KH_CAPS_DEFAULT     = 0,
    KH_CAPS_SWITCH_LANG = 1,
    KH_CAPS_FORCE_EN    = 2
} kh_capslock_mode_t;

typedef enum kh_para_dir {
    KH_PARA_NONE = 0,
    KH_PARA_LTR  = 1,
    KH_PARA_RTL  = 2
} kh_para_dir_t;

/* OS-independent physical key codes (US QWERTY physical positions). */
typedef enum kh_key {
    KH_KEY_NONE = 0,

    KH_KEY_A, KH_KEY_B, KH_KEY_C, KH_KEY_D, KH_KEY_E, KH_KEY_F, KH_KEY_G,
    KH_KEY_H, KH_KEY_I, KH_KEY_J, KH_KEY_K, KH_KEY_L, KH_KEY_M, KH_KEY_N,
    KH_KEY_O, KH_KEY_P, KH_KEY_Q, KH_KEY_R, KH_KEY_S, KH_KEY_T, KH_KEY_U,
    KH_KEY_V, KH_KEY_W, KH_KEY_X, KH_KEY_Y, KH_KEY_Z,

    KH_KEY_0, KH_KEY_1, KH_KEY_2, KH_KEY_3, KH_KEY_4,
    KH_KEY_5, KH_KEY_6, KH_KEY_7, KH_KEY_8, KH_KEY_9,

    KH_KEY_GRAVE,
    KH_KEY_MINUS,
    KH_KEY_EQUAL,
    KH_KEY_LBRACKET,
    KH_KEY_RBRACKET,
    KH_KEY_BACKSLASH,
    KH_KEY_SEMICOLON,
    KH_KEY_APOSTROPHE,
    KH_KEY_COMMA,
    KH_KEY_PERIOD,
    KH_KEY_SLASH,

    KH_KEY_SPACE,
    KH_KEY_ENTER,
    KH_KEY_BACKSPACE,
    KH_KEY_TAB,
    KH_KEY_ESCAPE,
    KH_KEY_PAUSE,
    KH_KEY_CAPSLOCK,
    KH_KEY_LEFT,
    KH_KEY_RIGHT,
    KH_KEY_UP,
    KH_KEY_DOWN,
    KH_KEY_HOME,
    KH_KEY_END,
    KH_KEY_DELETE
} kh_key_t;

enum {
    KH_MOD_NONE    = 0u,
    KH_MOD_SHIFT   = 1u << 0,
    KH_MOD_CTRL    = 1u << 1,
    KH_MOD_ALT     = 1u << 2,
    KH_MOD_SUPER   = 1u << 3,
    KH_MOD_HOLD_EN = 1u << 4, /* Configured temporary English hold key is pressed */
    KH_MOD_CAPS    = 1u << 5, /* CapsLock toggle state is ON */
    KH_MOD_HOLD_FA = 1u << 6  /* Configured temporary Persian hold key is pressed */
};

typedef struct kh_hotkey {
    kh_key_t key;
    uint32_t mods; /* Bitmask of KH_MOD_SHIFT | KH_MOD_CTRL | KH_MOD_ALT | KH_MOD_SUPER */
} kh_hotkey_t;

typedef struct kh_key_event {
    kh_key_t key;
    uint32_t mods;
    uint32_t codepoint;
} kh_key_event_t;

typedef struct kh_config {
    bool enabled;
    kh_mode_t mode;
    kh_layout_profile_t layout_profile;
    kh_ambiguous_policy_t ambiguous_policy;
    kh_hold_key_t english_hold_key;
    kh_hold_key_t persian_hold_key;
    kh_capslock_mode_t capslock_mode;
    bool shift_lang_switch;            /* Tap LShift -> EN, tap RShift -> FA */

    bool auto_zwnj;
    bool auto_switch_layout;
    bool normalize_arabic;
    bool convert_punctuation;
    bool convert_digits;
    bool format_amounts;
    bool stabilize_bidi;               /* Wrap embedded Latin runs in Persian with LRI/PDI */
    bool auto_paragraph_dir;
    bool word_form_recognition;        /* Morphological Persian suffix/prefix recognition */
    bool correct_on_tab;               /* Treat Tab as a word boundary */
    bool protect_english_in_selection; /* Keep valid English words in smart selection convert */
    bool ignore_technical;
    bool learn_from_undo;
    bool undo_on_backspace;            /* Undo last auto-conversion if Backspace hit within window */
    int undo_backspace_window_ms;      /* Default 1200 ms */

    bool protect_passwords;
    bool protect_payment_fields;       /* Guard credit-card / CVV / IBAN fields */
    bool keep_non_text_untouched;      /* Skip non-text UI targets (desktop, games, buttons) */

    /* Customizable global hotkeys */
    kh_hotkey_t hk_convert_word;       /* Default: Ctrl+Alt+Space (Pause also always works) */
    kh_hotkey_t hk_convert_selection;  /* Default: Ctrl+Alt+Enter (Shift+Pause also works) */
    kh_hotkey_t hk_convert_non_dict;   /* Default: Ctrl+Alt+N (smart selection convert) */
    kh_hotkey_t hk_add_selected_dict;  /* Default: Ctrl+Alt+D */
    kh_hotkey_t hk_undo_last;          /* Default: Ctrl+Alt+Z */
    kh_hotkey_t hk_pause_resume;       /* Default: Ctrl+Alt+P */

    /* GitHub Releases auto-updater (opt-in) */
    bool auto_check_updates;
    char github_repo[128];             /* e.g. "0xramin/khiyar" */

    bool close_to_tray;
    bool autostart;
    kh_ui_lang_t ui_lang;
    int theme_mode;     /* 0 = System, 1 = Light, 2 = Dark */
    int accent;         /* CUI accent index (0..7) */

    int excluded_app_count;
    char excluded_apps[KH_MAX_LIST_ITEMS][KH_MAX_ITEM_LEN];

    int exception_count;
    char exceptions[KH_MAX_LIST_ITEMS][KH_MAX_ITEM_LEN];
} kh_config_t;

typedef struct kh_history_entry {
    char from_text[128];
    char to_text[128];
    kh_lang_t from_lang;
    kh_lang_t to_lang;
    bool manual;
    uint64_t seq;
} kh_history_entry_t;

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_TYPES_H */

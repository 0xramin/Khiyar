#include "khiyar/config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int kh_strcasecmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a++);
        int cb = tolower((unsigned char)*b++);
        if (ca != cb) return ca - cb;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static void parse_hotkey_val(const char *v, kh_hotkey_t *hk) {
    unsigned int k = 0, m = 0;
    if (sscanf(v, "%u:%u", &k, &m) == 2) {
        hk->key = (kh_key_t)k;
        hk->mods = (uint32_t)m;
    }
}

void kh_config_set_defaults(kh_config_t *cfg) {
    static const char *const k_default_excluded[] = {
        "cmd.exe", "powershell.exe", "pwsh.exe", "WindowsTerminal.exe", "wt.exe",
        "Code.exe", "devenv.exe", "clion64.exe", "idea64.exe",
        "kitty", "alacritty", "wezterm", "gnome-terminal", "konsole", "xterm", "Terminal"
    };
    size_t i;
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->enabled = true;
    cfg->mode = KH_MODE_AUTO;
#if defined(_WIN32)
    cfg->layout_profile = KH_LAYOUT_ISIRI_9147;
#elif defined(__APPLE__)
    cfg->layout_profile = KH_LAYOUT_MACOS_FA;
#else
    cfg->layout_profile = KH_LAYOUT_ISIRI_9147;
#endif
    cfg->ambiguous_policy = KH_AMBIG_CONTEXTUAL;
    cfg->english_hold_key = KH_HOLD_RALT;
    cfg->persian_hold_key = KH_HOLD_NONE;
    cfg->capslock_mode = KH_CAPS_DEFAULT;
    cfg->shift_lang_switch = false;

    cfg->auto_zwnj = true;
    cfg->auto_switch_layout = true;
    cfg->normalize_arabic = true;
    cfg->convert_punctuation = true;
    cfg->convert_digits = false;
    cfg->format_amounts = false;
    cfg->stabilize_bidi = true;
    cfg->auto_paragraph_dir = false;
    cfg->word_form_recognition = true;
    cfg->correct_on_tab = true;
    cfg->protect_english_in_selection = true;
    cfg->ignore_technical = true;
    cfg->learn_from_undo = true;
    cfg->undo_on_backspace = false;
    cfg->undo_backspace_window_ms = 1200;

    cfg->protect_passwords = true;
    cfg->protect_payment_fields = true;
    cfg->keep_non_text_untouched = true;

    /* Default customizable hotkeys */
    cfg->hk_convert_word.key       = KH_KEY_SPACE;
    cfg->hk_convert_word.mods      = KH_MOD_CTRL | KH_MOD_ALT;
    cfg->hk_convert_selection.key  = KH_KEY_ENTER;
    cfg->hk_convert_selection.mods = KH_MOD_CTRL | KH_MOD_ALT;
    cfg->hk_convert_non_dict.key   = KH_KEY_N;
    cfg->hk_convert_non_dict.mods  = KH_MOD_CTRL | KH_MOD_ALT;
    cfg->hk_add_selected_dict.key  = KH_KEY_D;
    cfg->hk_add_selected_dict.mods = KH_MOD_CTRL | KH_MOD_ALT;
    cfg->hk_undo_last.key          = KH_KEY_Z;
    cfg->hk_undo_last.mods         = KH_MOD_CTRL | KH_MOD_ALT;
    cfg->hk_pause_resume.key       = KH_KEY_P;
    cfg->hk_pause_resume.mods      = KH_MOD_CTRL | KH_MOD_ALT;

    /* GitHub Releases updater (opt-in by default to keep app offline unless requested) */
    cfg->auto_check_updates = false;
    snprintf(cfg->github_repo, sizeof(cfg->github_repo), "0xramin/Khiyar");

    cfg->close_to_tray = true;
    cfg->autostart = false;
    cfg->ui_lang = KH_UI_FA;
    cfg->theme_mode = 0;
    cfg->accent = 3; /* Green (Khiyar) */

    for (i = 0; i < sizeof(k_default_excluded) / sizeof(k_default_excluded[0]); i++) {
        kh_config_add_excluded_app(cfg, k_default_excluded[i]);
    }
}

bool kh_config_is_app_excluded(const kh_config_t *cfg, const char *process_name) {
    int i;
    if (!cfg || !process_name || process_name[0] == '\0') return false;
    for (i = 0; i < cfg->excluded_app_count; i++) {
        if (kh_strcasecmp(cfg->excluded_apps[i], process_name) == 0) {
            return true;
        }
    }
    return false;
}

bool kh_config_add_excluded_app(kh_config_t *cfg, const char *process_name) {
    if (!cfg || !process_name || process_name[0] == '\0') return false;
    if (cfg->excluded_app_count >= KH_MAX_LIST_ITEMS) return false;
    if (kh_config_is_app_excluded(cfg, process_name)) return false;
    snprintf(cfg->excluded_apps[cfg->excluded_app_count], KH_MAX_ITEM_LEN, "%s", process_name);
    cfg->excluded_app_count++;
    return true;
}

bool kh_config_remove_excluded_app(kh_config_t *cfg, int index) {
    int i;
    if (!cfg || index < 0 || index >= cfg->excluded_app_count) return false;
    for (i = index; i + 1 < cfg->excluded_app_count; i++) {
        memcpy(cfg->excluded_apps[i], cfg->excluded_apps[i + 1], KH_MAX_ITEM_LEN);
    }
    cfg->excluded_app_count--;
    return true;
}

bool kh_config_add_exception(kh_config_t *cfg, const char *word) {
    int i;
    if (!cfg || !word || word[0] == '\0') return false;
    if (cfg->exception_count >= KH_MAX_LIST_ITEMS) return false;
    for (i = 0; i < cfg->exception_count; i++) {
        if (strcmp(cfg->exceptions[i], word) == 0) return false;
    }
    snprintf(cfg->exceptions[cfg->exception_count], KH_MAX_ITEM_LEN, "%s", word);
    cfg->exception_count++;
    return true;
}

bool kh_config_remove_exception(kh_config_t *cfg, int index) {
    int i;
    if (!cfg || index < 0 || index >= cfg->exception_count) return false;
    for (i = index; i + 1 < cfg->exception_count; i++) {
        memcpy(cfg->exceptions[i], cfg->exceptions[i + 1], KH_MAX_ITEM_LEN);
    }
    cfg->exception_count--;
    return true;
}

void kh_config_apply_exceptions_to_dict(const kh_config_t *cfg, kh_dict_t *dict) {
    int i;
    if (!cfg || !dict) return;
    kh_dict_clear_all_flag(dict, KH_WORD_IGNORE);
    for (i = 0; i < cfg->exception_count; i++) {
        kh_dict_add(dict, cfg->exceptions[i], KH_WORD_IGNORE, 0);
    }
}

bool kh_config_load(kh_config_t *cfg, const char *path) {
    FILE *fp;
    char line[256];
    bool cleared_apps = false;
    if (!cfg || !path) return false;

    fp = fopen(path, "rb");
    if (!fp) return false;

    while (fgets(line, (int)sizeof(line), fp)) {
        char *eq;
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        {
            const char *k = line;
            const char *v = eq + 1;
            int iv = atoi(v);
            if (strcmp(k, "enabled") == 0) cfg->enabled = (iv != 0);
            else if (strcmp(k, "mode") == 0) cfg->mode = (kh_mode_t)iv;
            else if (strcmp(k, "layout_profile") == 0) cfg->layout_profile = (kh_layout_profile_t)iv;
            else if (strcmp(k, "ambiguous_policy") == 0) cfg->ambiguous_policy = (kh_ambiguous_policy_t)iv;
            else if (strcmp(k, "english_hold_key") == 0) cfg->english_hold_key = (kh_hold_key_t)iv;
            else if (strcmp(k, "persian_hold_key") == 0) cfg->persian_hold_key = (kh_hold_key_t)iv;
            else if (strcmp(k, "capslock_mode") == 0) cfg->capslock_mode = (kh_capslock_mode_t)iv;
            else if (strcmp(k, "shift_lang_switch") == 0) cfg->shift_lang_switch = (iv != 0);
            else if (strcmp(k, "auto_zwnj") == 0) cfg->auto_zwnj = (iv != 0);
            else if (strcmp(k, "auto_switch_layout") == 0) cfg->auto_switch_layout = (iv != 0);
            else if (strcmp(k, "normalize_arabic") == 0) cfg->normalize_arabic = (iv != 0);
            else if (strcmp(k, "convert_punctuation") == 0) cfg->convert_punctuation = (iv != 0);
            else if (strcmp(k, "convert_digits") == 0) cfg->convert_digits = (iv != 0);
            else if (strcmp(k, "format_amounts") == 0) cfg->format_amounts = (iv != 0);
            else if (strcmp(k, "stabilize_bidi") == 0) cfg->stabilize_bidi = (iv != 0);
            else if (strcmp(k, "auto_paragraph_dir") == 0) cfg->auto_paragraph_dir = (iv != 0);
            else if (strcmp(k, "word_form_recognition") == 0) cfg->word_form_recognition = (iv != 0);
            else if (strcmp(k, "correct_on_tab") == 0) cfg->correct_on_tab = (iv != 0);
            else if (strcmp(k, "protect_english_in_selection") == 0) cfg->protect_english_in_selection = (iv != 0);
            else if (strcmp(k, "ignore_technical") == 0) cfg->ignore_technical = (iv != 0);
            else if (strcmp(k, "learn_from_undo") == 0) cfg->learn_from_undo = (iv != 0);
            else if (strcmp(k, "undo_on_backspace") == 0) cfg->undo_on_backspace = (iv != 0);
            else if (strcmp(k, "undo_backspace_window_ms") == 0) cfg->undo_backspace_window_ms = iv > 200 ? iv : 1200;
            else if (strcmp(k, "protect_passwords") == 0) cfg->protect_passwords = (iv != 0);
            else if (strcmp(k, "protect_payment_fields") == 0) cfg->protect_payment_fields = (iv != 0);
            else if (strcmp(k, "keep_non_text_untouched") == 0) cfg->keep_non_text_untouched = (iv != 0);
            else if (strcmp(k, "hk_convert_word") == 0) parse_hotkey_val(v, &cfg->hk_convert_word);
            else if (strcmp(k, "hk_convert_selection") == 0) parse_hotkey_val(v, &cfg->hk_convert_selection);
            else if (strcmp(k, "hk_convert_non_dict") == 0) parse_hotkey_val(v, &cfg->hk_convert_non_dict);
            else if (strcmp(k, "hk_add_selected_dict") == 0) parse_hotkey_val(v, &cfg->hk_add_selected_dict);
            else if (strcmp(k, "hk_undo_last") == 0) parse_hotkey_val(v, &cfg->hk_undo_last);
            else if (strcmp(k, "hk_pause_resume") == 0) parse_hotkey_val(v, &cfg->hk_pause_resume);
            else if (strcmp(k, "auto_check_updates") == 0) cfg->auto_check_updates = (iv != 0);
            else if (strcmp(k, "github_repo") == 0 && v[0] != '\0') snprintf(cfg->github_repo, sizeof(cfg->github_repo), "%s", v);
            else if (strcmp(k, "close_to_tray") == 0) cfg->close_to_tray = (iv != 0);
            else if (strcmp(k, "autostart") == 0) cfg->autostart = (iv != 0);
            else if (strcmp(k, "ui_lang") == 0) cfg->ui_lang = (kh_ui_lang_t)iv;
            else if (strcmp(k, "theme_mode") == 0) cfg->theme_mode = iv;
            else if (strcmp(k, "accent") == 0) cfg->accent = iv;
            else if (strcmp(k, "excluded_app") == 0) {
                if (!cleared_apps) { cfg->excluded_app_count = 0; cleared_apps = true; }
                kh_config_add_excluded_app(cfg, v);
            } else if (strcmp(k, "exception") == 0) {
                kh_config_add_exception(cfg, v);
            }
        }
    }
    fclose(fp);
    return true;
}

bool kh_config_save(const kh_config_t *cfg, const char *path) {
    FILE *fp;
    int i;
    if (!cfg || !path) return false;
    fp = fopen(path, "wb");
    if (!fp) return false;

    fprintf(fp, "# Khiyar Configuration v%s\n", KH_VERSION_STRING);
    fprintf(fp, "enabled=%d\n", cfg->enabled ? 1 : 0);
    fprintf(fp, "mode=%d\n", (int)cfg->mode);
    fprintf(fp, "layout_profile=%d\n", (int)cfg->layout_profile);
    fprintf(fp, "ambiguous_policy=%d\n", (int)cfg->ambiguous_policy);
    fprintf(fp, "english_hold_key=%d\n", (int)cfg->english_hold_key);
    fprintf(fp, "persian_hold_key=%d\n", (int)cfg->persian_hold_key);
    fprintf(fp, "capslock_mode=%d\n", (int)cfg->capslock_mode);
    fprintf(fp, "shift_lang_switch=%d\n", cfg->shift_lang_switch ? 1 : 0);
    fprintf(fp, "auto_zwnj=%d\n", cfg->auto_zwnj ? 1 : 0);
    fprintf(fp, "auto_switch_layout=%d\n", cfg->auto_switch_layout ? 1 : 0);
    fprintf(fp, "normalize_arabic=%d\n", cfg->normalize_arabic ? 1 : 0);
    fprintf(fp, "convert_punctuation=%d\n", cfg->convert_punctuation ? 1 : 0);
    fprintf(fp, "convert_digits=%d\n", cfg->convert_digits ? 1 : 0);
    fprintf(fp, "format_amounts=%d\n", cfg->format_amounts ? 1 : 0);
    fprintf(fp, "stabilize_bidi=%d\n", cfg->stabilize_bidi ? 1 : 0);
    fprintf(fp, "auto_paragraph_dir=%d\n", cfg->auto_paragraph_dir ? 1 : 0);
    fprintf(fp, "word_form_recognition=%d\n", cfg->word_form_recognition ? 1 : 0);
    fprintf(fp, "correct_on_tab=%d\n", cfg->correct_on_tab ? 1 : 0);
    fprintf(fp, "protect_english_in_selection=%d\n", cfg->protect_english_in_selection ? 1 : 0);
    fprintf(fp, "ignore_technical=%d\n", cfg->ignore_technical ? 1 : 0);
    fprintf(fp, "learn_from_undo=%d\n", cfg->learn_from_undo ? 1 : 0);
    fprintf(fp, "undo_on_backspace=%d\n", cfg->undo_on_backspace ? 1 : 0);
    fprintf(fp, "undo_backspace_window_ms=%d\n", cfg->undo_backspace_window_ms);
    fprintf(fp, "protect_passwords=%d\n", cfg->protect_passwords ? 1 : 0);
    fprintf(fp, "protect_payment_fields=%d\n", cfg->protect_payment_fields ? 1 : 0);
    fprintf(fp, "keep_non_text_untouched=%d\n", cfg->keep_non_text_untouched ? 1 : 0);
    fprintf(fp, "hk_convert_word=%u:%u\n", (unsigned)cfg->hk_convert_word.key, (unsigned)cfg->hk_convert_word.mods);
    fprintf(fp, "hk_convert_selection=%u:%u\n", (unsigned)cfg->hk_convert_selection.key, (unsigned)cfg->hk_convert_selection.mods);
    fprintf(fp, "hk_convert_non_dict=%u:%u\n", (unsigned)cfg->hk_convert_non_dict.key, (unsigned)cfg->hk_convert_non_dict.mods);
    fprintf(fp, "hk_add_selected_dict=%u:%u\n", (unsigned)cfg->hk_add_selected_dict.key, (unsigned)cfg->hk_add_selected_dict.mods);
    fprintf(fp, "hk_undo_last=%u:%u\n", (unsigned)cfg->hk_undo_last.key, (unsigned)cfg->hk_undo_last.mods);
    fprintf(fp, "hk_pause_resume=%u:%u\n", (unsigned)cfg->hk_pause_resume.key, (unsigned)cfg->hk_pause_resume.mods);
    fprintf(fp, "auto_check_updates=%d\n", cfg->auto_check_updates ? 1 : 0);
    fprintf(fp, "github_repo=%s\n", cfg->github_repo);
    fprintf(fp, "close_to_tray=%d\n", cfg->close_to_tray ? 1 : 0);
    fprintf(fp, "autostart=%d\n", cfg->autostart ? 1 : 0);
    fprintf(fp, "ui_lang=%d\n", (int)cfg->ui_lang);
    fprintf(fp, "theme_mode=%d\n", cfg->theme_mode);
    fprintf(fp, "accent=%d\n", cfg->accent);
    for (i = 0; i < cfg->excluded_app_count; i++) {
        fprintf(fp, "excluded_app=%s\n", cfg->excluded_apps[i]);
    }
    for (i = 0; i < cfg->exception_count; i++) {
        fprintf(fp, "exception=%s\n", cfg->exceptions[i]);
    }
    fclose(fp);
    return true;
}

bool kh_config_export_file(const kh_config_t *cfg, const char *path) {
    return kh_config_save(cfg, path);
}

bool kh_config_import_file(kh_config_t *cfg, const char *path) {
    if (!cfg || !path) return false;
    return kh_config_load(cfg, path);
}

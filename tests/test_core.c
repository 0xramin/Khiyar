#include "khiyar/config.h"
#include "khiyar/diagnostics.h"
#include "khiyar/dict.h"
#include "khiyar/engine.h"
#include "khiyar/font_manager.h"
#include "khiyar/keymap.h"
#include "khiyar/persian.h"
#include "khiyar/updater.h"
#include "khiyar/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_passed = 0;
static int g_failed = 0;

#define KH_ASSERT(cond, msg) do { \
    if (cond) { g_passed++; } \
    else { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_failed++; \
    } \
} while (0)

#define KH_ASSERT_STR_EQ(actual, expected, msg) do { \
    if (strcmp((actual), (expected)) == 0) { g_passed++; } \
    else { \
        fprintf(stderr, "FAIL [%s:%d]: %s (got '%s', expected '%s')\n", \
                __FILE__, __LINE__, (msg), (actual), (expected)); \
        g_failed++; \
    } \
} while (0)

static kh_action_t feed_ascii_word(kh_engine_t *eng, const char *s, kh_key_t boundary, uint32_t extra_mods) {
    kh_action_t act;
    size_t i;
    memset(&act, 0, sizeof(act));
    for (i = 0; s[i] != '\0'; i++) {
        bool shift = false;
        kh_key_t k = kh_keymap_from_en((uint32_t)(unsigned char)s[i], &shift);
        kh_key_event_t ev;
        ev.key = k;
        ev.mods = (shift ? KH_MOD_SHIFT : KH_MOD_NONE) | extra_mods;
        ev.codepoint = (uint32_t)(unsigned char)s[i];
        act = kh_engine_on_key(eng, ev);
    }
    if (boundary != KH_KEY_NONE) {
        kh_key_event_t ev;
        ev.key = boundary;
        ev.mods = extra_mods;
        ev.codepoint = (boundary == KH_KEY_SPACE) ? ' ' : '\n';
        act = kh_engine_on_key(eng, ev);
    }
    return act;
}

static void test_keymap(void) {
    char out[128];
    kh_keymap_en_to_fa_str(KH_LAYOUT_ISIRI_9147, "sghl", out, sizeof(out));
    KH_ASSERT_STR_EQ(out, "سلام", "sghl -> سلام");

    kh_keymap_en_to_fa_str(KH_LAYOUT_ISIRI_9147, "odhv", out, sizeof(out));
    KH_ASSERT_STR_EQ(out, "خیار", "odhv -> خیار");

    kh_keymap_en_to_fa_str(KH_LAYOUT_ISIRI_9147, "o,fd", out, sizeof(out));
    KH_ASSERT_STR_EQ(out, "خوبی", "o,fd -> خوبی");

    kh_keymap_fa_to_en_str(KH_LAYOUT_ISIRI_9147, "اثممخ", out, sizeof(out));
    KH_ASSERT_STR_EQ(out, "hello", "اثممخ -> hello");
}

static void test_zwnj_and_digits_amounts(void) {
    char out[256];
    bool ok;

    ok = kh_persian_try_join_zwnj("می", "روم", out, sizeof(out));
    KH_ASSERT(ok, "می + روم joins");
    KH_ASSERT_STR_EQ(out, "می\xE2\x80\x8Cروم", "می‌روم exact ZWNJ");

    ok = kh_persian_try_join_zwnj("کتاب", "ها", out, sizeof(out));
    KH_ASSERT(ok, "کتاب + ها joins");
    KH_ASSERT_STR_EQ(out, "کتاب\xE2\x80\x8Cها", "کتاب‌ها exact ZWNJ");

    ok = kh_persian_try_join_zwnj("به", "ها", out, sizeof(out));
    KH_ASSERT(!ok, "preposition به should not join with ها");

    /* Digit conversion */
    kh_persian_convert_digits("2026", out, sizeof(out), true);
    KH_ASSERT_STR_EQ(out, "۲۰۲۶", "ASCII -> Persian digits");
    kh_persian_convert_digits("۱۴۰۵", out, sizeof(out), false);
    KH_ASSERT_STR_EQ(out, "1405", "Persian -> ASCII digits");

    /* Amount formatting */
    ok = kh_persian_format_amount("1500000", out, sizeof(out), true, false);
    KH_ASSERT(ok, "1500000 formats as Persian amount");
    KH_ASSERT_STR_EQ(out, "۱\xD9\xAC۵۰۰\xD9\xAC۰۰۰", "۱٬۵۰۰٬۰۰۰");

    ok = kh_persian_format_amount("09123456789", out, sizeof(out), true, true);
    KH_ASSERT(!ok, "phone number starting with 0 is skipped");

    ok = kh_persian_format_amount("1404", out, sizeof(out), true, false);
    KH_ASSERT(!ok, "4-digit year 1404 is skipped without currency");

    ok = kh_persian_format_amount("5000", out, sizeof(out), true, true);
    KH_ASSERT(ok, "4-digit amount forced by currency word formats");
    KH_ASSERT_STR_EQ(out, "۵\xD9\xAC۰۰۰", "۵٬۰۰۰");

    /* Full sentence with ZWNJ + digits + amounts */
    kh_persian_format_sentence_ex("قیمت 1500000 تومان و 5000 ریال برای کتاب ها",
                                  out, sizeof(out), true, true, false, true, true);
    KH_ASSERT_STR_EQ(out, "قیمت ۱\xD9\xAC۵۰۰\xD9\xAC۰۰۰ تومان و ۵\xD9\xAC۰۰۰ ریال برای کتاب\xE2\x80\x8Cها",
                     "full Persian sentence formatting");
}

static void test_contextual_ambiguity(void) {
    kh_dict_t dict;
    kh_config_t cfg;
    kh_engine_t eng;
    kh_lang_t target = KH_LANG_UNKNOWN;
    bool changed;

    KH_ASSERT(kh_dict_init(&dict, 1024), "dict init");
    kh_dict_load_builtin_seed(&dict);
    kh_dict_add(&dict, "یخ", KH_WORD_FA, 200);
    kh_dict_add(&dict, "do", KH_WORD_EN, 150);

    kh_config_set_defaults(&cfg);
    cfg.ambiguous_policy = KH_AMBIG_CONTEXTUAL;
    kh_engine_init(&eng, &dict, &cfg);

    /* Without context, ambiguous "do"/"یخ" stays in current language. */
    changed = kh_engine_decide_word(&eng, "do", "یخ", KH_LANG_EN, &target);
    KH_ASSERT(!changed, "ambiguous word without context stays EN");

    /* With Persian sentence context, typing "do" on EN layout resolves to Persian "یخ"! */
    kh_engine_push_context_lang(&eng, KH_LANG_FA);
    kh_engine_push_context_lang(&eng, KH_LANG_FA);
    changed = kh_engine_decide_word(&eng, "do", "یخ", KH_LANG_EN, &target);
    KH_ASSERT(changed && target == KH_LANG_FA, "ambiguous 'do' resolves to FA in Persian sentence");

    /* With KH_AMBIG_PREFER_CURRENT, stays unchanged even with context. */
    eng.config.ambiguous_policy = KH_AMBIG_PREFER_CURRENT;
    changed = kh_engine_decide_word(&eng, "do", "یخ", KH_LANG_EN, &target);
    KH_ASSERT(!changed, "PREFER_CURRENT keeps EN");

    kh_dict_free(&dict);
}

static void test_hold_key_capslock_para_dir(void) {
    kh_dict_t dict;
    kh_config_t cfg;
    kh_engine_t eng;
    kh_action_t act;
    kh_key_event_t ev;

    KH_ASSERT(kh_dict_init(&dict, 1024), "dict init");
    kh_dict_load_builtin_seed(&dict);
    kh_config_set_defaults(&cfg);
    cfg.auto_paragraph_dir = true;
    cfg.english_hold_key = KH_HOLD_RALT;
    kh_engine_init(&eng, &dict, &cfg);

    /* 1. Paragraph direction hint at paragraph start. */
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    act = feed_ascii_word(&eng, "sghl", KH_KEY_SPACE, KH_MOD_NONE);
    KH_ASSERT(act.kind == KH_ACTION_REPLACE && act.paragraph_dir == KH_PARA_RTL,
              "first word switching to FA requests RTL paragraph direction");

    /* 2. Hold-Key emits English letter directly while on Persian layout without changing layout. */
    kh_engine_set_active_lang(&eng, KH_LANG_FA);
    ev.key = KH_KEY_A;
    ev.mods = KH_MOD_HOLD_EN | KH_MOD_SHIFT;
    ev.codepoint = 0;
    act = kh_engine_on_key(&eng, ev);
    KH_ASSERT(act.kind == KH_ACTION_INSERT_CHAR && act.swallow_trigger, "Hold-Key emits INSERT_CHAR");
    KH_ASSERT_STR_EQ(act.replacement, "A", "Hold-Key Shift+A -> 'A'");
    KH_ASSERT(eng.active_lang == KH_LANG_FA, "Hold-Key keeps persistent FA layout");

    /* 3. Smart CapsLock: ALL-CAPS acronym protection in default mode. */
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    act = feed_ascii_word(&eng, "SGHL", KH_KEY_SPACE, KH_MOD_NONE);
    KH_ASSERT(act.kind == KH_ACTION_NONE, "ALL-CAPS English acronym SGHL is protected");

    /* 4. Smart CapsLock: Switch Language mode toggles FA <-> EN. */
    eng.config.capslock_mode = KH_CAPS_SWITCH_LANG;
    kh_engine_reset(&eng);
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    ev.key = KH_KEY_CAPSLOCK;
    ev.mods = KH_MOD_NONE;
    ev.codepoint = 0;
    act = kh_engine_on_key(&eng, ev);
    KH_ASSERT(act.kind == KH_ACTION_SWITCH_LANG && act.to_lang == KH_LANG_FA && act.swallow_trigger,
              "CapsLock switch mode toggles EN -> FA");
    KH_ASSERT(act.paragraph_dir == KH_PARA_RTL, "CapsLock toggle at paragraph start sets RTL");

    kh_dict_free(&dict);
}

static void test_selection_convert_and_config(void) {
    kh_dict_t dict;
    kh_config_t a, b;
    kh_engine_t eng;
    kh_lang_t target = KH_LANG_UNKNOWN;
    char out[512];
    const char *path = "khiyar_test_cfg.ini";

    KH_ASSERT(kh_dict_init(&dict, 1024), "dict init");
    kh_dict_load_builtin_seed(&dict);
    kh_config_set_defaults(&a);
    a.convert_digits = true;
    a.format_amounts = true;
    a.ambiguous_policy = KH_AMBIG_PREFER_FA;
    a.capslock_mode = KH_CAPS_SWITCH_LANG;
    a.english_hold_key = KH_HOLD_RCTRL;
    a.auto_paragraph_dir = true;
    kh_config_add_exception(&a, "myword");
    kh_engine_init(&eng, &dict, &a);

    /* Multi-line selection convert EN -> FA */
    KH_ASSERT(kh_engine_convert_selection(&eng, "sghl o,fd?\nld v,l", out, sizeof(out), &target),
              "selection convert EN -> FA succeeds");
    KH_ASSERT(target == KH_LANG_FA, "selection target FA");
    KH_ASSERT_STR_EQ(out, "سلام خوبی؟\nمی\xE2\x80\x8Cروم", "multi-line selection with ZWNJ + punct");

    /* Selection convert FA -> EN */
    KH_ASSERT(kh_engine_convert_selection(&eng, "اثممخ صخقمي", out, sizeof(out), &target),
              "selection convert FA -> EN succeeds");
    KH_ASSERT(target == KH_LANG_EN, "selection target EN");
    KH_ASSERT_STR_EQ(out, "hello world", "FA selection -> hello world");

    /* Config Export / Import roundtrip */
    KH_ASSERT(kh_config_export_file(&a, path), "config export");
    kh_config_set_defaults(&b);
    KH_ASSERT(kh_config_import_file(&b, path), "config import");
    KH_ASSERT(b.convert_digits == true, "imported convert_digits");
    KH_ASSERT(b.ambiguous_policy == KH_AMBIG_PREFER_FA, "imported ambiguous_policy");
    KH_ASSERT(b.capslock_mode == KH_CAPS_SWITCH_LANG, "imported capslock_mode");
    KH_ASSERT(b.english_hold_key == KH_HOLD_RCTRL, "imported english_hold_key");
    KH_ASSERT(b.auto_paragraph_dir == true, "imported auto_paragraph_dir");
    KH_ASSERT(b.exception_count == 1 && strcmp(b.exceptions[0], "myword") == 0, "imported exception");
    remove(path);

    kh_dict_free(&dict);
}

static void test_engine_undo_and_tech(void) {
    kh_dict_t dict;
    kh_config_t cfg;
    kh_engine_t eng;
    kh_action_t act;

    KH_ASSERT(kh_dict_init(&dict, 1024), "dict init");
    kh_dict_load_builtin_seed(&dict);
    kh_config_set_defaults(&cfg);
    kh_engine_init(&eng, &dict, &cfg);

    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    act = feed_ascii_word(&eng, "sghl", KH_KEY_SPACE, KH_MOD_NONE);
    KH_ASSERT(act.kind == KH_ACTION_REPLACE, "sghl triggers replace");
    KH_ASSERT_STR_EQ(act.replacement, "سلام ", "sghl -> سلام ");

    act = kh_engine_undo_last(&eng, true);
    KH_ASSERT(act.kind == KH_ACTION_REPLACE, "undo returns replace");
    KH_ASSERT_STR_EQ(act.replacement, "sghl ", "undo restores sghl");

    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    act = feed_ascii_word(&eng, "sghl", KH_KEY_SPACE, KH_MOD_NONE);
    KH_ASSERT(act.kind == KH_ACTION_NONE, "learned exception sghl ignored");

    act = feed_ascii_word(&eng, "git", KH_KEY_SPACE, KH_MOD_NONE);
    KH_ASSERT(act.kind == KH_ACTION_NONE, "git protected");

    /* Short tech acronyms must stay English even if mapped Persian keys exist in fa_freq */
    kh_dict_add(&dict, "عه", KH_WORD_FA, 7066);
    kh_dict_add(&dict, "تس", KH_WORD_FA, 5000);
    kh_dict_add(&dict, "ایی", KH_WORD_FA, 6000);
    kh_dict_add(&dict, "سقز", KH_WORD_FA, 8000);
    kh_dict_add(&dict, "زبل", KH_WORD_FA, 9000);
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    KH_ASSERT(feed_ascii_word(&eng, "ui", KH_KEY_SPACE, KH_MOD_NONE).kind == KH_ACTION_NONE, "ui protected from عه");
    KH_ASSERT(feed_ascii_word(&eng, "js", KH_KEY_SPACE, KH_MOD_NONE).kind == KH_ACTION_NONE, "js protected from تس");
    KH_ASSERT(feed_ascii_word(&eng, "hdd", KH_KEY_SPACE, KH_MOD_NONE).kind == KH_ACTION_NONE, "hdd protected from ایی");
    KH_ASSERT(feed_ascii_word(&eng, "src", KH_KEY_SPACE, KH_MOD_NONE).kind == KH_ACTION_NONE, "src protected from سقز");
    KH_ASSERT(feed_ascii_word(&eng, "cfg", KH_KEY_SPACE, KH_MOD_NONE).kind == KH_ACTION_NONE, "cfg protected from زبل");

    kh_dict_free(&dict);
}

static void test_v03_bidi_morph_tab_hold_shift_undo(void) {
    kh_dict_t dict;
    kh_config_t cfg;
    kh_engine_t eng;
    kh_action_t act;
    kh_key_event_t ev;
    kh_dict_info_t info;
    char out[512];
    kh_lang_t target = KH_LANG_UNKNOWN;

    KH_ASSERT(kh_dict_init(&dict, 1024), "v03 dict init");
    kh_dict_load_builtin_seed(&dict);
    kh_config_set_defaults(&cfg);
    cfg.undo_on_backspace = true;
    cfg.undo_backspace_window_ms = 1200;
    cfg.shift_lang_switch = true;
    cfg.persian_hold_key = KH_HOLD_LALT;
    cfg.correct_on_tab = true;
    kh_engine_init(&eng, &dict, &cfg);

    /* 1. BiDi stabilization wraps embedded Latin in LRI..PDI */
    kh_persian_stabilize_bidi("من با git کار می‌کنم", out, sizeof(out));
    KH_ASSERT_STR_EQ(out, "من با \xE2\x81\xA6git\xE2\x81\xA9 کار می‌کنم", "BiDi isolates git in Persian sentence");

    /* 2. Morphological Persian word recognition (کتابم، کتابشان، زیباترین) */
    KH_ASSERT(kh_dict_lookup_fa_morph(&dict, "کتابم", &info), "morph recognizes کتابم from کتاب");
    KH_ASSERT(kh_dict_lookup_fa_morph(&dict, "کتابشان", &info), "morph recognizes کتابشان from کتاب");
    KH_ASSERT(kh_dict_lookup_fa_morph(&dict, "زیباترین", &info), "morph recognizes زیباترین from زیبا");

    /* 3. Tab as word boundary converts mistyped word without erasing Tab */
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    act = feed_ascii_word(&eng, "odhv", KH_KEY_TAB, KH_MOD_NONE);
    KH_ASSERT(act.kind == KH_ACTION_REPLACE && act.backspace_count == 4, "Tab boundary converts odhv (4 backspaces)");
    KH_ASSERT_STR_EQ(act.replacement, "خیار", "Tab boundary replacement has no trailing space");

    /* 4. Backspace Undo within 1200ms window */
    kh_engine_reset(&eng);
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    {
        size_t i;
        const char *w = "sghl";
        for (i = 0; w[i]; i++) {
            bool sh = false;
            ev.key = kh_keymap_from_en((uint32_t)(unsigned char)w[i], &sh);
            ev.mods = KH_MOD_NONE;
            ev.codepoint = 0;
            kh_engine_on_key_at(&eng, ev, 1000 + i * 50);
        }
        ev.key = KH_KEY_SPACE; ev.mods = KH_MOD_NONE; ev.codepoint = ' ';
        act = kh_engine_on_key_at(&eng, ev, 1300);
        KH_ASSERT(act.kind == KH_ACTION_REPLACE, "sghl converts at t=1300");

        ev.key = KH_KEY_BACKSPACE; ev.mods = KH_MOD_NONE; ev.codepoint = 0;
        act = kh_engine_on_key_at(&eng, ev, 1900); /* 600ms later <= 1200ms */
        KH_ASSERT(act.kind == KH_ACTION_REPLACE && act.swallow_trigger, "Quick Backspace undoes auto-fix");
        KH_ASSERT_STR_EQ(act.replacement, "sghl ", "Quick Backspace restores original sghl ");
    }

    /* 5. Temporary Persian Hold-Key while on English layout */
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    ev.key = KH_KEY_S; ev.mods = KH_MOD_HOLD_FA; ev.codepoint = 0;
    act = kh_engine_on_key(&eng, ev);
    KH_ASSERT(act.kind == KH_ACTION_INSERT_CHAR && act.swallow_trigger, "Persian Hold-Key emits INSERT_CHAR");
    KH_ASSERT_STR_EQ(act.replacement, "س", "Persian Hold-Key 's' -> 'س'");
    KH_ASSERT(eng.active_lang == KH_LANG_EN, "Persian Hold-Key keeps persistent EN layout");

    /* 6. Shift Left/Right tap language switch */
    kh_engine_set_active_lang(&eng, KH_LANG_EN);
    act = kh_engine_on_shift_tap(&eng, true);
    KH_ASSERT(act.kind == KH_ACTION_SWITCH_LANG && act.to_lang == KH_LANG_FA, "Right Shift tap -> FA");
    act = kh_engine_on_shift_tap(&eng, false);
    KH_ASSERT(act.kind == KH_ACTION_SWITCH_LANG && act.to_lang == KH_LANG_EN, "Left Shift tap -> EN");

    /* 7. Smart Selection Convert keeps valid English word 'git' intact while converting surrounding Persian */
    kh_dict_clear_flag(&dict, "sghl", KH_WORD_IGNORE);
    eng.config.stabilize_bidi = false;
    KH_ASSERT(kh_engine_convert_selection_smart(&eng, "sghl git odhv", true, out, sizeof(out), &target),
              "smart selection convert succeeds");
    KH_ASSERT_STR_EQ(out, "سلام git خیار", "smart selection preserves valid English 'git'");

    /* 8. Hotkey formatting & matching */
    KH_ASSERT(kh_hotkey_matches(cfg.hk_pause_resume, KH_KEY_P, KH_MOD_CTRL | KH_MOD_ALT), "Pause hotkey matches");
    kh_hotkey_format(cfg.hk_convert_word, out, sizeof(out));
    KH_ASSERT_STR_EQ(out, "Ctrl+Alt+Space", "Hotkey formats as Ctrl+Alt+Space");

    kh_dict_free(&dict);
}

static void test_v03_github_updater_fonts_diagnostics(void) {
    kh_update_info_t info;
    const char *sample_json =
        "{\"tag_name\":\"v0.4.0\",\"html_url\":\"https://github.com/0xramin/khiyar/releases/tag/v0.4.0\","
        "\"body\":\"New features\","
        "\"assets\":[{\"browser_download_url\":\"https://github.com/0xramin/khiyar/releases/download/v0.4.0/khiyar-win-x64.exe\"}]}";
    kh_browser_target_t t;
    char err[128];
    FILE *fp;

    /* Semver comparison */
    KH_ASSERT(kh_semver_compare("0.3.0", "v0.4.0") < 0, "0.3.0 < v0.4.0");
    KH_ASSERT(kh_semver_compare("0.3.0", "v0.3.0") == 0, "0.3.0 == v0.3.0");
    KH_ASSERT(kh_semver_compare("0.3.0-beta.1", "0.3.0") < 0, "prerelease < final");

    /* GitHub Releases JSON parsing */
    KH_ASSERT(kh_updater_parse_github_json(sample_json, "0.3.0", &info), "parse GitHub release JSON");
    KH_ASSERT(info.status == KH_UPDATE_AVAILABLE, "update available for 0.3.0 -> 0.4.0");
    KH_ASSERT_STR_EQ(info.latest_version, "0.4.0", "parsed latest version 0.4.0");
    KH_ASSERT(strstr(info.download_url, "khiyar-win-x64.exe") != NULL, "matched platform download asset");

    /* Browser Font Manager apply + backup + restore on a temp Chromium Preferences file */
    fp = fopen("khiyar_test_prefs.json", "wb");
    KH_ASSERT(fp != NULL, "create temp prefs");
    if (fp) {
        fputs("{\"profile\":{\"name\":\"Default\"}}", fp);
        fclose(fp);
    }
    memset(&t, 0, sizeof(t));
    t.kind = KH_BROWSER_CHROME;
    snprintf(t.id, sizeof(t.id), "chrome_test");
    snprintf(t.display_name, sizeof(t.display_name), "Test Chrome");
    snprintf(t.config_file, sizeof(t.config_file), "khiyar_test_prefs.json");
    snprintf(t.backup_file, sizeof(t.backup_file), "khiyar_test_prefs.bak");
    KH_ASSERT(kh_fonts_apply_browser(&t, "Vazirmatn", err, sizeof(err)), "apply Chromium font");
    KH_ASSERT(t.has_backup, "backup created before patching");
    KH_ASSERT(kh_fonts_restore_browser(&t, err, sizeof(err)), "restore Chromium font backup");
    remove("khiyar_test_prefs.json");
    remove("khiyar_test_prefs.bak");

    /* Diagnostics export */
    kh_diag_init(".");
    kh_diag_log(KH_DIAG_INFO, "test", "diagnostic test entry");
    KH_ASSERT(kh_diag_export_report("khiyar_test_diag.txt", "TestBackend", 100, 50), "export diagnostics report");
    remove("khiyar_test_diag.txt");
    kh_diag_shutdown();
}

int main(void) {
    test_keymap();
    test_zwnj_and_digits_amounts();
    test_contextual_ambiguity();
    test_hold_key_capslock_para_dir();
    test_selection_convert_and_config();
    test_engine_undo_and_tech();
    test_v03_bidi_morph_tab_hold_shift_undo();
    test_v03_github_updater_fonts_diagnostics();
    printf("Khiyar C99 core tests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}

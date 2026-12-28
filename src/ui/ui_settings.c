#include "app_state.h"

#include <stdio.h>

static void setting_label(cui_ctx *ui, const char *title, const char *desc) {
    cui_column(ui, .width = CUI_FILL, .min_width = 200, .max_width = 320, .gap = 3) {
        cui_label(ui, title);
        if (desc) cui_text(ui, desc, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
    }
}

void kh_ui_draw_settings(cui_ctx *ui, kh_app_state_t *s) {
    int mode_idx = (int)s->cfg.mode;
    int layout_idx = (int)s->cfg.layout_profile;
    int ambig_idx = (int)s->cfg.ambiguous_policy;
    int hold_en_idx = (int)s->cfg.english_hold_key;
    int hold_fa_idx = (int)s->cfg.persian_hold_key;
    int caps_idx = (int)s->cfg.capslock_mode;
    float undo_ms = (float)s->cfg.undo_backspace_window_ms;

    cui_choice mode_choices[2] = {
        {
            kh_tr(s, "خودکار + دستی", "Auto + Manual"),
            kh_tr(s, "کلمات اشتباه‌تایپ‌شده را بلافاصله بعد از Space، Enter یا Tab اصلاح می‌کند.",
                  "Fixes mistyped words automatically on Space, Enter, or Tab."),
            CUI_ICON_SPARKLES,
            kh_tr(s, "پیشنهادی", "Recommended")
        },
        {
            kh_tr(s, "فقط دستی", "Manual Only"),
            kh_tr(s, "هیچ تبدیل خودکاری انجام نمی‌شود؛ فقط با شورتکات دستی کلمه یا متن انتخابی را تبدیل می‌کند.",
                  "Zero automatic changes; converts only when you press a manual hotkey."),
            CUI_ICON_KEYBOARD,
            NULL
        }
    };

    cui_choice layout_choices[3] = {
        {
            kh_tr(s, "فارسی استاندارد", "ISIRI 9147"),
            kh_tr(s, "استاندارد ایران (ویندوز ۱۰/۱۱ و لینوکس)", "Iranian standard (Windows 10/11 & Linux)"),
            CUI_ICON_GLOBE,
            kh_tr(s, "استاندارد", "Standard")
        },
        {
            kh_tr(s, "فارسی قدیمی ویندوز", "Windows Legacy"),
            kh_tr(s, "چیدمان قدیمی ویندوز با جای سنتی «پ» و «ژ»", "Legacy Windows layout positions"),
            CUI_ICON_MONITOR,
            NULL
        },
        {
            kh_tr(s, "فارسی macOS", "macOS Persian"),
            kh_tr(s, "منطبق با چیدمان بومی کیبورد فارسی مک", "Native Apple macOS Persian layout"),
            CUI_ICON_COMMAND,
            NULL
        }
    };

    const char *ambig_fa[] = { "هوشمند (بر اساس بافت جمله)", "بدون تغییر (حفظ زبان فعلی)", "ترجیح فارسی", "ترجیح انگلیسی" };
    const char *ambig_en[] = { "Contextual (Sentence History)", "Keep Current Layout", "Prefer Persian", "Prefer English" };
    const char *hold_fa[]  = { "غیرفعال", "Right Alt", "Right Shift", "Right Ctrl", "Left Alt" };
    const char *hold_en[]  = { "Disabled", "Right Alt", "Right Shift", "Right Ctrl", "Left Alt" };
    const char *caps_fa[]  = { "پیش‌فرض + حفظ مخفف‌ها (API)", "تغییر زبان (فارسی ↔ انگلیسی)", "تایپ موقت انگلیسی با CapsLock" };
    const char *caps_en[]  = { "Default + Protect Acronyms (API)", "Toggle Persian <-> English", "Force English While Active" };

    /* 1. Visual Radio Cards for Mode & Persian Keyboard Layout */
    cui_card(ui, .gap = 16) {
        cui_column(ui, .gap = 8, .width = CUI_FILL) {
            cui_label(ui, kh_tr(s, "حالت عملکرد موتور", "Correction Mode"));
            if (cui_radio_cards(ui, "kh_mode_cards", mode_choices, 2, &mode_idx, .columns = 2)) {
                s->cfg.mode = (kh_mode_t)mode_idx;
                s->dirty = true;
            }
        }
        cui_separator(ui);
        cui_column(ui, .gap = 8, .width = CUI_FILL) {
            cui_label(ui, kh_tr(s, "پروفایل چیدمان کیبورد فارسی", "Persian Keyboard Layout Profile"));
            if (cui_radio_cards(ui, "kh_layout_cards", layout_choices, 3, &layout_idx, .columns = 3)) {
                s->cfg.layout_profile = (kh_layout_profile_t)layout_idx;
                s->dirty = true;
            }
        }
    }

    /* 2. Expandable Group: Persian Writing, ZWNJ, BiDi & Amounts */
    cui_expandable_card(ui, kh_tr(s, "نگارش فارسی، نیم‌فاصله، BiDi و مبالغ", "Persian Typography, ZWNJ, BiDi & Amounts"),
                        &s->card_persian_open,
                        .icon = CUI_ICON_SPARKLES,
                        .description = kh_tr(s, "نیم‌فاصلهٔ خودکار، ایزوله‌سازی متن دوزبانه، صرف کلمات، ارقام و مبالغ.",
                                             "Automatic half-space, mixed-direction isolation, morphology, digits, and amounts."),
                        .badge = kh_tr(s, "فارسی", "Persian"),
                        .badge_tone = CUI_TONE_ACCENT) {
        cui_column(ui, .gap = 12, .width = CUI_FILL) {
            if (cui_switch(ui, kh_tr(s, "نیم‌فاصلهٔ خودکار (ZWNJ)", "Automatic ZWNJ (Half-space)"),
                           &s->cfg.auto_zwnj,
                           .description = kh_tr(s, "تبدیل «می روم» به «می‌روم» و «کتاب ها» به «کتاب‌ها».",
                                                "Joins Persian prefixes/suffixes (می‌روم, کتاب‌ها) automatically."))) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "تثبیت جهت متن دوزبانه (BiDi Isolate)", "Stabilize Mixed Persian+English Text (BiDi)"),
                           &s->cfg.stabilize_bidi,
                           .description = kh_tr(s, "کلمات انگلیسی وسط متن فارسی را با LRI/PDI ایزوله می‌کند.",
                                                "Wraps embedded Latin runs with Unicode LRI/PDI."))) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "تشخیص اشکال صرفی کلمات فارسی", "Persian Morphological Word Recognition"),
                           &s->cfg.word_form_recognition,
                           .description = kh_tr(s, "شناختن خودکار پسوند/پیشوندهای کلمات (مثل کتابم، کتابش، زیباترین).",
                                                "Recognizes inflected Persian forms from dictionary stems."))) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "تبدیل ارقام به فارسی (0-9 ← ۰-۹)", "Convert Digits to Persian (0-9 -> ۰-۹)"),
                           &s->cfg.convert_digits)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "قالب‌بندی مبالغ با جداکننده هزارگان", "Format Persian Amounts (1500000 -> ۱٬۵۰۰٬۰۰۰)"),
                           &s->cfg.format_amounts)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "تبدیل علائم نگارشی (? ← ؟)", "Convert Punctuation (? -> ؟)"),
                           &s->cfg.convert_punctuation)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "اصلاح خودکار جهت پاراگراف (RTL/LTR)", "Auto Paragraph Direction (RTL/LTR)"),
                           &s->cfg.auto_paragraph_dir)) s->dirty = true;
        }
    }

    /* 3. Expandable Group: Context, Hold-Keys & CapsLock */
    cui_expandable_card(ui, kh_tr(s, "بافت جمله، کلیدهای کمکی و CapsLock", "Context, Hold-Keys & CapsLock"),
                        &s->card_context_open,
                        .icon = CUI_ICON_KEYBOARD,
                        .description = kh_tr(s, "حل کلمات مبهم، تایپ موقت انگلیسی/فارسی با نگه‌داشتن کلید، Shift و CapsLock.",
                                             "Ambiguous words, temporary English/Persian hold keys, Shift tap, and CapsLock."),
                        .badge = kh_tr(s, "کیبورد", "Input"),
                        .badge_tone = CUI_TONE_INFO) {
        cui_column(ui, .gap = 14, .width = CUI_FILL) {
            cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 16, .wrap = true, .width = CUI_FILL) {
                setting_label(ui, kh_tr(s, "سیاست کلمات مبهم دوزبانه", "Ambiguous Words Policy"),
                              kh_tr(s, "وقتی کلمه‌ای هم فارسی و هم انگلیسی معتبر است.", "When keys match valid words in both languages."));
                if (cui_select(ui, "ambig", s->cfg.ui_lang == KH_UI_FA ? ambig_fa : ambig_en, 4, &ambig_idx, .width = CUI_PX(240))) {
                    s->cfg.ambiguous_policy = (kh_ambiguous_policy_t)ambig_idx;
                    s->dirty = true;
                }
            }
            cui_separator(ui);
            cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 16, .wrap = true, .width = CUI_FILL) {
                setting_label(ui, kh_tr(s, "کلید نگه‌داشتن برای انگلیسی موقت", "Temporary English Hold-Key"),
                              kh_tr(s, "حین تایپ فارسی با نگه داشتن این کلید مستقیم انگلیسی بنویس.", "Hold in Persian mode to type English."));
                if (cui_select(ui, "hold_en", s->cfg.ui_lang == KH_UI_FA ? hold_fa : hold_en, 5, &hold_en_idx, .width = CUI_PX(180))) {
                    s->cfg.english_hold_key = (kh_hold_key_t)hold_en_idx;
                    s->dirty = true;
                }
            }
            cui_separator(ui);
            cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 16, .wrap = true, .width = CUI_FILL) {
                setting_label(ui, kh_tr(s, "کلید نگه‌داشتن برای فارسی موقت", "Temporary Persian Hold-Key"),
                              kh_tr(s, "حین تایپ انگلیسی با نگه داشتن این کلید مستقیم فارسی بنویس.", "Hold in English mode to type Persian."));
                if (cui_select(ui, "hold_fa", s->cfg.ui_lang == KH_UI_FA ? hold_fa : hold_en, 5, &hold_fa_idx, .width = CUI_PX(180))) {
                    s->cfg.persian_hold_key = (kh_hold_key_t)hold_fa_idx;
                    s->dirty = true;
                }
            }
            cui_separator(ui);
            cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 16, .wrap = true, .width = CUI_FILL) {
                setting_label(ui, kh_tr(s, "مدیریت هوشمند CapsLock", "Smart CapsLock Behavior"),
                              kh_tr(s, "حفظ مخفف‌ها (API)، تغییر زبان یا اجبار به انگلیسی.", "Protect acronyms, toggle language, or force English."));
                if (cui_select(ui, "capslock", s->cfg.ui_lang == KH_UI_FA ? caps_fa : caps_en, 3, &caps_idx, .width = CUI_PX(240))) {
                    s->cfg.capslock_mode = (kh_capslock_mode_t)caps_idx;
                    s->dirty = true;
                }
            }
            cui_separator(ui);
            if (cui_switch(ui, kh_tr(s, "سوییچ زبان با ضربهٔ Shift چپ (EN) و راست (FA)", "Left/Right Shift Tap Language Switch"),
                           &s->cfg.shift_lang_switch)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "تبدیل خودکار روی کلید Tab", "Correct Word on Tab Key"),
                           &s->cfg.correct_on_tab)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "تغییر خودکار زبان کیبورد سیستم", "Auto-switch System Keyboard Layout"),
                           &s->cfg.auto_switch_layout)) s->dirty = true;
        }
    }

    /* 4. Expandable Group: Undo, Learning & Code Protection */
    cui_expandable_card(ui, kh_tr(s, "یادگیری، بازگشت فوری و محافظت کدنویسی", "Learning, Quick Undo & Code Protection"),
                        &s->card_learning_open,
                        .icon = CUI_ICON_ROTATE_CCW,
                        .description = kh_tr(s, "بازگردانی با Backspace یا Ctrl+Z و محافظت از کلمات فنی.",
                                             "Backspace undo window, Ctrl+Z exception learning, and technical terms."),
                        .badge_tone = CUI_TONE_VIOLET) {
        cui_column(ui, .gap = 12, .width = CUI_FILL) {
            if (cui_switch(ui, kh_tr(s, "برگرداندن تبدیل با Backspace فوری", "Undo Last Auto-Fix on Quick Backspace"),
                           &s->cfg.undo_on_backspace)) s->dirty = true;
            cui_disabled_scope(ui, !s->cfg.undo_on_backspace) {
                if (cui_slider(ui, kh_tr(s, "پنجرهٔ زمانی Backspace Undo (میلی‌ثانیه)", "Backspace Undo Window (ms)"),
                               &undo_ms, 400.0f, 3000.0f, .step = 100.0f, .show_value = true, .format = "%.0f ms")) {
                    s->cfg.undo_backspace_window_ms = (int)undo_ms;
                    s->dirty = true;
                }
            }
            if (cui_switch(ui, kh_tr(s, "یادگیری استثنا با Ctrl+Z", "Learn Exception on Ctrl+Z"),
                           &s->cfg.learn_from_undo)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "محافظت از کلمات فنی و کدنویسی (git, cmake, URL)", "Protect Technical & Code Terms"),
                           &s->cfg.ignore_technical)) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "حفظ کلمات انگلیسی معتبر در تبدیل کل متن", "Protect Valid English Words in Selection Convert"),
                           &s->cfg.protect_english_in_selection)) s->dirty = true;
        }
    }

    /* 5. Expandable Group: Privacy & Environment Guards */
    cui_expandable_card(ui, kh_tr(s, "محافظت‌های محیطی و حریم خصوصی", "Environment & Privacy Guards"),
                        &s->card_guards_open,
                        .icon = CUI_ICON_SHIELD,
                        .description = kh_tr(s, "خاموش ماندن خودکار روی رمز عبور، فرم‌های پرداخت بانکی و محیط‌های غیرمتنی.",
                                             "Automatically pauses on password fields, payment cards, and non-text UI."),
                        .badge = kh_tr(s, "ایمن", "Safe"),
                        .badge_tone = CUI_TONE_SUCCESS) {
        cui_column(ui, .gap = 12, .width = CUI_FILL) {
            if (cui_switch(ui, kh_tr(s, "محافظت از فیلدهای رمز عبور (Password Guard)", "Protect Password Fields"),
                           &s->cfg.protect_passwords,
                           .description = kh_tr(s, "با UIAutomation / IBus / SecureInput روی پسوردها خاموش می‌ماند.",
                                                "Stays silent inside password inputs across Win32/Linux/macOS."))) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "محافظت از فیلدهای پرداخت و کارت بانکی", "Protect Payment & Card Fields"),
                           &s->cfg.protect_payment_fields,
                           .description = kh_tr(s, "در فیلدهای شماره کارت، CVV، رمز پویا و شبا دخالت نمی‌کند.",
                                                "Detects card number, CVV, and IBAN inputs and pauses automatically."))) s->dirty = true;
            if (cui_switch(ui, kh_tr(s, "دست نزدن به محیط‌های غیرمتنی (دسکتاپ، منوها، بازی‌ها)", "Keep Non-Text UI Targets Untouched"),
                           &s->cfg.keep_non_text_untouched,
                           .description = kh_tr(s, "روی دکمه‌ها، لیست فایل‌ها و محیط‌های غیرمتنی Backspace نمی‌فرستد.",
                                                "Skips buttons, Explorer list items, and non-text controls."))) s->dirty = true;
        }
    }
}

/* ---- Interactive Shortcut Recorder mapping (kh_hotkey_t <-> cui_key_combo) ---- */

static cui_key kh_key_to_cui(kh_key_t k) {
    if (k >= KH_KEY_A && k <= KH_KEY_Z) return (cui_key)(CUI_KEY_A + (k - KH_KEY_A));
    if (k >= KH_KEY_0 && k <= KH_KEY_9) return (cui_key)(CUI_KEY_0 + (k - KH_KEY_0));
    switch (k) {
        case KH_KEY_SPACE:     return CUI_KEY_SPACE;
        case KH_KEY_ENTER:     return CUI_KEY_ENTER;
        case KH_KEY_TAB:       return CUI_KEY_TAB;
        case KH_KEY_BACKSPACE: return CUI_KEY_BACKSPACE;
        case KH_KEY_MINUS:     return CUI_KEY_MINUS;
        case KH_KEY_EQUAL:     return CUI_KEY_EQUAL;
        case KH_KEY_COMMA:     return CUI_KEY_COMMA;
        case KH_KEY_PERIOD:    return CUI_KEY_PERIOD;
        case KH_KEY_SLASH:     return CUI_KEY_SLASH;
        case KH_KEY_LBRACKET:  return CUI_KEY_LEFT_BRACKET;
        case KH_KEY_RBRACKET:  return CUI_KEY_RIGHT_BRACKET;
        case KH_KEY_SEMICOLON: return CUI_KEY_SEMICOLON;
        case KH_KEY_APOSTROPHE:return CUI_KEY_APOSTROPHE;
        case KH_KEY_BACKSLASH: return CUI_KEY_BACKSLASH;
        case KH_KEY_GRAVE:     return CUI_KEY_GRAVE;
        default:               return CUI_KEY_NONE;
    }
}

static kh_key_t cui_key_to_kh(cui_key k) {
    if (k >= CUI_KEY_A && k <= CUI_KEY_Z) return (kh_key_t)(KH_KEY_A + (k - CUI_KEY_A));
    if (k >= CUI_KEY_0 && k <= CUI_KEY_9) return (kh_key_t)(KH_KEY_0 + (k - CUI_KEY_0));
    switch (k) {
        case CUI_KEY_SPACE:         return KH_KEY_SPACE;
        case CUI_KEY_ENTER:         return KH_KEY_ENTER;
        case CUI_KEY_TAB:           return KH_KEY_TAB;
        case CUI_KEY_MINUS:         return KH_KEY_MINUS;
        case CUI_KEY_EQUAL:         return KH_KEY_EQUAL;
        case CUI_KEY_COMMA:         return KH_KEY_COMMA;
        case CUI_KEY_PERIOD:        return KH_KEY_PERIOD;
        case CUI_KEY_SLASH:         return KH_KEY_SLASH;
        case CUI_KEY_LEFT_BRACKET:  return KH_KEY_LBRACKET;
        case CUI_KEY_RIGHT_BRACKET: return KH_KEY_RBRACKET;
        case CUI_KEY_SEMICOLON:     return KH_KEY_SEMICOLON;
        case CUI_KEY_APOSTROPHE:    return KH_KEY_APOSTROPHE;
        case CUI_KEY_BACKSLASH:     return KH_KEY_BACKSLASH;
        case CUI_KEY_GRAVE:         return KH_KEY_GRAVE;
        default:                    return KH_KEY_NONE;
    }
}

static cui_key_combo hk_to_combo(kh_hotkey_t hk) {
    cui_key_combo c;
    c.key = kh_key_to_cui(hk.key);
    c.mods = 0;
    if (hk.mods & KH_MOD_SHIFT) c.mods |= CUI_MOD_SHIFT;
    if (hk.mods & KH_MOD_CTRL)  c.mods |= CUI_MOD_CTRL;
    if (hk.mods & KH_MOD_ALT)   c.mods |= CUI_MOD_ALT;
    if (hk.mods & KH_MOD_SUPER) c.mods |= CUI_MOD_SUPER;
    return c;
}

static kh_hotkey_t combo_to_hk(cui_key_combo c) {
    kh_hotkey_t hk;
    hk.key = cui_key_to_kh(c.key);
    hk.mods = KH_MOD_NONE;
    if (c.mods & CUI_MOD_SHIFT) hk.mods |= KH_MOD_SHIFT;
    if (c.mods & CUI_MOD_CTRL)  hk.mods |= KH_MOD_CTRL;
    if (c.mods & CUI_MOD_ALT)   hk.mods |= KH_MOD_ALT;
    if (c.mods & CUI_MOD_SUPER) hk.mods |= KH_MOD_SUPER;
    return hk;
}

static void draw_recorder_row(cui_ctx *ui, const kh_app_state_t *s, const char *id,
                              const char *title, const char *desc, const char *fallback_kbd,
                              kh_hotkey_t *hk, kh_hotkey_t def_hk, bool *dirty) {
    cui_key_combo combo = hk_to_combo(*hk);
    cui_row(ui, .align = CUI_ALIGN_CENTER, .gap = 12, .wrap = true, .width = CUI_FILL) {
        setting_label(ui, title, desc);
        cui_spacer(ui);
        if (fallback_kbd) {
            cui_kbd(ui, fallback_kbd);
        }
        if (cui_shortcut_recorder(ui, id, &combo,
                                  .placeholder = kh_tr(s, "کلیک و فشردن کلید...", "Click & press keys..."),
                                  .width = CUI_PX(190))) {
            *hk = combo_to_hk(combo);
            *dirty = true;
        }
        cui_push_id(ui, id);
        if (cui_icon_button(ui, CUI_ICON_ROTATE_CCW, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST,
                            .tooltip = kh_tr(s, "بازگشت به پیش‌فرض", "Reset to default"))) {
            *hk = def_hk;
            *dirty = true;
        }
        cui_pop_id(ui);
    }
}

void kh_ui_draw_hotkeys(cui_ctx *ui, kh_app_state_t *s) {
    kh_config_t def;
    kh_config_set_defaults(&def);

    cui_alert(ui,
              kh_tr(s, "ضبط زندهٔ کلید میانبر", "Interactive Shortcut Recorder"),
              .tone = CUI_TONE_INFO, .icon = CUI_ICON_KEYBOARD,
              .description = kh_tr(s,
                  "روی هر کادر کلیک کن و ترکیب دلخواهت را روی کیبورد فشار بده (Backspace برای پاک کردن، Esc برای لغو).",
                  "Click any box and press your desired key combo directly (Backspace clears, Esc cancels)."));

    cui_card(ui, .gap = 14) {
        draw_recorder_row(ui, s, "rec_word",
                          kh_tr(s, "تبدیل آخرین کلمه", "Convert Previous Word"),
                          kh_tr(s, "تبدیل دستی کلمهٔ جاری یا قبلی.", "Manually convert the current or previous word."),
                          "Pause", &s->cfg.hk_convert_word, def.hk_convert_word, &s->dirty);
        cui_separator(ui);
        draw_recorder_row(ui, s, "rec_sel",
                          kh_tr(s, "تبدیل کل متن انتخاب‌شده", "Convert Selected Text"),
                          kh_tr(s, "پاراگراف انتخابی را یک‌جا برمی‌گرداند (با حفظ کلیپ‌بورد).", "Flips the selected block while keeping clipboard."),
                          "Shift Pause", &s->cfg.hk_convert_selection, def.hk_convert_selection, &s->dirty);
        cui_separator(ui);
        draw_recorder_row(ui, s, "rec_smart",
                          kh_tr(s, "تبدیل هوشمند انتخابی (فقط کلمات نامعتبر)", "Smart Selection (Non-Dictionary Only)"),
                          kh_tr(s, "کلمات معتبر فارسی/انگلیسی را نگه می‌دارد و فقط اشتباه‌ها را اصلاح می‌کند.", "Preserves valid EN/FA words and fixes only mistyped ones."),
                          NULL, &s->cfg.hk_convert_non_dict, def.hk_convert_non_dict, &s->dirty);
        cui_separator(ui);
        draw_recorder_row(ui, s, "rec_dict",
                          kh_tr(s, "افزودن کلمهٔ انتخاب‌شده به استثناها", "Add Selected Word to Exceptions"),
                          kh_tr(s, "کلمهٔ انتخابی را فوری به دیکشنری استثناها اضافه می‌کند.", "Saves the highlighted word into your exceptions list."),
                          NULL, &s->cfg.hk_add_selected_dict, def.hk_add_selected_dict, &s->dirty);
        cui_separator(ui);
        draw_recorder_row(ui, s, "rec_undo",
                          kh_tr(s, "برگرداندن آخرین تبدیل خودکار", "Undo Last Auto-Conversion"),
                          kh_tr(s, "آخرین تبدیل خودکار را برمی‌گرداند و کلمه را یاد می‌گیرد.", "Reverts the last auto-fix and learns the word."),
                          NULL, &s->cfg.hk_undo_last, def.hk_undo_last, &s->dirty);
        cui_separator(ui);
        draw_recorder_row(ui, s, "rec_pause",
                          kh_tr(s, "توقف / فعال‌سازی سریع موتور", "Global Pause / Resume Engine"),
                          kh_tr(s, "حتی وقتی موتور متوقف است کار می‌کند.", "Works globally even while the engine is paused."),
                          NULL, &s->cfg.hk_pause_resume, def.hk_pause_resume, &s->dirty);
    }
}

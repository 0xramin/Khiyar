#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shellapi.h>

#include "khiyar/config.h"
#include "khiyar/diagnostics.h"
#include "khiyar/platform.h"
#include "khiyar/utf8.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KH_INJECT_TAG        ((ULONG_PTR)0x4B485952u) /* "KHYR" */
#define WM_KH_INJECT         (WM_APP + 101)
#define WM_KH_TRAY           (WM_APP + 102)
#define WM_KH_QUIT_THR       (WM_APP + 103)
#define WM_KH_CONVERT_SEL    (WM_APP + 104)
#define WM_KH_ADD_SEL_DICT   (WM_APP + 105)
#define WM_KH_SHOW_EXISTING  (WM_APP + 106)

#define ID_TRAY_SHOW         40001
#define ID_TRAY_TOGGLE       40002
#define ID_TRAY_QUIT         40003

/* Minimal pure-C99 COM bindings for Windows UI Automation (Password, Payment, Non-Text Guards). */
static const GUID KH_CLSID_CUIAutomation =
    { 0xFF48DBA4u, 0x60EFu, 0x4201u, { 0xAA, 0x87, 0x54, 0x10, 0x3E, 0xEF, 0x59, 0x4E } };
static const GUID KH_IID_IUIAutomation =
    { 0x30CBE57Du, 0xD9D0u, 0x452Au, { 0xAB, 0x13, 0x7A, 0xC5, 0xAC, 0x48, 0x25, 0xEE } };

typedef HRESULT (STDMETHODCALLTYPE *kh_uia_get_focused_fn)(void *self, void **out_elem);
typedef HRESULT (STDMETHODCALLTYPE *kh_uia_ctrl_type_fn)(void *self, int *out_type);
typedef HRESULT (STDMETHODCALLTYPE *kh_uia_bstr_fn)(void *self, BSTR *out_bstr);
typedef HRESULT (STDMETHODCALLTYPE *kh_uia_bool_fn)(void *self, BOOL *out_val);
typedef ULONG   (STDMETHODCALLTYPE *kh_com_release_fn)(void *self);

typedef struct kh_uia_focus_info {
    bool is_password;
    bool is_payment;
    bool is_non_text;
} kh_uia_focus_info_t;

static bool contains_payment_keyword(const char *s) {
    static const char *const k_pay[] = {
        "card number", "cardnumber", "card_number", "creditcard", "credit card",
        "cvv", "cvc", "cvv2", "expir", "iban", "shaba",
        "شماره کارت", "رمز دوم", "رمز پویا", "تاریخ انقضا", "شبا"
    };
    char low[256];
    size_t i;
    if (!s || s[0] == '\0') return false;
    kh_ascii_tolower(s, low, sizeof(low));
    for (i = 0; i < sizeof(k_pay) / sizeof(k_pay[0]); i++) {
        if (strstr(low, k_pay[i]) != NULL) return true;
    }
    return false;
}

static bool bstr_matches_payment(BSTR bstr) {
    char utf8[256];
    int n;
    if (!bstr) return false;
    n = WideCharToMultiByte(CP_UTF8, 0, bstr, -1, utf8, (int)sizeof(utf8), NULL, NULL);
    return (n > 1) && contains_payment_keyword(utf8);
}

static bool is_strictly_non_text_ctrl_type(int ct) {
    switch (ct) {
        case 50000: /* Button */
        case 50002: /* CheckBox */
        case 50005: /* Hyperlink */
        case 50006: /* Image */
        case 50007: /* ListItem (Desktop icons, Explorer rows) */
        case 50008: /* List */
        case 50009: /* Menu */
        case 50010: /* MenuBar */
        case 50011: /* MenuItem */
        case 50013: /* RadioButton */
        case 50015: /* Slider */
        case 50018: /* Tab */
        case 50019: /* TabItem */
        case 50021: /* ToolBar */
        case 50023: /* Tree */
        case 50024: /* TreeItem */
            return true;
        default:
            return false; /* Edit(50004), Document(50030), ComboBox(50003), Custom(50025), Pane(50033)... */
    }
}

static kh_uia_focus_info_t uia_query_focused(void *uia) {
    kh_uia_focus_info_t res;
    void **vtbl;
    void *elem = NULL;
    HRESULT hr;
    memset(&res, 0, sizeof(res));
    if (!uia) return res;

    vtbl = *(void ***)uia;
    /* IUIAutomation::GetFocusedElement = slot 8 */
    hr = ((kh_uia_get_focused_fn)vtbl[8])(uia, &elem);
    if (FAILED(hr) || !elem) return res;

    {
        void **evtbl = *(void ***)elem;
        BOOL is_pw = FALSE;
        int ctrl_type = 0;
        BSTR name = NULL;
        BSTR auto_id = NULL;

        /* slot 35: get_CurrentIsPassword */
        if (SUCCEEDED(((kh_uia_bool_fn)evtbl[35])(elem, &is_pw)) && is_pw) {
            res.is_password = true;
        }
        /* slot 21: get_CurrentControlType */
        if (SUCCEEDED(((kh_uia_ctrl_type_fn)evtbl[21])(elem, &ctrl_type))) {
            res.is_non_text = is_strictly_non_text_ctrl_type(ctrl_type);
        }
        /* slot 23: get_CurrentName, slot 29: get_CurrentAutomationId */
        if (SUCCEEDED(((kh_uia_bstr_fn)evtbl[23])(elem, &name)) && name) {
            if (bstr_matches_payment(name)) res.is_payment = true;
            SysFreeString(name);
        }
        if (!res.is_payment && SUCCEEDED(((kh_uia_bstr_fn)evtbl[29])(elem, &auto_id)) && auto_id) {
            if (bstr_matches_payment(auto_id)) res.is_payment = true;
            SysFreeString(auto_id);
        }
        ((kh_com_release_fn)evtbl[2])(elem);
    }
    return res;
}

struct kh_platform {
    kh_engine_t *engine;
    kh_config_t config;
    CRITICAL_SECTION lock;
    kh_platform_callbacks_t cb;
    void *user;

    HWND app_hwnd;
    HWND tray_hwnd;
    bool tray_added;

    HANDLE hook_thread;
    DWORD hook_tid;
    HHOOK kb_hook;
    HHOOK mouse_hook;

    /* Background UIA focus monitor */
    HANDLE uia_thread;
    HANDLE uia_event;
    HWND last_fg;
    volatile LONG uia_stale;
    volatile LONG password_focused;
    volatile LONG payment_focused;
    volatile LONG non_text_focused;

    /* Hold keys & standalone Shift tap tracking */
    volatile LONG hold_en_down;
    volatile LONG hold_fa_down;
    volatile LONG shift_tap_vk; /* VK_LSHIFT or VK_RSHIFT if currently down cleanly */

    volatile LONG running;
    volatile LONG injecting;
};

static kh_platform_t *g_plat = NULL;

const char *kh_platform_backend_name(void) {
    return "Win32 Hook + SendInput + UIA Guards";
}

bool kh_platform_password_guard_supported(void) {
    return true;
}

bool kh_platform_config_dir(char *out, size_t out_cap) {
    const char *appdata = getenv("APPDATA");
    if (!out || out_cap == 0) return false;
    if (appdata && appdata[0] != '\0') {
        snprintf(out, out_cap, "%s\\Khiyar", appdata);
        CreateDirectoryA(out, NULL);
        return true;
    }
    snprintf(out, out_cap, ".");
    return true;
}

bool kh_platform_default_config_path(char *out, size_t out_cap) {
    char dir[512];
    if (!out || out_cap == 0) return false;
    if (kh_platform_config_dir(dir, sizeof(dir)) && strcmp(dir, ".") != 0) {
        snprintf(out, out_cap, "%s\\khiyar.ini", dir);
        return true;
    }
    snprintf(out, out_cap, "khiyar.ini");
    return true;
}

bool kh_platform_exe_dir(char *out, size_t out_cap) {
    char buf[MAX_PATH];
    DWORD n;
    char *slash;
    if (!out || out_cap == 0) return false;
    n = GetModuleFileNameA(NULL, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    slash = strrchr(buf, '\\');
    if (slash) *slash = '\0';
    snprintf(out, out_cap, "%s", buf);
    return true;
}

bool kh_platform_set_autostart(bool enabled) {
    HKEY hkey = NULL;
    LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER,
                            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                            0, KEY_SET_VALUE, &hkey);
    if (rc != ERROR_SUCCESS) return false;
    if (enabled) {
        wchar_t exe[MAX_PATH];
        wchar_t cmd[MAX_PATH + 32];
        DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) {
            RegCloseKey(hkey);
            return false;
        }
        swprintf(cmd, sizeof(cmd) / sizeof(cmd[0]), L"\"%ls\" --tray", exe);
        rc = RegSetValueExW(hkey, L"Khiyar", 0, REG_SZ,
                            (const BYTE *)cmd,
                            (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(hkey, L"Khiyar");
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hkey);
    return rc == ERROR_SUCCESS;
}

bool kh_platform_get_autostart(void) {
    HKEY hkey = NULL;
    LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER,
                            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                            0, KEY_QUERY_VALUE, &hkey);
    if (rc != ERROR_SUCCESS) return false;
    rc = RegQueryValueExW(hkey, L"Khiyar", NULL, NULL, NULL, NULL);
    RegCloseKey(hkey);
    return rc == ERROR_SUCCESS;
}

static kh_key_t vk_to_kh_key(DWORD vk) {
    if (vk >= 'A' && vk <= 'Z') return (kh_key_t)(KH_KEY_A + (vk - 'A'));
    if (vk >= '0' && vk <= '9') return (kh_key_t)(KH_KEY_0 + (vk - '0'));
    switch (vk) {
        case VK_OEM_3:      return KH_KEY_GRAVE;
        case VK_OEM_MINUS:  return KH_KEY_MINUS;
        case VK_OEM_PLUS:   return KH_KEY_EQUAL;
        case VK_OEM_4:      return KH_KEY_LBRACKET;
        case VK_OEM_6:      return KH_KEY_RBRACKET;
        case VK_OEM_5:      return KH_KEY_BACKSLASH;
        case VK_OEM_1:      return KH_KEY_SEMICOLON;
        case VK_OEM_7:      return KH_KEY_APOSTROPHE;
        case VK_OEM_COMMA:  return KH_KEY_COMMA;
        case VK_OEM_PERIOD: return KH_KEY_PERIOD;
        case VK_OEM_2:      return KH_KEY_SLASH;
        case VK_SPACE:      return KH_KEY_SPACE;
        case VK_RETURN:     return KH_KEY_ENTER;
        case VK_BACK:       return KH_KEY_BACKSPACE;
        case VK_TAB:        return KH_KEY_TAB;
        case VK_ESCAPE:     return KH_KEY_ESCAPE;
        case VK_PAUSE:      return KH_KEY_PAUSE;
        case VK_CAPITAL:    return KH_KEY_CAPSLOCK;
        case VK_LEFT:       return KH_KEY_LEFT;
        case VK_RIGHT:      return KH_KEY_RIGHT;
        case VK_UP:         return KH_KEY_UP;
        case VK_DOWN:       return KH_KEY_DOWN;
        case VK_HOME:       return KH_KEY_HOME;
        case VK_END:        return KH_KEY_END;
        case VK_DELETE:     return KH_KEY_DELETE;
        default:            return KH_KEY_NONE;
    }
}

static bool matches_hold_vk(kh_hold_key_t hold_key, DWORD vk) {
    switch (hold_key) {
        case KH_HOLD_RALT:   return vk == VK_RMENU;
        case KH_HOLD_RSHIFT: return vk == VK_RSHIFT;
        case KH_HOLD_RCTRL:  return vk == VK_RCONTROL;
        case KH_HOLD_LALT:   return vk == VK_LMENU;
        default:             return false;
    }
}

static bool is_win32_edit_password(HWND fg) {
    DWORD tid;
    GUITHREADINFO gti;
    HWND focus;
    LONG_PTR style;
    DWORD_PTR pwch = 0;

    if (!fg) return false;
    tid = GetWindowThreadProcessId(fg, NULL);
    memset(&gti, 0, sizeof(gti));
    gti.cbSize = sizeof(gti);
    if (!GetGUIThreadInfo(tid, &gti) || !gti.hwndFocus) return false;
    focus = gti.hwndFocus;

    style = GetWindowLongPtrW(focus, GWL_STYLE);
    if ((style & ES_PASSWORD) != 0) return true;
    if (SendMessageTimeoutW(focus, EM_GETPASSWORDCHAR, 0, 0, SMTO_ABORTIFHUNG, 15, &pwch) && pwch != 0) {
        return true;
    }
    return false;
}

static DWORD WINAPI uia_thread_main(LPVOID param) {
    kh_platform_t *plat = (kh_platform_t *)param;
    void *uia = NULL;
    bool com_ok = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));

    if (com_ok) {
        CoCreateInstance(&KH_CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
                         &KH_IID_IUIAutomation, &uia);
    }

    while (InterlockedCompareExchange(&plat->running, 0, 0) != 0) {
        WaitForSingleObject(plat->uia_event, 250);
        if (InterlockedCompareExchange(&plat->running, 0, 0) == 0) break;
        {
            HWND fg = GetForegroundWindow();
            DWORD fg_pid = 0;
            if (fg) GetWindowThreadProcessId(fg, &fg_pid);
            /* Never run COM UIAutomation against our own process (prevents self-deadlock on Quit). */
            if (!fg || fg_pid == GetCurrentProcessId()) {
                InterlockedExchange(&plat->password_focused, 0);
                InterlockedExchange(&plat->payment_focused, 0);
                InterlockedExchange(&plat->non_text_focused, 0);
                InterlockedExchange(&plat->uia_stale, 0);
            } else {
                kh_uia_focus_info_t fi = uia_query_focused(uia);
                bool is_pw = fi.is_password || is_win32_edit_password(fg);
                InterlockedExchange(&plat->password_focused, is_pw ? 1 : 0);
                InterlockedExchange(&plat->payment_focused, fi.is_payment ? 1 : 0);
                InterlockedExchange(&plat->non_text_focused, fi.is_non_text ? 1 : 0);
                InterlockedExchange(&plat->uia_stale, 0);
            }
        }
    }

    if (uia) {
        void **vtbl = *(void ***)uia;
        ((kh_com_release_fn)vtbl[2])(uia);
    }
    if (com_ok) CoUninitialize();
    return 0;
}

static bool get_foreground_process_name(HWND hwnd, char *out, size_t out_cap) {
    DWORD pid = 0;
    HANDLE proc;
    char full[MAX_PATH];
    DWORD sz = MAX_PATH;
    const char *base;
    if (!hwnd || !out || out_cap == 0) return false;
    out[0] = '\0';
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return false;
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;
    if (!QueryFullProcessImageNameA(proc, 0, full, &sz)) {
        CloseHandle(proc);
        return false;
    }
    CloseHandle(proc);
    base = strrchr(full, '\\');
    snprintf(out, out_cap, "%s", base ? (base + 1) : full);
    return true;
}

static kh_lang_t detect_foreground_lang(HWND hwnd) {
    DWORD tid = hwnd ? GetWindowThreadProcessId(hwnd, NULL) : 0;
    HKL hkl = GetKeyboardLayout(tid);
    LANGID lang_id = LOWORD((ULONG_PTR)hkl);
    WORD primary = PRIMARYLANGID(lang_id);
    if (primary == LANG_PERSIAN || primary == LANG_ARABIC) return KH_LANG_FA;
    if (primary == LANG_ENGLISH) return KH_LANG_EN;
    return KH_LANG_UNKNOWN;
}

static void switch_foreground_layout(HWND hwnd, kh_lang_t target) {
    HKL list[16];
    int count = GetKeyboardLayoutList(16, list);
    int i;
    HKL chosen = NULL;
    for (i = 0; i < count; i++) {
        WORD primary = PRIMARYLANGID(LOWORD((ULONG_PTR)list[i]));
        if (target == KH_LANG_FA && primary == LANG_PERSIAN) {
            chosen = list[i];
            break;
        }
        if (target == KH_LANG_EN && primary == LANG_ENGLISH) {
            chosen = list[i];
            break;
        }
    }
    if (chosen && hwnd) {
        PostMessageW(hwnd, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)chosen);
    }
}

static void send_paragraph_direction(kh_para_dir_t dir) {
    INPUT in[4];
    WORD ctrl_vk = (dir == KH_PARA_RTL) ? VK_RCONTROL : VK_LCONTROL;
    WORD shift_vk = (dir == KH_PARA_RTL) ? VK_RSHIFT : VK_LSHIFT;
    if (dir == KH_PARA_NONE) return;
    memset(in, 0, sizeof(in));

    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = ctrl_vk;  in[0].ki.dwExtraInfo = KH_INJECT_TAG;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = shift_vk; in[1].ki.dwExtraInfo = KH_INJECT_TAG;
    in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = shift_vk; in[2].ki.dwFlags = KEYEVENTF_KEYUP; in[2].ki.dwExtraInfo = KH_INJECT_TAG;
    in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = ctrl_vk;  in[3].ki.dwFlags = KEYEVENTF_KEYUP; in[3].ki.dwExtraInfo = KH_INJECT_TAG;
    SendInput(4, in, sizeof(INPUT));
}

static void send_key_chord(WORD mod_vk, WORD key_vk) {
    INPUT in[4];
    memset(in, 0, sizeof(in));
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = mod_vk; in[0].ki.dwExtraInfo = KH_INJECT_TAG;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = key_vk; in[1].ki.dwExtraInfo = KH_INJECT_TAG;
    in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = key_vk; in[2].ki.dwFlags = KEYEVENTF_KEYUP; in[2].ki.dwExtraInfo = KH_INJECT_TAG;
    in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = mod_vk; in[3].ki.dwFlags = KEYEVENTF_KEYUP; in[3].ki.dwExtraInfo = KH_INJECT_TAG;
    SendInput(4, in, sizeof(INPUT));
}

static void release_common_modifiers(void) {
    WORD vks[6] = { VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU };
    INPUT in[6];
    UINT n = 0;
    int i;
    for (i = 0; i < 6; i++) {
        if (GetAsyncKeyState(vks[i]) & 0x8000) {
            memset(&in[n], 0, sizeof(INPUT));
            in[n].type = INPUT_KEYBOARD;
            in[n].ki.wVk = vks[i];
            in[n].ki.dwFlags = KEYEVENTF_KEYUP;
            in[n].ki.dwExtraInfo = KH_INJECT_TAG;
            n++;
        }
    }
    if (n > 0) SendInput(n, in, sizeof(INPUT));
}

static void send_replacement_action(kh_platform_t *plat, const kh_action_t *act) {
    INPUT inputs[512];
    UINT count = 0;
    int i;
    size_t slen, pos = 0;
    HWND fg = GetForegroundWindow();

    InterlockedExchange(&plat->injecting, 1);

    if (act->kind == KH_ACTION_SWITCH_LANG) {
        if (fg) switch_foreground_layout(fg, act->to_lang);
        if (act->paragraph_dir != KH_PARA_NONE) send_paragraph_direction(act->paragraph_dir);
        InterlockedExchange(&plat->injecting, 0);
        return;
    }

    for (i = 0; i < act->backspace_count && count + 2 <= 512; i++) {
        memset(&inputs[count], 0, sizeof(INPUT));
        inputs[count].type = INPUT_KEYBOARD;
        inputs[count].ki.wVk = VK_BACK;
        inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
        count++;

        memset(&inputs[count], 0, sizeof(INPUT));
        inputs[count].type = INPUT_KEYBOARD;
        inputs[count].ki.wVk = VK_BACK;
        inputs[count].ki.dwFlags = KEYEVENTF_KEYUP;
        inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
        count++;
    }

    slen = strlen(act->replacement);
    while (pos < slen && count + 4 <= 512) {
        uint32_t cp = 0;
        size_t step = kh_utf8_decode(act->replacement + pos, slen - pos, &cp);
        if (step == 0) break;
        pos += step;

        if (cp <= 0xFFFFu) {
            WORD w = (WORD)cp;
            memset(&inputs[count], 0, sizeof(INPUT));
            inputs[count].type = INPUT_KEYBOARD;
            inputs[count].ki.wScan = w;
            inputs[count].ki.dwFlags = KEYEVENTF_UNICODE;
            inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
            count++;

            memset(&inputs[count], 0, sizeof(INPUT));
            inputs[count].type = INPUT_KEYBOARD;
            inputs[count].ki.wScan = w;
            inputs[count].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
            count++;
        } else {
            uint32_t v = cp - 0x10000u;
            WORD pair[2];
            int k;
            pair[0] = (WORD)(0xD800u + (v >> 10));
            pair[1] = (WORD)(0xDC00u + (v & 0x3FFu));
            for (k = 0; k < 2; k++) {
                memset(&inputs[count], 0, sizeof(INPUT));
                inputs[count].type = INPUT_KEYBOARD;
                inputs[count].ki.wScan = pair[k];
                inputs[count].ki.dwFlags = KEYEVENTF_UNICODE;
                inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
                count++;

                memset(&inputs[count], 0, sizeof(INPUT));
                inputs[count].type = INPUT_KEYBOARD;
                inputs[count].ki.wScan = pair[k];
                inputs[count].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
                inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
                count++;
            }
        }
    }

    if (act->trailing_key == KH_KEY_ENTER || act->trailing_key == KH_KEY_TAB) {
        WORD tvk = (act->trailing_key == KH_KEY_ENTER) ? VK_RETURN : VK_TAB;
        if (count + 2 > 512 && count > 0) {
            SendInput(count, inputs, sizeof(INPUT));
            count = 0;
        }
        memset(&inputs[count], 0, sizeof(INPUT));
        inputs[count].type = INPUT_KEYBOARD;
        inputs[count].ki.wVk = tvk;
        inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
        count++;

        memset(&inputs[count], 0, sizeof(INPUT));
        inputs[count].type = INPUT_KEYBOARD;
        inputs[count].ki.wVk = tvk;
        inputs[count].ki.dwFlags = KEYEVENTF_KEYUP;
        inputs[count].ki.dwExtraInfo = KH_INJECT_TAG;
        count++;
    }

    if (count > 0) {
        SendInput(count, inputs, sizeof(INPUT));
    }
    if (act->switch_layout && fg) {
        switch_foreground_layout(fg, act->to_lang);
    }
    if (act->paragraph_dir != KH_PARA_NONE) {
        send_paragraph_direction(act->paragraph_dir);
    }

    InterlockedExchange(&plat->injecting, 0);
}

static char *clipboard_read_utf8(void) {
    HANDLE hdata;
    const wchar_t *wstr;
    int need;
    char *utf8;
    if (!OpenClipboard(NULL)) return NULL;
    hdata = GetClipboardData(CF_UNICODETEXT);
    if (!hdata) {
        CloseClipboard();
        return NULL;
    }
    wstr = (const wchar_t *)GlobalLock(hdata);
    if (!wstr) {
        CloseClipboard();
        return NULL;
    }
    need = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, NULL, 0, NULL, NULL);
    utf8 = (need > 0) ? (char *)malloc((size_t)need) : NULL;
    if (utf8) {
        WideCharToMultiByte(CP_UTF8, 0, wstr, -1, utf8, need, NULL, NULL);
    }
    GlobalUnlock(hdata);
    CloseClipboard();
    return utf8;
}

static bool clipboard_write_utf8(const char *utf8) {
    int wneed;
    HGLOBAL hmem;
    wchar_t *wbuf;
    if (!utf8) return false;
    wneed = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (wneed <= 0) return false;
    hmem = GlobalAlloc(GMEM_MOVEABLE, (size_t)wneed * sizeof(wchar_t));
    if (!hmem) return false;
    wbuf = (wchar_t *)GlobalLock(hmem);
    if (!wbuf) {
        GlobalFree(hmem);
        return false;
    }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wbuf, wneed);
    GlobalUnlock(hmem);
    if (!OpenClipboard(NULL)) {
        GlobalFree(hmem);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

static void handle_selection_convert(kh_platform_t *plat, bool smart_non_dict_only) {
    char *saved_clip;
    char *selected = NULL;
    char converted[4096];
    kh_lang_t target = KH_LANG_UNKNOWN;
    bool ok = false;
    bool clip_changed = false;
    DWORD seq0;
    int wait_i;
    HWND fg = GetForegroundWindow();

    InterlockedExchange(&plat->injecting, 1);

    saved_clip = clipboard_read_utf8();
    seq0 = GetClipboardSequenceNumber();
    release_common_modifiers();
    send_key_chord(VK_CONTROL, 'C');
    for (wait_i = 0; wait_i < 8; wait_i++) {
        Sleep(10);
        if (GetClipboardSequenceNumber() != seq0) {
            clip_changed = true;
            break;
        }
    }

    if (clip_changed) {
        selected = clipboard_read_utf8();
    }
    if (selected && selected[0] != '\0') {
        EnterCriticalSection(&plat->lock);
        ok = kh_engine_convert_selection_smart(plat->engine, selected, smart_non_dict_only,
                                               converted, sizeof(converted), &target);
        LeaveCriticalSection(&plat->lock);

        if (ok && strcmp(selected, converted) != 0 && clipboard_write_utf8(converted)) {
            send_key_chord(VK_CONTROL, 'V');
            Sleep(90);

            if (plat->config.auto_switch_layout && fg && target != KH_LANG_UNKNOWN) {
                switch_foreground_layout(fg, target);
            }
            if (plat->config.auto_paragraph_dir && target != KH_LANG_UNKNOWN) {
                send_paragraph_direction(target == KH_LANG_FA ? KH_PARA_RTL : KH_PARA_LTR);
            }
            if (plat->cb.on_conversion) {
                kh_action_t act;
                memset(&act, 0, sizeof(act));
                act.kind = KH_ACTION_REPLACE;
                snprintf(act.original, sizeof(act.original), "%s", selected);
                snprintf(act.replacement, sizeof(act.replacement), "%s", converted);
                act.from_lang = (target == KH_LANG_FA) ? KH_LANG_EN : KH_LANG_FA;
                act.to_lang = target;
                act.manual = true;
                plat->cb.on_conversion(&act, plat->user);
            }
        }
    }

    if (saved_clip) {
        clipboard_write_utf8(saved_clip);
        free(saved_clip);
    }
    free(selected);
    InterlockedExchange(&plat->injecting, 0);
}

static void handle_add_selected_to_dict(kh_platform_t *plat) {
    char *saved_clip;
    char *selected = NULL;
    bool clip_changed = false;
    DWORD seq0;
    int wait_i;

    InterlockedExchange(&plat->injecting, 1);
    saved_clip = clipboard_read_utf8();
    seq0 = GetClipboardSequenceNumber();
    release_common_modifiers();
    send_key_chord(VK_CONTROL, 'C');
    for (wait_i = 0; wait_i < 8; wait_i++) {
        Sleep(10);
        if (GetClipboardSequenceNumber() != seq0) {
            clip_changed = true;
            break;
        }
    }

    if (clip_changed) {
        selected = clipboard_read_utf8();
    }
    if (selected && selected[0] != '\0') {
        char word[KH_MAX_ITEM_LEN];
        char *p = selected;
        size_t n = 0;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && n + 1 < sizeof(word)) {
            word[n++] = *p++;
        }
        word[n] = '\0';
        if (word[0] != '\0') {
            EnterCriticalSection(&plat->lock);
            if (plat->engine && plat->engine->dict) {
                kh_dict_add(plat->engine->dict, word, KH_WORD_IGNORE, 0);
            }
            LeaveCriticalSection(&plat->lock);
            if (plat->cb.on_add_exception) {
                plat->cb.on_add_exception(word, plat->user);
            }
        }
    }

    if (saved_clip) {
        clipboard_write_utf8(saved_clip);
        free(saved_clip);
    }
    free(selected);
    InterlockedExchange(&plat->injecting, 0);
}

static LRESULT CALLBACK low_level_kb_proc(int code, WPARAM wParam, LPARAM lParam) {
    kh_platform_t *plat = g_plat;
    if (code == HC_ACTION && plat && InterlockedCompareExchange(&plat->injecting, 0, 0) == 0) {
        const KBDLLHOOKSTRUCT *kb = (const KBDLLHOOKSTRUCT *)lParam;
        bool is_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        bool is_up   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);

        if (!(kb->flags & LLKHF_INJECTED) && kb->dwExtraInfo != KH_INJECT_TAG) {
            kh_config_t cfg_snap;

            EnterCriticalSection(&plat->lock);
            cfg_snap = plat->config;
            LeaveCriticalSection(&plat->lock);

            /* Track Left/Right Shift standalone taps for Shift Language Switch. */
            if (kb->vkCode == VK_LSHIFT || kb->vkCode == VK_RSHIFT) {
                if (is_down) {
                    if (InterlockedCompareExchange(&plat->shift_tap_vk, 0, 0) == 0) {
                        InterlockedExchange(&plat->shift_tap_vk, (LONG)kb->vkCode);
                    }
                } else if (is_up) {
                    LONG tap = InterlockedExchange(&plat->shift_tap_vk, 0);
                    if (cfg_snap.shift_lang_switch && tap == (LONG)kb->vkCode) {
                        kh_action_t act;
                        EnterCriticalSection(&plat->lock);
                        act = kh_engine_on_shift_tap(plat->engine, kb->vkCode == VK_RSHIFT);
                        LeaveCriticalSection(&plat->lock);
                        if (act.kind == KH_ACTION_SWITCH_LANG) {
                            kh_action_t *copy = (kh_action_t *)malloc(sizeof(kh_action_t));
                            if (copy) {
                                *copy = act;
                                PostThreadMessageW(plat->hook_tid, WM_KH_INJECT, 0, (LPARAM)copy);
                            }
                        }
                    }
                }
            } else if (is_down) {
                /* Any other key cancels standalone Shift tap. */
                InterlockedExchange(&plat->shift_tap_vk, 0);
            }

            /* Track temporary English / Persian Hold-Keys. */
            if (matches_hold_vk(cfg_snap.english_hold_key, kb->vkCode)) {
                InterlockedExchange(&plat->hold_en_down, is_down ? 1 : 0);
                return CallNextHookEx(NULL, code, wParam, lParam);
            }
            if (matches_hold_vk(cfg_snap.persian_hold_key, kb->vkCode)) {
                InterlockedExchange(&plat->hold_fa_down, is_down ? 1 : 0);
                return CallNextHookEx(NULL, code, wParam, lParam);
            }

            if (is_down) {
                kh_key_t k = vk_to_kh_key(kb->vkCode);
                if (k != KH_KEY_NONE) {
                    HWND fg = GetForegroundWindow();
                    char proc_name[MAX_PATH];
                    bool excluded = false;
                    uint32_t raw_mods = KH_MOD_NONE;
                    bool shift_down = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                    bool ctrl_down  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                    bool alt_down   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;

                    if (shift_down) raw_mods |= KH_MOD_SHIFT;
                    if (ctrl_down)  raw_mods |= KH_MOD_CTRL;
                    if (alt_down)   raw_mods |= KH_MOD_ALT;
                    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) {
                        raw_mods |= KH_MOD_SUPER;
                    }

                    /* Global Pause/Resume hotkey works even when paused! */
                    if (kh_hotkey_matches(cfg_snap.hk_pause_resume, k, raw_mods)) {
                        if (plat->cb.on_tray_toggle) plat->cb.on_tray_toggle(plat->user);
                        return 1;
                    }

                    if (!cfg_snap.enabled) {
                        return CallNextHookEx(NULL, code, wParam, lParam);
                    }

                    if (plat->app_hwnd && fg == plat->app_hwnd) {
                        return CallNextHookEx(NULL, code, wParam, lParam);
                    }

                    /* Reset engine and trigger immediate UIA re-check on foreground window switch (e.g. Alt+Tab). */
                    if (fg != plat->last_fg) {
                        plat->last_fg = fg;
                        EnterCriticalSection(&plat->lock);
                        kh_engine_reset(plat->engine);
                        LeaveCriticalSection(&plat->lock);
                        InterlockedExchange(&plat->uia_stale, 1);
                        if (plat->uia_event) SetEvent(plat->uia_event);
                    }

                    /* Global Selection Convert / Smart Non-Dict / Add-to-Dict hotkeys */
                    if (kh_hotkey_matches(cfg_snap.hk_convert_selection, k, raw_mods) ||
                        (k == KH_KEY_PAUSE && shift_down && !ctrl_down && !alt_down)) {
                        PostThreadMessageW(plat->hook_tid, WM_KH_CONVERT_SEL, 0, 0);
                        return 1;
                    }
                    if (kh_hotkey_matches(cfg_snap.hk_convert_non_dict, k, raw_mods)) {
                        PostThreadMessageW(plat->hook_tid, WM_KH_CONVERT_SEL, 1, 0);
                        return 1;
                    }
                    if (kh_hotkey_matches(cfg_snap.hk_add_selected_dict, k, raw_mods)) {
                        PostThreadMessageW(plat->hook_tid, WM_KH_ADD_SEL_DICT, 0, 0);
                        return 1;
                    }

                    /* Password, Payment, and Non-Text Target Guards (also hold off while UIA is re-probing a focus change) */
                    {
                        bool guards_on = cfg_snap.protect_passwords || cfg_snap.protect_payment_fields ||
                                         cfg_snap.keep_non_text_untouched;
                        bool uia_pending = guards_on && (InterlockedCompareExchange(&plat->uia_stale, 0, 0) != 0);
                        if (uia_pending ||
                            (cfg_snap.protect_passwords &&
                             (InterlockedCompareExchange(&plat->password_focused, 0, 0) != 0 ||
                              is_win32_edit_password(fg))) ||
                            (cfg_snap.protect_payment_fields &&
                             InterlockedCompareExchange(&plat->payment_focused, 0, 0) != 0) ||
                            (cfg_snap.keep_non_text_untouched &&
                             InterlockedCompareExchange(&plat->non_text_focused, 0, 0) != 0)) {
                            EnterCriticalSection(&plat->lock);
                            kh_engine_reset(plat->engine);
                            LeaveCriticalSection(&plat->lock);
                            return CallNextHookEx(NULL, code, wParam, lParam);
                        }
                    }

                    if (get_foreground_process_name(fg, proc_name, sizeof(proc_name))) {
                        excluded = kh_config_is_app_excluded(&cfg_snap, proc_name);
                    }

                    if (excluded) {
                        EnterCriticalSection(&plat->lock);
                        kh_engine_reset(plat->engine);
                        LeaveCriticalSection(&plat->lock);
                    } else {
                        kh_key_event_t ev;
                        kh_action_t act;
                        kh_lang_t cur_lang = detect_foreground_lang(fg);
                        bool holding_en = (InterlockedCompareExchange(&plat->hold_en_down, 0, 0) != 0);
                        bool holding_fa = (InterlockedCompareExchange(&plat->hold_fa_down, 0, 0) != 0);
                        uint64_t now_ms = (uint64_t)GetTickCount64();

                        ev.key = k;
                        ev.mods = raw_mods;
                        if ((GetKeyState(VK_CAPITAL) & 1) != 0) {
                            ev.mods |= KH_MOD_CAPS;
                        }
                        if (holding_en) {
                            ev.mods |= KH_MOD_HOLD_EN;
                            if (cfg_snap.english_hold_key == KH_HOLD_RALT || cfg_snap.english_hold_key == KH_HOLD_LALT) {
                                ev.mods &= ~(KH_MOD_ALT | KH_MOD_CTRL);
                            }
                            if (cfg_snap.english_hold_key == KH_HOLD_RCTRL)  ev.mods &= ~KH_MOD_CTRL;
                            if (cfg_snap.english_hold_key == KH_HOLD_RSHIFT) ev.mods &= ~KH_MOD_SHIFT;
                        }
                        if (holding_fa) {
                            ev.mods |= KH_MOD_HOLD_FA;
                            if (cfg_snap.persian_hold_key == KH_HOLD_RALT || cfg_snap.persian_hold_key == KH_HOLD_LALT) {
                                ev.mods &= ~(KH_MOD_ALT | KH_MOD_CTRL);
                            }
                            if (cfg_snap.persian_hold_key == KH_HOLD_RCTRL)  ev.mods &= ~KH_MOD_CTRL;
                            if (cfg_snap.persian_hold_key == KH_HOLD_RSHIFT) ev.mods &= ~KH_MOD_SHIFT;
                        }
                        ev.codepoint = 0;

                        EnterCriticalSection(&plat->lock);
                        if (cur_lang != KH_LANG_UNKNOWN && cur_lang != plat->engine->active_lang) {
                            kh_engine_set_active_lang(plat->engine, cur_lang);
                            if (plat->cb.on_lang_changed) {
                                plat->cb.on_lang_changed(cur_lang, plat->user);
                            }
                        }
                        act = kh_engine_on_key_at(plat->engine, ev, now_ms);
                        LeaveCriticalSection(&plat->lock);

                        if (k == KH_KEY_TAB || k == KH_KEY_ENTER) {
                            InterlockedExchange(&plat->uia_stale, 1);
                            if (plat->uia_event) SetEvent(plat->uia_event);
                        }

                        if (act.learned_exception[0] != '\0' && plat->cb.on_add_exception) {
                            plat->cb.on_add_exception(act.learned_exception, plat->user);
                        }

                        if (act.kind != KH_ACTION_NONE) {
                            kh_action_t *copy = (kh_action_t *)malloc(sizeof(kh_action_t));
                            if (copy) {
                                *copy = act;
                                PostThreadMessageW(plat->hook_tid, WM_KH_INJECT, 0, (LPARAM)copy);
                            }
                            if (act.swallow_trigger) {
                                return 1;
                            }
                        }
                    }
                }
            }
        }
    }
    return CallNextHookEx(NULL, code, wParam, lParam);
}

static LRESULT CALLBACK low_level_mouse_proc(int code, WPARAM wParam, LPARAM lParam) {
    kh_platform_t *plat = g_plat;
    if (code == HC_ACTION && plat &&
        (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN)) {
        EnterCriticalSection(&plat->lock);
        kh_engine_reset(plat->engine);
        LeaveCriticalSection(&plat->lock);
        InterlockedExchange(&plat->uia_stale, 1);
        if (plat->uia_event) SetEvent(plat->uia_event);
    }
    return CallNextHookEx(NULL, code, wParam, lParam);
}

static LRESULT CALLBACK tray_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    kh_platform_t *plat = g_plat;
    if (msg == WM_KH_TRAY && plat) {
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            if (plat->cb.on_tray_show) plat->cb.on_tray_show(plat->user);
            if (plat->app_hwnd) {
                ShowWindow(plat->app_hwnd, SW_SHOW);
                ShowWindow(plat->app_hwnd, SW_RESTORE);
                SetForegroundWindow(plat->app_hwnd);
            }
            return 0;
        }
        if (lParam == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            if (plat->cb.on_tray_menu) {
                plat->cb.on_tray_menu(pt.x, pt.y, plat->user);
                return 0;
            }
            HMENU menu = CreatePopupMenu();
            bool enabled;
            EnterCriticalSection(&plat->lock);
            enabled = plat->config.enabled;
            LeaveCriticalSection(&plat->lock);

            AppendMenuW(menu, MF_STRING, ID_TRAY_SHOW, L"Open Khiyar");
            AppendMenuW(menu, MF_STRING, ID_TRAY_TOGGLE, enabled ? L"Pause Engine" : L"Resume Engine");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, ID_TRAY_QUIT, L"Quit");

            SetForegroundWindow(hwnd);
            TrackPopupMenu(menu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(menu);
            return 0;
        }
    } else if (msg == WM_KH_QUIT_THR) {
        PostQuitMessage(0);
        return 0;
    } else if (msg == WM_KH_SHOW_EXISTING && plat) {
        if (plat->app_hwnd) {
            ShowWindow(plat->app_hwnd, SW_SHOW);
            ShowWindow(plat->app_hwnd, SW_RESTORE);
            SetForegroundWindow(plat->app_hwnd);
        }
        if (plat->cb.on_tray_show) plat->cb.on_tray_show(plat->user);
        return 0;
    } else if (msg == WM_COMMAND && plat) {
        switch (LOWORD(wParam)) {
            case ID_TRAY_SHOW:
                if (plat->app_hwnd) {
                    ShowWindow(plat->app_hwnd, SW_SHOW);
                    ShowWindow(plat->app_hwnd, SW_RESTORE);
                    SetForegroundWindow(plat->app_hwnd);
                }
                if (plat->cb.on_tray_show) plat->cb.on_tray_show(plat->user);
                return 0;
            case ID_TRAY_TOGGLE:
                if (plat->cb.on_tray_toggle) plat->cb.on_tray_toggle(plat->user);
                return 0;
            case ID_TRAY_QUIT:
                if (plat->cb.on_tray_quit) plat->cb.on_tray_quit(plat->user);
                return 0;
            default:
                break;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static HICON load_app_icon(int cx, int cy) {
    HICON hi = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(101),
                                 IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR);
    if (!hi) {
        hi = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    }
    return hi;
}

static void add_tray_icon(kh_platform_t *plat) {
    WNDCLASSW wc;
    NOTIFYICONDATAW nid;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = tray_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"KhiyarTrayWindowClass";
    RegisterClassW(&wc);

    plat->tray_hwnd = CreateWindowExW(0, wc.lpszClassName, L"KhiyarTray", 0,
                                      0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    if (!plat->tray_hwnd) return;

    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = plat->tray_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_KH_TRAY;
    nid.hIcon = load_app_icon(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    lstrcpynW(nid.szTip, L"Khiyar", 128);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        plat->tray_added = true;
    }
}

static void remove_tray_icon(kh_platform_t *plat) {
    if (plat->tray_added && plat->tray_hwnd) {
        NOTIFYICONDATAW nid;
        memset(&nid, 0, sizeof(nid));
        nid.cbSize = sizeof(nid);
        nid.hWnd = plat->tray_hwnd;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        plat->tray_added = false;
    }
    if (plat->tray_hwnd) {
        DestroyWindow(plat->tray_hwnd);
        plat->tray_hwnd = NULL;
    }
}

static DWORD WINAPI hook_thread_main(LPVOID param) {
    kh_platform_t *plat = (kh_platform_t *)param;
    MSG msg;

    PeekMessageW(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    plat->hook_tid = GetCurrentThreadId();
    add_tray_icon(plat);

    plat->kb_hook = SetWindowsHookExW(WH_KEYBOARD_LL, low_level_kb_proc, GetModuleHandleW(NULL), 0);
    plat->mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, low_level_mouse_proc, GetModuleHandleW(NULL), 0);
    kh_diag_log(KH_DIAG_INFO, "win32", "Low-level keyboard/mouse hooks installed");

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KH_QUIT_THR) {
            break;
        }
        if (msg.message == WM_KH_CONVERT_SEL) {
            handle_selection_convert(plat, msg.wParam != 0);
            continue;
        }
        if (msg.message == WM_KH_ADD_SEL_DICT) {
            handle_add_selected_to_dict(plat);
            continue;
        }
        if (msg.message == WM_KH_INJECT) {
            kh_action_t *act = (kh_action_t *)msg.lParam;
            if (act) {
                send_replacement_action(plat, act);
                if (act->kind == KH_ACTION_REPLACE && plat->cb.on_conversion) {
                    plat->cb.on_conversion(act, plat->user);
                } else if (act->kind == KH_ACTION_SWITCH_LANG && plat->cb.on_lang_changed) {
                    plat->cb.on_lang_changed(act->to_lang, plat->user);
                }
                free(act);
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (plat->kb_hook) UnhookWindowsHookEx(plat->kb_hook);
    if (plat->mouse_hook) UnhookWindowsHookEx(plat->mouse_hook);
    remove_tray_icon(plat);
    return 0;
}

kh_platform_t *kh_platform_start(kh_engine_t *engine, const kh_config_t *cfg,
                                 void *native_window,
                                 const kh_platform_callbacks_t *cb, void *user) {
    kh_platform_t *plat = (kh_platform_t *)calloc(1, sizeof(kh_platform_t));
    if (!plat) return NULL;

    InitializeCriticalSection(&plat->lock);
    plat->engine = engine;
    if (cfg) plat->config = *cfg;
    if (cb) plat->cb = *cb;
    plat->user = user;
    plat->app_hwnd = (HWND)native_window;
    if (plat->app_hwnd) {
        HICON big_ic = load_app_icon(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
        HICON sm_ic = load_app_icon(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
        if (big_ic) SendMessageW(plat->app_hwnd, WM_SETICON, ICON_BIG, (LPARAM)big_ic);
        if (sm_ic) SendMessageW(plat->app_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)sm_ic);
    }
    plat->running = 1;
    g_plat = plat;

    plat->uia_event = CreateEventW(NULL, FALSE, TRUE, NULL);
    plat->uia_thread = CreateThread(NULL, 0, uia_thread_main, plat, 0, NULL);
    plat->hook_thread = CreateThread(NULL, 0, hook_thread_main, plat, 0, &plat->hook_tid);
    return plat;
}

void kh_platform_stop(kh_platform_t *plat) {
    bool threads_exited = true;
    if (!plat) return;
    InterlockedExchange(&plat->running, 0);
    if (plat->uia_event) SetEvent(plat->uia_event);
    if (plat->hook_thread) {
        /* Post to tray_hwnd (never dropped like PostThreadMessage) AND thread queue. */
        if (plat->tray_hwnd) {
            PostMessageW(plat->tray_hwnd, WM_KH_QUIT_THR, 0, 0);
        }
        if (plat->hook_tid) {
            PostThreadMessageW(plat->hook_tid, WM_KH_QUIT_THR, 0, 0);
        }
        if (WaitForSingleObject(plat->hook_thread, 500) != WAIT_OBJECT_0) {
            threads_exited = false;
        }
        CloseHandle(plat->hook_thread);
        plat->hook_thread = NULL;
    }
    if (plat->uia_thread) {
        if (WaitForSingleObject(plat->uia_thread, 200) != WAIT_OBJECT_0) {
            threads_exited = false;
        }
        CloseHandle(plat->uia_thread);
        plat->uia_thread = NULL;
    }
    if (g_plat == plat) g_plat = NULL;
    if (threads_exited) {
        if (plat->uia_event) {
            CloseHandle(plat->uia_event);
            plat->uia_event = NULL;
        }
        DeleteCriticalSection(&plat->lock);
        free(plat);
    }
}

void kh_platform_sync_config(kh_platform_t *plat, const kh_config_t *cfg) {
    if (!plat || !cfg) return;
    EnterCriticalSection(&plat->lock);
    plat->config = *cfg;
    kh_engine_update_config(plat->engine, cfg);
    if (plat->engine && plat->engine->dict) {
        kh_config_apply_exceptions_to_dict(cfg, plat->engine->dict);
    }
    LeaveCriticalSection(&plat->lock);
}

void kh_platform_lock(kh_platform_t *plat) {
    if (plat) EnterCriticalSection(&plat->lock);
}

void kh_platform_unlock(kh_platform_t *plat) {
    if (plat) LeaveCriticalSection(&plat->lock);
}

void kh_platform_set_enabled(kh_platform_t *plat, bool enabled) {
    if (!plat) return;
    EnterCriticalSection(&plat->lock);
    plat->config.enabled = enabled;
    plat->engine->config.enabled = enabled;
    if (!enabled) kh_engine_reset(plat->engine);
    LeaveCriticalSection(&plat->lock);
}

void kh_platform_hide_to_tray(kh_platform_t *plat) {
    if (!plat || !plat->app_hwnd) return;
    ShowWindow(plat->app_hwnd, SW_HIDE);
}

static HANDLE g_single_instance_mutex = NULL;

bool kh_platform_acquire_single_instance(void) {
    HANDLE m;
    if (g_single_instance_mutex) return true;
    m = CreateMutexW(NULL, FALSE, L"Local\\Khiyar_SingleInstance_Mutex_v1");
    if (!m) return true;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowExW(HWND_MESSAGE, NULL, L"KhiyarTrayWindowClass", L"KhiyarTray");
        if (existing) {
            DWORD pid = 0;
            GetWindowThreadProcessId(existing, &pid);
            if (pid) AllowSetForegroundWindow(pid);
            PostMessageW(existing, WM_KH_SHOW_EXISTING, 0, 0);
        }
        CloseHandle(m);
        return false;
    }
    g_single_instance_mutex = m;
    return true;
}

void kh_platform_release_single_instance(void) {
    if (g_single_instance_mutex) {
        CloseHandle(g_single_instance_mutex);
        g_single_instance_mutex = NULL;
    }
}

void kh_platform_show_from_tray(kh_platform_t *plat) {
    if (!plat || !plat->app_hwnd) return;
    ShowWindow(plat->app_hwnd, SW_SHOW);
    ShowWindow(plat->app_hwnd, SW_RESTORE);
    SetForegroundWindow(plat->app_hwnd);
}

void kh_platform_center_window(void *native_window) {
    HWND hwnd = (HWND)native_window;
    RECT wr;
    HMONITOR mon;
    MONITORINFO mi;
    int ww, wh, x, y;
    if (!hwnd || !GetWindowRect(hwnd, &wr)) return;
    mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;
    ww = wr.right - wr.left;
    wh = wr.bottom - wr.top;
    x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - ww) / 2;
    y = mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - wh) / 2;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top)  y = mi.rcWork.top;
    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

#endif /* _WIN32 */

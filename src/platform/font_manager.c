#include "khiyar/font_manager.h"
#include "khiyar/diagnostics.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

static bool file_exists(const char *path) {
    FILE *fp;
    if (!path || path[0] == '\0') return false;
    fp = fopen(path, "rb");
    if (!fp) return false;
    fclose(fp);
    return true;
}

static bool copy_file_binary(const char *src, const char *dst) {
    FILE *in_f, *out_f;
    char buf[8192];
    size_t n;
    in_f = fopen(src, "rb");
    if (!in_f) return false;
    out_f = fopen(dst, "wb");
    if (!out_f) {
        fclose(in_f);
        return false;
    }
    while ((n = fread(buf, 1, sizeof(buf), in_f)) > 0) {
        if (fwrite(buf, 1, n, out_f) != n) {
            fclose(in_f);
            fclose(out_f);
            return false;
        }
    }
    fclose(in_f);
    fclose(out_f);
    return true;
}

static char *read_entire_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    long sz;
    char *buf;
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz < 0 || sz > 32 * 1024 * 1024) { fclose(fp); return NULL; }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    if (sz > 0 && fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    buf[sz] = '\0';
    fclose(fp);
    if (out_len) *out_len = (size_t)sz;
    return buf;
}

static void make_dir_recursive(const char *dir) {
#if defined(_WIN32)
    CreateDirectoryA(dir, NULL);
#else
    mkdir(dir, 0755);
#endif
}

/* Locate Firefox default profile's user.js path from profiles.ini. */
static bool find_firefox_user_js(const char *ff_root, char *out, size_t cap) {
    char ini_path[512];
    FILE *fp;
    char line[256];
    char rel_path[256];
    bool is_rel = true;
    bool found = false;

    rel_path[0] = '\0';
#if defined(_WIN32)
    snprintf(ini_path, sizeof(ini_path), "%s\\profiles.ini", ff_root);
#else
    snprintf(ini_path, sizeof(ini_path), "%s/profiles.ini", ff_root);
#endif
    fp = fopen(ini_path, "rb");
    if (!fp) return false;

    while (fgets(line, (int)sizeof(line), fp)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == '\n')) line[--l] = '\0';
        if (strncmp(line, "Path=", 5) == 0) {
            snprintf(rel_path, sizeof(rel_path), "%s", line + 5);
            found = true;
        } else if (strncmp(line, "IsRelative=", 11) == 0) {
            is_rel = (atoi(line + 11) != 0);
        } else if (strncmp(line, "Default=1", 9) == 0 && found) {
            break;
        }
    }
    fclose(fp);
    if (!found || rel_path[0] == '\0') return false;

#if defined(_WIN32)
    {
        size_t i;
        for (i = 0; rel_path[i]; i++) if (rel_path[i] == '/') rel_path[i] = '\\';
        if (is_rel) snprintf(out, cap, "%s\\%s\\user.js", ff_root, rel_path);
        else snprintf(out, cap, "%s\\user.js", rel_path);
    }
#else
    if (is_rel) snprintf(out, cap, "%s/%s/user.js", ff_root, rel_path);
    else snprintf(out, cap, "%s/user.js", rel_path);
#endif
    return true;
}

static void detect_chromium_current_font(const char *prefs_path, char *out, size_t cap) {
    char *txt = read_entire_file(prefs_path, NULL);
    const char *p;
    out[0] = '\0';
    if (!txt) return;
    p = strstr(txt, "\"Arab\"");
    if (p) {
        p = strchr(p + 6, ':');
        if (p) {
            p++;
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '"') {
                const char *end = strchr(p + 1, '"');
                if (end && (size_t)(end - (p + 1)) < cap) {
                    size_t n = (size_t)(end - (p + 1));
                    memcpy(out, p + 1, n);
                    out[n] = '\0';
                }
            }
        }
    }
    free(txt);
}

static void detect_firefox_current_font(const char *user_js_path, char *out, size_t cap) {
    char *txt = read_entire_file(user_js_path, NULL);
    const char *p;
    out[0] = '\0';
    if (!txt) return;
    p = strstr(txt, "\"font.name.sans-serif.ar\"");
    if (p) {
        p = strchr(p + 25, ',');
        if (p) {
            p = strchr(p, '"');
            if (p) {
                const char *end = strchr(p + 1, '"');
                if (end && (size_t)(end - (p + 1)) < cap) {
                    size_t n = (size_t)(end - (p + 1));
                    memcpy(out, p + 1, n);
                    out[n] = '\0';
                }
            }
        }
    }
    free(txt);
}

int kh_fonts_detect_browsers(const char *backup_dir, kh_browser_target_t *out, int max_targets) {
    int count = 0;
    if (!out || max_targets <= 0) return 0;

    if (backup_dir && backup_dir[0]) make_dir_recursive(backup_dir);

#if defined(_WIN32)
    {
        const char *local_app = getenv("LOCALAPPDATA");
        const char *roam_app = getenv("APPDATA");
        struct {
            kh_browser_kind_t kind;
            const char *id;
            const char *name;
            const char *subpath;
        } defs[] = {
            { KH_BROWSER_CHROME, "chrome", "Google Chrome", "Google\\Chrome\\User Data\\Default\\Preferences" },
            { KH_BROWSER_EDGE,   "edge",   "Microsoft Edge", "Microsoft\\Edge\\User Data\\Default\\Preferences" },
            { KH_BROWSER_BRAVE,  "brave",  "Brave Browser", "BraveSoftware\\Brave-Browser\\User Data\\Default\\Preferences" }
        };
        size_t i;
        if (local_app) {
            for (i = 0; i < sizeof(defs) / sizeof(defs[0]) && count < max_targets; i++) {
                char cfg[512];
                snprintf(cfg, sizeof(cfg), "%s\\%s", local_app, defs[i].subpath);
                if (file_exists(cfg)) {
                    kh_browser_target_t *t = &out[count++];
                    memset(t, 0, sizeof(*t));
                    t->kind = defs[i].kind;
                    snprintf(t->id, sizeof(t->id), "%s", defs[i].id);
                    snprintf(t->display_name, sizeof(t->display_name), "%s", defs[i].name);
                    snprintf(t->config_file, sizeof(t->config_file), "%s", cfg);
                    if (backup_dir) {
                        snprintf(t->backup_file, sizeof(t->backup_file), "%s\\%s.bak", backup_dir, defs[i].id);
                        t->has_backup = file_exists(t->backup_file);
                    }
                    t->detected = true;
                    detect_chromium_current_font(cfg, t->current_font, sizeof(t->current_font));
                }
            }
        }
        if (roam_app && count < max_targets) {
            char ff_root[512], ujs[512];
            snprintf(ff_root, sizeof(ff_root), "%s\\Mozilla\\Firefox", roam_app);
            if (find_firefox_user_js(ff_root, ujs, sizeof(ujs))) {
                kh_browser_target_t *t = &out[count++];
                memset(t, 0, sizeof(*t));
                t->kind = KH_BROWSER_FIREFOX;
                snprintf(t->id, sizeof(t->id), "firefox");
                snprintf(t->display_name, sizeof(t->display_name), "Mozilla Firefox");
                snprintf(t->config_file, sizeof(t->config_file), "%s", ujs);
                if (backup_dir) {
                    snprintf(t->backup_file, sizeof(t->backup_file), "%s\\firefox.bak", backup_dir);
                    t->has_backup = file_exists(t->backup_file);
                }
                t->detected = true;
                detect_firefox_current_font(ujs, t->current_font, sizeof(t->current_font));
            }
        }
    }
#elif defined(__APPLE__)
    {
        const char *home = getenv("HOME");
        struct {
            kh_browser_kind_t kind;
            const char *id;
            const char *name;
            const char *subpath;
        } defs[] = {
            { KH_BROWSER_CHROME, "chrome", "Google Chrome", "Library/Application Support/Google/Chrome/Default/Preferences" },
            { KH_BROWSER_EDGE,   "edge",   "Microsoft Edge", "Library/Application Support/Microsoft Edge/Default/Preferences" },
            { KH_BROWSER_BRAVE,  "brave",  "Brave Browser", "Library/Application Support/BraveSoftware/Brave-Browser/Default/Preferences" }
        };
        size_t i;
        if (home) {
            for (i = 0; i < sizeof(defs) / sizeof(defs[0]) && count < max_targets; i++) {
                char cfg[512];
                snprintf(cfg, sizeof(cfg), "%s/%s", home, defs[i].subpath);
                if (file_exists(cfg)) {
                    kh_browser_target_t *t = &out[count++];
                    memset(t, 0, sizeof(*t));
                    t->kind = defs[i].kind;
                    snprintf(t->id, sizeof(t->id), "%s", defs[i].id);
                    snprintf(t->display_name, sizeof(t->display_name), "%s", defs[i].name);
                    snprintf(t->config_file, sizeof(t->config_file), "%s", cfg);
                    if (backup_dir) {
                        snprintf(t->backup_file, sizeof(t->backup_file), "%s/%s.bak", backup_dir, defs[i].id);
                        t->has_backup = file_exists(t->backup_file);
                    }
                    t->detected = true;
                    detect_chromium_current_font(cfg, t->current_font, sizeof(t->current_font));
                }
            }
            if (count < max_targets) {
                char ff_root[512], ujs[512];
                snprintf(ff_root, sizeof(ff_root), "%s/Library/Application Support/Firefox", home);
                if (find_firefox_user_js(ff_root, ujs, sizeof(ujs))) {
                    kh_browser_target_t *t = &out[count++];
                    memset(t, 0, sizeof(*t));
                    t->kind = KH_BROWSER_FIREFOX;
                    snprintf(t->id, sizeof(t->id), "firefox");
                    snprintf(t->display_name, sizeof(t->display_name), "Mozilla Firefox");
                    snprintf(t->config_file, sizeof(t->config_file), "%s", ujs);
                    if (backup_dir) {
                        snprintf(t->backup_file, sizeof(t->backup_file), "%s/firefox.bak", backup_dir);
                        t->has_backup = file_exists(t->backup_file);
                    }
                    t->detected = true;
                    detect_firefox_current_font(ujs, t->current_font, sizeof(t->current_font));
                }
            }
        }
    }
#else
    {
        const char *home = getenv("HOME");
        struct {
            kh_browser_kind_t kind;
            const char *id;
            const char *name;
            const char *subpath;
        } defs[] = {
            { KH_BROWSER_CHROME,   "chrome",   "Google Chrome", ".config/google-chrome/Default/Preferences" },
            { KH_BROWSER_CHROMIUM, "chromium", "Chromium",      ".config/chromium/Default/Preferences" },
            { KH_BROWSER_BRAVE,    "brave",    "Brave Browser", ".config/BraveSoftware/Brave-Browser/Default/Preferences" }
        };
        size_t i;
        if (home) {
            for (i = 0; i < sizeof(defs) / sizeof(defs[0]) && count < max_targets; i++) {
                char cfg[512];
                snprintf(cfg, sizeof(cfg), "%s/%s", home, defs[i].subpath);
                if (file_exists(cfg)) {
                    kh_browser_target_t *t = &out[count++];
                    memset(t, 0, sizeof(*t));
                    t->kind = defs[i].kind;
                    snprintf(t->id, sizeof(t->id), "%s", defs[i].id);
                    snprintf(t->display_name, sizeof(t->display_name), "%s", defs[i].name);
                    snprintf(t->config_file, sizeof(t->config_file), "%s", cfg);
                    if (backup_dir) {
                        snprintf(t->backup_file, sizeof(t->backup_file), "%s/%s.bak", backup_dir, defs[i].id);
                        t->has_backup = file_exists(t->backup_file);
                    }
                    t->detected = true;
                    detect_chromium_current_font(cfg, t->current_font, sizeof(t->current_font));
                }
            }
            if (count < max_targets) {
                char ff_root[512], ujs[512];
                snprintf(ff_root, sizeof(ff_root), "%s/.mozilla/firefox", home);
                if (find_firefox_user_js(ff_root, ujs, sizeof(ujs))) {
                    kh_browser_target_t *t = &out[count++];
                    memset(t, 0, sizeof(*t));
                    t->kind = KH_BROWSER_FIREFOX;
                    snprintf(t->id, sizeof(t->id), "firefox");
                    snprintf(t->display_name, sizeof(t->display_name), "Mozilla Firefox");
                    snprintf(t->config_file, sizeof(t->config_file), "%s", ujs);
                    if (backup_dir) {
                        snprintf(t->backup_file, sizeof(t->backup_file), "%s/firefox.bak", backup_dir);
                        t->has_backup = file_exists(t->backup_file);
                    }
                    t->detected = true;
                    detect_firefox_current_font(ujs, t->current_font, sizeof(t->current_font));
                }
            }
        }
    }
#endif
    return count;
}

/* Find the matching closing '}' for an opening '{' in a JSON string (respects quoted strings). */
static const char *json_find_matching_brace(const char *open_brace) {
    int depth = 0;
    bool in_str = false;
    const char *p = open_brace;
    while (*p) {
        if (*p == '"' && (p == open_brace || *(p - 1) != '\\')) {
            in_str = !in_str;
        } else if (!in_str) {
            if (*p == '{') depth++;
            else if (*p == '}') {
                depth--;
                if (depth == 0) return p;
            }
        }
        p++;
    }
    return NULL;
}

static bool apply_chromium_font(kh_browser_target_t *t, const char *font_family, char *err, size_t err_cap) {
    size_t len = 0;
    char *json;
    char snippet[512];
    FILE *fp;
    const char *fonts_key;
    const char *webkit_key;
    const char *last_brace;

    if (t->backup_file[0] && !file_exists(t->backup_file)) {
        copy_file_binary(t->config_file, t->backup_file);
        t->has_backup = file_exists(t->backup_file);
    }

    json = read_entire_file(t->config_file, &len);
    if (!json || len < 2) {
        free(json);
        snprintf(err, err_cap, "Could not read Chromium Preferences file");
        return false;
    }

    snprintf(snippet, sizeof(snippet),
             "{\"sansserif\":{\"Arab\":\"%s\",\"Zyyy\":\"%s\"},"
             "\"serif\":{\"Arab\":\"%s\",\"Zyyy\":\"%s\"},"
             "\"standard\":{\"Arab\":\"%s\",\"Zyyy\":\"%s\"}}",
             font_family, font_family, font_family, font_family, font_family, font_family);

    fp = fopen(t->config_file, "wb");
    if (!fp) {
        free(json);
        snprintf(err, err_cap, "Could not write Preferences (close browser first)");
        return false;
    }

    /* Case 1: "fonts":{...} already exists inside webkit.webprefs -> replace that object cleanly. */
    fonts_key = strstr(json, "\"fonts\"");
    if (fonts_key) {
        const char *open_b = strchr(fonts_key + 7, '{');
        const char *close_b = open_b ? json_find_matching_brace(open_b) : NULL;
        if (open_b && close_b) {
            fwrite(json, 1, (size_t)(open_b - json), fp);
            fputs(snippet, fp);
            fwrite(close_b + 1, 1, len - (size_t)((close_b + 1) - json), fp);
            fclose(fp);
            free(json);
            snprintf(t->current_font, sizeof(t->current_font), "%s", font_family);
            kh_diag_log(KH_DIAG_INFO, "fonts", "Updated Chromium fonts for %s -> %s", t->id, font_family);
            return true;
        }
    }

    /* Case 2: "webprefs":{...} exists -> insert "fonts":{...} at start of webprefs object. */
    webkit_key = strstr(json, "\"webprefs\"");
    if (webkit_key) {
        const char *open_b = strchr(webkit_key + 10, '{');
        if (open_b) {
            const char *after = open_b + 1;
            while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
            fwrite(json, 1, (size_t)(open_b + 1 - json), fp);
            fprintf(fp, "\"fonts\":%s%s", snippet, (*after == '}') ? "" : ",");
            fwrite(open_b + 1, 1, len - (size_t)((open_b + 1) - json), fp);
            fclose(fp);
            free(json);
            snprintf(t->current_font, sizeof(t->current_font), "%s", font_family);
            kh_diag_log(KH_DIAG_INFO, "fonts", "Inserted webprefs.fonts for %s -> %s", t->id, font_family);
            return true;
        }
    }

    /* Case 3: Insert top-level "webkit":{"webprefs":{"fonts":...}} before final '}'. */
    last_brace = strrchr(json, '}');
    if (last_brace) {
        fwrite(json, 1, (size_t)(last_brace - json), fp);
        fprintf(fp, ",\"webkit\":{\"webprefs\":{\"fonts\":%s}}}", snippet);
        fclose(fp);
        free(json);
        snprintf(t->current_font, sizeof(t->current_font), "%s", font_family);
        kh_diag_log(KH_DIAG_INFO, "fonts", "Added webkit.webprefs.fonts for %s -> %s", t->id, font_family);
        return true;
    }

    fclose(fp);
    free(json);
    snprintf(err, err_cap, "Malformed Chromium Preferences JSON");
    return false;
}

static bool apply_firefox_font(kh_browser_target_t *t, const char *font_family, char *err, size_t err_cap) {
    char *old_txt = read_entire_file(t->config_file, NULL);
    FILE *fp;

    if (t->backup_file[0] && !file_exists(t->backup_file) && file_exists(t->config_file)) {
        copy_file_binary(t->config_file, t->backup_file);
        t->has_backup = file_exists(t->backup_file);
    }

    fp = fopen(t->config_file, "wb");
    if (!fp) {
        free(old_txt);
        snprintf(err, err_cap, "Could not write Firefox user.js");
        return false;
    }

    if (old_txt) {
        const char *begin = strstr(old_txt, "// BEGIN KHIYAR FONT SETTINGS");
        const char *end = begin ? strstr(begin, "// END KHIYAR FONT SETTINGS") : NULL;
        if (begin && end) {
            const char *after = strchr(end, '\n');
            fwrite(old_txt, 1, (size_t)(begin - old_txt), fp);
            if (after) fputs(after + 1, fp);
        } else {
            fputs(old_txt, fp);
            if (old_txt[0] && old_txt[strlen(old_txt) - 1] != '\n') fputc('\n', fp);
        }
        free(old_txt);
    }

    fprintf(fp,
            "// BEGIN KHIYAR FONT SETTINGS\n"
            "user_pref(\"font.name.sans-serif.ar\", \"%s\");\n"
            "user_pref(\"font.name.serif.ar\", \"%s\");\n"
            "user_pref(\"font.name-list.sans-serif.ar\", \"%s, Tahoma, sans-serif\");\n"
            "user_pref(\"font.name-list.serif.ar\", \"%s, Tahoma, serif\");\n"
            "// END KHIYAR FONT SETTINGS\n",
            font_family, font_family, font_family, font_family);
    fclose(fp);
    snprintf(t->current_font, sizeof(t->current_font), "%s", font_family);
    kh_diag_log(KH_DIAG_INFO, "fonts", "Updated Firefox user.js font -> %s", font_family);
    return true;
}

bool kh_fonts_apply_browser(kh_browser_target_t *target, const char *font_family, char *err_buf, size_t err_cap) {
    if (!target || !font_family || font_family[0] == '\0') return false;
    if (err_buf && err_cap > 0) err_buf[0] = '\0';
    if (target->kind == KH_BROWSER_FIREFOX) {
        return apply_firefox_font(target, font_family, err_buf, err_cap);
    }
    return apply_chromium_font(target, font_family, err_buf, err_cap);
}

bool kh_fonts_restore_browser(kh_browser_target_t *target, char *err_buf, size_t err_cap) {
    if (!target) return false;
    if (err_buf && err_cap > 0) err_buf[0] = '\0';
    if (target->backup_file[0] && file_exists(target->backup_file)) {
        if (!copy_file_binary(target->backup_file, target->config_file)) {
            if (err_buf) snprintf(err_buf, err_cap, "Failed to restore backup file");
            return false;
        }
        remove(target->backup_file);
        target->has_backup = false;
        target->current_font[0] = '\0';
        kh_diag_log(KH_DIAG_INFO, "fonts", "Restored original font backup for %s", target->id);
        return true;
    }
    if (target->kind == KH_BROWSER_FIREFOX && file_exists(target->config_file)) {
        /* Strip Khiyar block from user.js if there was no original user.js backup. */
        char *old_txt = read_entire_file(target->config_file, NULL);
        if (old_txt) {
            const char *begin = strstr(old_txt, "// BEGIN KHIYAR FONT SETTINGS");
            const char *end = begin ? strstr(begin, "// END KHIYAR FONT SETTINGS") : NULL;
            if (begin && end) {
                FILE *fp = fopen(target->config_file, "wb");
                if (fp) {
                    const char *after = strchr(end, '\n');
                    fwrite(old_txt, 1, (size_t)(begin - old_txt), fp);
                    if (after) fputs(after + 1, fp);
                    fclose(fp);
                }
            }
            free(old_txt);
            target->current_font[0] = '\0';
            return true;
        }
    }
    if (err_buf) snprintf(err_buf, err_cap, "No backup found for %s", target->display_name);
    return false;
}

bool kh_fonts_install_vazirmatn_user(const char *assets_fonts_dir, char *msg_buf, size_t msg_cap) {
    static const char *const k_files[] = { "Vazirmatn-Regular.ttf", "Vazirmatn-Medium.ttf" };
    int installed = 0;
    size_t i;
    if (!assets_fonts_dir) return false;

#if defined(_WIN32)
    {
        const char *local_app = getenv("LOCALAPPDATA");
        char dst_dir[512];
        HKEY hkey = NULL;
        if (!local_app) return false;
        snprintf(dst_dir, sizeof(dst_dir), "%s\\Microsoft\\Windows\\Fonts", local_app);
        CreateDirectoryA(dst_dir, NULL);
        RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                      0, KEY_SET_VALUE, &hkey);

        for (i = 0; i < 2; i++) {
            char src[640], dst[640];
            snprintf(src, sizeof(src), "%s\\%s", assets_fonts_dir, k_files[i]);
            snprintf(dst, sizeof(dst), "%s\\%s", dst_dir, k_files[i]);
            if (file_exists(src) && copy_file_binary(src, dst)) {
                wchar_t wdst[640];
                MultiByteToWideChar(CP_UTF8, 0, dst, -1, wdst, 640);
                AddFontResourceW(wdst);
                if (hkey) {
                    const wchar_t *vname = (i == 0) ? L"Vazirmatn Regular (TrueType)"
                                                    : L"Vazirmatn Medium (TrueType)";
                    RegSetValueExW(hkey, vname, 0, REG_SZ, (const BYTE *)wdst,
                                   (DWORD)((wcslen(wdst) + 1) * sizeof(wchar_t)));
                }
                installed++;
            }
        }
        if (hkey) RegCloseKey(hkey);
        if (installed > 0) SendMessageTimeoutW(HWND_BROADCAST, WM_FONTCHANGE, 0, 0, SMTO_ABORTIFHUNG, 100, NULL);
    }
#elif defined(__APPLE__)
    {
        const char *home = getenv("HOME");
        char dst_dir[512];
        if (!home) return false;
        snprintf(dst_dir, sizeof(dst_dir), "%s/Library/Fonts", home);
        mkdir(dst_dir, 0755);
        for (i = 0; i < 2; i++) {
            char src[640], dst[640];
            snprintf(src, sizeof(src), "%s/%s", assets_fonts_dir, k_files[i]);
            snprintf(dst, sizeof(dst), "%s/%s", dst_dir, k_files[i]);
            if (file_exists(src) && copy_file_binary(src, dst)) installed++;
        }
    }
#else
    {
        const char *home = getenv("HOME");
        char dst_dir[512];
        if (!home) return false;
        snprintf(dst_dir, sizeof(dst_dir), "%s/.local/share/fonts", home);
        mkdir(dst_dir, 0755);
        snprintf(dst_dir, sizeof(dst_dir), "%s/.local/share/fonts/khiyar", home);
        mkdir(dst_dir, 0755);
        for (i = 0; i < 2; i++) {
            char src[640], dst[640];
            snprintf(src, sizeof(src), "%s/%s", assets_fonts_dir, k_files[i]);
            snprintf(dst, sizeof(dst), "%s/%s", dst_dir, k_files[i]);
            if (file_exists(src) && copy_file_binary(src, dst)) installed++;
        }
    }
#endif

    if (msg_buf && msg_cap > 0) {
        if (installed > 0) snprintf(msg_buf, msg_cap, "Installed %d Vazirmatn font file(s)", installed);
        else snprintf(msg_buf, msg_cap, "Vazirmatn TTF files not found in assets/fonts");
    }
    return installed > 0;
}

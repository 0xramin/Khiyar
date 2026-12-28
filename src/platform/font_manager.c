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

static bool write_buffer_atomic(const char *path, const char *data, size_t len) {
    char tmp_path[640];
    FILE *fp;
    if (!path || path[0] == '\0' || (!data && len > 0)) return false;
    snprintf(tmp_path, sizeof(tmp_path), "%s.khiyar.tmp", path);
    fp = fopen(tmp_path, "wb");
    if (!fp) return false;
    if (len > 0 && fwrite(data, 1, len, fp) != len) {
        fclose(fp);
        remove(tmp_path);
        return false;
    }
    if (fflush(fp) != 0 || fclose(fp) != 0) {
        remove(tmp_path);
        return false;
    }
#if defined(_WIN32)
    {
        wchar_t wtmp[640], wdst[640];
        if (MultiByteToWideChar(CP_UTF8, 0, tmp_path, -1, wtmp, 640) > 0 &&
            MultiByteToWideChar(CP_UTF8, 0, path, -1, wdst, 640) > 0) {
            if (MoveFileExW(wtmp, wdst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                return true;
            }
        }
        if (MoveFileExA(tmp_path, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        remove(tmp_path);
        return false;
    }
#else
    if (rename(tmp_path, path) == 0) {
        return true;
    }
    remove(tmp_path);
    return false;
#endif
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

#define KH_FONTS_BACKUP_PREFIX "KHIYAR_FONTS_V2:"

static bool save_chromium_fonts_backup(const char *backup_path, const char *json) {
    const char *fonts_key;
    const char *open_b;
    const char *close_b;
    if (!backup_path || backup_path[0] == '\0' || !json) return false;
    fonts_key = strstr(json, "\"fonts\"");
    if (fonts_key) {
        open_b = strchr(fonts_key + 7, '{');
        close_b = open_b ? json_find_matching_brace(open_b) : NULL;
        if (open_b && close_b) {
            size_t obj_len = (size_t)(close_b - open_b + 1);
            size_t pref_len = strlen(KH_FONTS_BACKUP_PREFIX);
            char *buf = (char *)malloc(pref_len + obj_len + 1);
            bool ok;
            if (!buf) return false;
            memcpy(buf, KH_FONTS_BACKUP_PREFIX, pref_len);
            memcpy(buf + pref_len, open_b, obj_len);
            buf[pref_len + obj_len] = '\0';
            ok = write_buffer_atomic(backup_path, buf, pref_len + obj_len);
            free(buf);
            return ok;
        }
    }
    {
        const char *none_str = KH_FONTS_BACKUP_PREFIX "NONE";
        return write_buffer_atomic(backup_path, none_str, strlen(none_str));
    }
}

static bool patch_chromium_fonts_json(const char *json, size_t len, const char *snippet,
                                      char **out_buf, size_t *out_len) {
    const char *fonts_key;
    const char *webkit_key;
    const char *last_brace;
    size_t snip_len = strlen(snippet);
    char *buf;
    size_t pos = 0;

    /* Case 1: "fonts":{...} already exists -> replace ONLY that object cleanly. */
    fonts_key = strstr(json, "\"fonts\"");
    if (fonts_key) {
        const char *open_b = strchr(fonts_key + 7, '{');
        const char *close_b = open_b ? json_find_matching_brace(open_b) : NULL;
        if (open_b && close_b) {
            size_t head = (size_t)(open_b - json);
            size_t tail = len - (size_t)((close_b + 1) - json);
            buf = (char *)malloc(head + snip_len + tail + 1);
            if (!buf) return false;
            memcpy(buf + pos, json, head); pos += head;
            memcpy(buf + pos, snippet, snip_len); pos += snip_len;
            memcpy(buf + pos, close_b + 1, tail); pos += tail;
            buf[pos] = '\0';
            *out_buf = buf;
            *out_len = pos;
            return true;
        }
    }

    /* Case 2: "webprefs":{...} exists -> insert "fonts":{...} at start of webprefs object. */
    webkit_key = strstr(json, "\"webprefs\"");
    if (webkit_key) {
        const char *open_b = strchr(webkit_key + 10, '{');
        if (open_b) {
            const char *after = open_b + 1;
            const char *comma;
            size_t head = (size_t)((open_b + 1) - json);
            size_t tail = len - head;
            char ins[640];
            size_t ins_len;
            while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
            comma = (*after == '}') ? "" : ",";
            snprintf(ins, sizeof(ins), "\"fonts\":%s%s", snippet, comma);
            ins_len = strlen(ins);
            buf = (char *)malloc(head + ins_len + tail + 1);
            if (!buf) return false;
            memcpy(buf + pos, json, head); pos += head;
            memcpy(buf + pos, ins, ins_len); pos += ins_len;
            memcpy(buf + pos, open_b + 1, tail); pos += tail;
            buf[pos] = '\0';
            *out_buf = buf;
            *out_len = pos;
            return true;
        }
    }

    /* Case 3: Insert top-level "webkit":{"webprefs":{"fonts":...}} before final '}'. */
    last_brace = strrchr(json, '}');
    if (last_brace) {
        size_t head = (size_t)(last_brace - json);
        char ins[700];
        size_t ins_len;
        snprintf(ins, sizeof(ins), ",\"webkit\":{\"webprefs\":{\"fonts\":%s}}}", snippet);
        ins_len = strlen(ins);
        buf = (char *)malloc(head + ins_len + 1);
        if (!buf) return false;
        memcpy(buf + pos, json, head); pos += head;
        memcpy(buf + pos, ins, ins_len); pos += ins_len;
        buf[pos] = '\0';
        *out_buf = buf;
        *out_len = pos;
        return true;
    }

    return false;
}

static bool remove_chromium_fonts_key(const char *json, size_t len, char **out_buf, size_t *out_len) {
    const char *fonts_key = strstr(json, "\"fonts\"");
    const char *open_b;
    const char *close_b;
    const char *del_start;
    const char *del_end;
    const char *after;
    char *buf;
    size_t head, tail;

    if (!fonts_key) {
        buf = (char *)malloc(len + 1);
        if (!buf) return false;
        memcpy(buf, json, len);
        buf[len] = '\0';
        *out_buf = buf;
        *out_len = len;
        return true;
    }
    open_b = strchr(fonts_key + 7, '{');
    close_b = open_b ? json_find_matching_brace(open_b) : NULL;
    if (!open_b || !close_b) return false;

    del_start = fonts_key;
    del_end = close_b + 1;

    after = del_end;
    while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
    if (*after == ',') {
        del_end = after + 1;
    } else {
        const char *before = del_start;
        while (before > json &&
               (*(before - 1) == ' ' || *(before - 1) == '\t' ||
                *(before - 1) == '\r' || *(before - 1) == '\n')) {
            before--;
        }
        if (before > json && *(before - 1) == ',') {
            del_start = before - 1;
        }
    }

    head = (size_t)(del_start - json);
    tail = len - (size_t)(del_end - json);
    buf = (char *)malloc(head + tail + 1);
    if (!buf) return false;
    memcpy(buf, json, head);
    memcpy(buf + head, del_end, tail);
    buf[head + tail] = '\0';
    *out_buf = buf;
    *out_len = head + tail;
    return true;
}

static bool apply_chromium_font(kh_browser_target_t *t, const char *font_family, char *err, size_t err_cap) {
    size_t len = 0, out_len = 0;
    char *json;
    char *patched = NULL;
    char snippet[512];

    json = read_entire_file(t->config_file, &len);
    if (!json || len < 2) {
        free(json);
        snprintf(err, err_cap, "Could not read Chromium Preferences file");
        return false;
    }

    if (t->backup_file[0] && !file_exists(t->backup_file)) {
        if (save_chromium_fonts_backup(t->backup_file, json)) {
            t->has_backup = true;
        }
    }

    snprintf(snippet, sizeof(snippet),
             "{\"sansserif\":{\"Arab\":\"%s\",\"Zyyy\":\"%s\"},"
             "\"serif\":{\"Arab\":\"%s\",\"Zyyy\":\"%s\"},"
             "\"standard\":{\"Arab\":\"%s\",\"Zyyy\":\"%s\"}}",
             font_family, font_family, font_family, font_family, font_family, font_family);

    if (!patch_chromium_fonts_json(json, len, snippet, &patched, &out_len)) {
        free(json);
        snprintf(err, err_cap, "Malformed Chromium Preferences JSON");
        return false;
    }
    free(json);

    if (!write_buffer_atomic(t->config_file, patched, out_len)) {
        free(patched);
        snprintf(err, err_cap, "Could not write Preferences (close browser first)");
        return false;
    }
    free(patched);
    snprintf(t->current_font, sizeof(t->current_font), "%s", font_family);
    kh_diag_log(KH_DIAG_INFO, "fonts", "Updated Chromium fonts atomically for %s -> %s", t->id, font_family);
    return true;
}

static bool restore_chromium_font(kh_browser_target_t *t, char *err, size_t err_cap) {
    size_t live_len = 0, out_len = 0;
    char *bak;
    char *live_json;
    char *restored = NULL;
    char *orig_fonts_val = NULL;
    bool remove_key = false;

    bak = read_entire_file(t->backup_file, NULL);
    if (!bak) {
        if (err) snprintf(err, err_cap, "Failed to read font backup file");
        return false;
    }

    if (strncmp(bak, KH_FONTS_BACKUP_PREFIX, strlen(KH_FONTS_BACKUP_PREFIX)) == 0) {
        const char *val = bak + strlen(KH_FONTS_BACKUP_PREFIX);
        if (strcmp(val, "NONE") == 0) {
            remove_key = true;
        } else {
            orig_fonts_val = (char *)malloc(strlen(val) + 1);
            if (orig_fonts_val) strcpy(orig_fonts_val, val);
        }
    } else {
        /* Legacy full-file backup: extract ONLY its "fonts" object so newer Preferences stay intact. */
        const char *fk = strstr(bak, "\"fonts\"");
        const char *ob = fk ? strchr(fk + 7, '{') : NULL;
        const char *cb = ob ? json_find_matching_brace(ob) : NULL;
        if (ob && cb) {
            size_t olen = (size_t)(cb - ob + 1);
            orig_fonts_val = (char *)malloc(olen + 1);
            if (orig_fonts_val) {
                memcpy(orig_fonts_val, ob, olen);
                orig_fonts_val[olen] = '\0';
            }
        } else {
            remove_key = true;
        }
    }
    free(bak);

    live_json = read_entire_file(t->config_file, &live_len);
    if (!live_json || live_len < 2) {
        free(orig_fonts_val);
        free(live_json);
        if (err) snprintf(err, err_cap, "Could not read live Chromium Preferences");
        return false;
    }

    {
        bool ok;
        if (remove_key) {
            ok = remove_chromium_fonts_key(live_json, live_len, &restored, &out_len);
        } else if (orig_fonts_val) {
            ok = patch_chromium_fonts_json(live_json, live_len, orig_fonts_val, &restored, &out_len);
        } else {
            ok = false;
        }
        free(orig_fonts_val);
        free(live_json);
        if (!ok || !restored) {
            free(restored);
            if (err) snprintf(err, err_cap, "Failed to surgically restore Chromium fonts");
            return false;
        }
    }

    if (!write_buffer_atomic(t->config_file, restored, out_len)) {
        free(restored);
        if (err) snprintf(err, err_cap, "Failed to atomically write Preferences (close browser first)");
        return false;
    }
    free(restored);
    remove(t->backup_file);
    t->has_backup = false;
    detect_chromium_current_font(t->config_file, t->current_font, sizeof(t->current_font));
    kh_diag_log(KH_DIAG_INFO, "fonts", "Surgically restored Chromium fonts for %s", t->id);
    return true;
}

static bool apply_firefox_font(kh_browser_target_t *t, const char *font_family, char *err, size_t err_cap) {
    char *old_txt = read_entire_file(t->config_file, NULL);
    char block[1024];
    size_t old_len = old_txt ? strlen(old_txt) : 0;
    size_t block_len;
    char *out_buf;
    size_t pos = 0;

    if (t->backup_file[0] && !file_exists(t->backup_file)) {
        const char *marker = KH_FONTS_BACKUP_PREFIX "FIREFOX";
        if (write_buffer_atomic(t->backup_file, marker, strlen(marker))) {
            t->has_backup = true;
        }
    }

    snprintf(block, sizeof(block),
             "// BEGIN KHIYAR FONT SETTINGS\n"
             "user_pref(\"font.name.sans-serif.ar\", \"%s\");\n"
             "user_pref(\"font.name.serif.ar\", \"%s\");\n"
             "user_pref(\"font.name-list.sans-serif.ar\", \"%s, Tahoma, sans-serif\");\n"
             "user_pref(\"font.name-list.serif.ar\", \"%s, Tahoma, serif\");\n"
             "// END KHIYAR FONT SETTINGS\n",
             font_family, font_family, font_family, font_family);
    block_len = strlen(block);

    out_buf = (char *)malloc(old_len + block_len + 4);
    if (!out_buf) {
        free(old_txt);
        snprintf(err, err_cap, "Out of memory");
        return false;
    }

    if (old_txt) {
        const char *begin = strstr(old_txt, "// BEGIN KHIYAR FONT SETTINGS");
        const char *end = begin ? strstr(begin, "// END KHIYAR FONT SETTINGS") : NULL;
        if (begin && end) {
            const char *after = strchr(end, '\n');
            size_t head = (size_t)(begin - old_txt);
            memcpy(out_buf + pos, old_txt, head); pos += head;
            if (after) {
                size_t tail = strlen(after + 1);
                memcpy(out_buf + pos, after + 1, tail); pos += tail;
            }
        } else {
            memcpy(out_buf + pos, old_txt, old_len); pos += old_len;
            if (pos > 0 && out_buf[pos - 1] != '\n') out_buf[pos++] = '\n';
        }
        free(old_txt);
    }

    memcpy(out_buf + pos, block, block_len);
    pos += block_len;
    out_buf[pos] = '\0';

    if (!write_buffer_atomic(t->config_file, out_buf, pos)) {
        free(out_buf);
        snprintf(err, err_cap, "Could not write Firefox user.js");
        return false;
    }
    free(out_buf);
    snprintf(t->current_font, sizeof(t->current_font), "%s", font_family);
    kh_diag_log(KH_DIAG_INFO, "fonts", "Updated Firefox user.js atomically -> %s", font_family);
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
    if (target->kind != KH_BROWSER_FIREFOX) {
        if (target->backup_file[0] && file_exists(target->backup_file)) {
            return restore_chromium_font(target, err_buf, err_cap);
        }
        if (err_buf) snprintf(err_buf, err_cap, "No backup found for %s", target->display_name);
        return false;
    }
    if (file_exists(target->config_file)) {
        /* Surgically strip ONLY the Khiyar block from current user.js so newer user prefs survive. */
        char *old_txt = read_entire_file(target->config_file, NULL);
        if (old_txt) {
            const char *begin = strstr(old_txt, "// BEGIN KHIYAR FONT SETTINGS");
            const char *end = begin ? strstr(begin, "// END KHIYAR FONT SETTINGS") : NULL;
            if (begin && end) {
                const char *after = strchr(end, '\n');
                size_t head = (size_t)(begin - old_txt);
                size_t tail = after ? strlen(after + 1) : 0;
                char *clean = (char *)malloc(head + tail + 1);
                if (clean) {
                    memcpy(clean, old_txt, head);
                    if (tail > 0) memcpy(clean + head, after + 1, tail);
                    clean[head + tail] = '\0';
                    write_buffer_atomic(target->config_file, clean, head + tail);
                    free(clean);
                }
            }
            free(old_txt);
            if (target->backup_file[0]) remove(target->backup_file);
            target->has_backup = false;
            target->current_font[0] = '\0';
            kh_diag_log(KH_DIAG_INFO, "fonts", "Surgically removed Khiyar block from Firefox user.js");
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

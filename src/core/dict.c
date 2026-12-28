#include "khiyar/dict.h"
#include "khiyar/utf8.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t fnv1a_hash(const char *s) {
    uint32_t h = 2166136261u;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        h ^= (uint32_t)(*p++);
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static char *kh_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

static size_t next_pow2(size_t n) {
    size_t p = 1024;
    while (p < n) p <<= 1;
    return p;
}

static void normalize_key_for_dict(const char *word, uint32_t flags, char *out, size_t cap) {
    char tmp[256];
    if (flags & (KH_WORD_FA | KH_WORD_USER_FA)) {
        kh_normalize_persian(word, out, cap, true);
    } else if (flags & (KH_WORD_EN | KH_WORD_TECH | KH_WORD_USER_EN)) {
        kh_ascii_tolower(word, out, cap);
    } else {
        /* Mixed / ignore lookup: normalize both Persian variants and ASCII case. */
        kh_normalize_persian(word, tmp, sizeof(tmp), true);
        kh_ascii_tolower(tmp, out, cap);
    }
}

bool kh_dict_init(kh_dict_t *dict, size_t initial_capacity) {
    if (!dict) return false;
    memset(dict, 0, sizeof(*dict));
    dict->capacity = next_pow2(initial_capacity);
    dict->slots = (kh_dict_entry_t *)calloc(dict->capacity, sizeof(kh_dict_entry_t));
    if (!dict->slots) {
        dict->capacity = 0;
        return false;
    }
    return true;
}

void kh_dict_free(kh_dict_t *dict) {
    size_t i;
    if (!dict) return;
    if (dict->slots) {
        for (i = 0; i < dict->capacity; i++) {
            free(dict->slots[i].key);
        }
        free(dict->slots);
    }
    memset(dict, 0, sizeof(*dict));
}

static bool kh_dict_grow(kh_dict_t *dict) {
    size_t new_cap = dict->capacity * 2;
    kh_dict_entry_t *new_slots = (kh_dict_entry_t *)calloc(new_cap, sizeof(kh_dict_entry_t));
    size_t i;
    if (!new_slots) return false;

    for (i = 0; i < dict->capacity; i++) {
        kh_dict_entry_t *e = &dict->slots[i];
        if (!e->key) continue;
        size_t idx = (size_t)(e->hash & (uint32_t)(new_cap - 1));
        while (new_slots[idx].key) {
            idx = (idx + 1) & (new_cap - 1);
        }
        new_slots[idx] = *e;
    }
    free(dict->slots);
    dict->slots = new_slots;
    dict->capacity = new_cap;
    return true;
}

bool kh_dict_add(kh_dict_t *dict, const char *word, uint32_t flags, uint32_t rank) {
    char norm[256];
    uint32_t h;
    size_t idx;
    if (!dict || !dict->slots || !word || word[0] == '\0') return false;

    normalize_key_for_dict(word, flags, norm, sizeof(norm));
    if (norm[0] == '\0') return false;

    if ((dict->count + 1) * 10 >= dict->capacity * 7) {
        if (!kh_dict_grow(dict)) return false;
    }

    h = fnv1a_hash(norm);
    idx = (size_t)(h & (uint32_t)(dict->capacity - 1));
    while (dict->slots[idx].key) {
        if (dict->slots[idx].hash == h && strcmp(dict->slots[idx].key, norm) == 0) {
            uint32_t prev_flags = dict->slots[idx].flags;
            dict->slots[idx].flags |= flags;
            if (!(prev_flags & KH_WORD_FA) && (flags & KH_WORD_FA)) dict->fa_count++;
            if (!(prev_flags & KH_WORD_EN) && (flags & KH_WORD_EN)) dict->en_count++;
            if ((flags & KH_WORD_FA) && rank > 0 &&
                (dict->slots[idx].fa_rank == 0 || rank < dict->slots[idx].fa_rank)) {
                dict->slots[idx].fa_rank = rank;
            }
            if ((flags & KH_WORD_EN) && rank > 0 &&
                (dict->slots[idx].en_rank == 0 || rank < dict->slots[idx].en_rank)) {
                dict->slots[idx].en_rank = rank;
            }
            return true;
        }
        idx = (idx + 1) & (dict->capacity - 1);
    }

    dict->slots[idx].key = kh_strdup(norm);
    if (!dict->slots[idx].key) return false;
    dict->slots[idx].hash = h;
    dict->slots[idx].flags = flags;
    dict->slots[idx].fa_rank = (flags & KH_WORD_FA) ? rank : 0;
    dict->slots[idx].en_rank = (flags & KH_WORD_EN) ? rank : 0;
    dict->count++;
    if (flags & KH_WORD_FA) dict->fa_count++;
    if (flags & KH_WORD_EN) dict->en_count++;
    return true;
}

void kh_dict_clear_flag(kh_dict_t *dict, const char *word, uint32_t flag) {
    char norm[256];
    uint32_t h;
    size_t idx;
    if (!dict || !dict->slots || !word || word[0] == '\0') return;

    normalize_key_for_dict(word, 0, norm, sizeof(norm));
    h = fnv1a_hash(norm);
    idx = (size_t)(h & (uint32_t)(dict->capacity - 1));
    while (dict->slots[idx].key) {
        if (dict->slots[idx].hash == h && strcmp(dict->slots[idx].key, norm) == 0) {
            dict->slots[idx].flags &= ~flag;
            return;
        }
        idx = (idx + 1) & (dict->capacity - 1);
    }
}

void kh_dict_clear_all_flag(kh_dict_t *dict, uint32_t flag) {
    size_t i;
    if (!dict || !dict->slots) return;
    for (i = 0; i < dict->capacity; i++) {
        if (dict->slots[i].key) {
            dict->slots[i].flags &= ~flag;
        }
    }
}

bool kh_dict_lookup(const kh_dict_t *dict, const char *word, kh_dict_info_t *out_info) {
    char norm[256];
    uint32_t h;
    size_t idx;
    if (!dict || !dict->slots || !word || word[0] == '\0') return false;

    normalize_key_for_dict(word, 0, norm, sizeof(norm));
    if (norm[0] == '\0') return false;

    h = fnv1a_hash(norm);
    idx = (size_t)(h & (uint32_t)(dict->capacity - 1));
    while (dict->slots[idx].key) {
        if (dict->slots[idx].hash == h && strcmp(dict->slots[idx].key, norm) == 0) {
            if (out_info) {
                out_info->flags = dict->slots[idx].flags;
                out_info->fa_rank = dict->slots[idx].fa_rank;
                out_info->en_rank = dict->slots[idx].en_rank;
            }
            return true;
        }
        idx = (idx + 1) & (dict->capacity - 1);
    }
    return false;
}

static bool has_fa_flag(const kh_dict_t *dict, const char *stem, kh_dict_info_t *out_info) {
    kh_dict_info_t info;
    if (kh_utf8_char_count(stem) < 2) return false;
    if (kh_dict_lookup(dict, stem, &info) && (info.flags & (KH_WORD_FA | KH_WORD_USER_FA))) {
        if (out_info) {
            *out_info = info;
            /* Slightly demote inferred rank relative to exact matches. */
            if (out_info->fa_rank > 0) out_info->fa_rank += 4000;
        }
        return true;
    }
    return false;
}

bool kh_dict_lookup_fa_morph(const kh_dict_t *dict, const char *fa_word, kh_dict_info_t *out_info) {
    static const char *const k_prefixes[] = {
        "نمی\xE2\x80\x8C", "می\xE2\x80\x8C", "نمی", "می", "بی\xE2\x80\x8C", "نا"
    };
    static const char *const k_suffixes[] = {
        "هایشان", "هایتان", "هایمان", "هایش", "هایت", "هایم", "هایی", "های", "ها",
        "ترین", "تری", "تر",
        "شان", "تان", "مان",
        "اند", "اید", "ایم", "ام", "ات", "اش",
        "یم", "ید", "ند", "م", "ت", "ش", "ی"
    };
    char norm[256];
    size_t nlen;
    size_t i, j;

    if (!dict || !fa_word || fa_word[0] == '\0') return false;
    if (kh_dict_lookup(dict, fa_word, out_info)) {
        if (out_info && (out_info->flags & (KH_WORD_FA | KH_WORD_USER_FA))) return true;
    }

    kh_normalize_persian(fa_word, norm, sizeof(norm), true);
    nlen = strlen(norm);
    if (kh_utf8_char_count(norm) < 3) return false;

    /* 1. Try stripping a suffix (with optional preceding ZWNJ). */
    for (i = 0; i < sizeof(k_suffixes) / sizeof(k_suffixes[0]); i++) {
        size_t slen = strlen(k_suffixes[i]);
        if (nlen > slen && strcmp(norm + nlen - slen, k_suffixes[i]) == 0) {
            char stem[256];
            size_t base_len = nlen - slen;
            /* Strip optional ZWNJ (E2 80 8C) right before suffix. */
            if (base_len >= 3 &&
                (unsigned char)norm[base_len - 3] == 0xE2 &&
                (unsigned char)norm[base_len - 2] == 0x80 &&
                (unsigned char)norm[base_len - 1] == 0x8C) {
                base_len -= 3;
            }
            if (base_len > 0 && base_len < sizeof(stem)) {
                memcpy(stem, norm, base_len);
                stem[base_len] = '\0';
                /* Require >= 3 chars for single-letter suffix stripping to avoid false positives. */
                if ((kh_utf8_char_count(k_suffixes[i]) > 1 || kh_utf8_char_count(stem) >= 3) &&
                    has_fa_flag(dict, stem, out_info)) {
                    return true;
                }
            }
        }
    }

    /* 2. Try stripping a prefix, optionally combined with a suffix. */
    for (i = 0; i < sizeof(k_prefixes) / sizeof(k_prefixes[0]); i++) {
        size_t plen = strlen(k_prefixes[i]);
        if (nlen > plen && strncmp(norm, k_prefixes[i], plen) == 0) {
            const char *rest = norm + plen;
            size_t rlen = nlen - plen;
            if (kh_utf8_char_count(rest) >= 3 && has_fa_flag(dict, rest, out_info)) {
                return true;
            }
            for (j = 0; j < sizeof(k_suffixes) / sizeof(k_suffixes[0]); j++) {
                size_t slen = strlen(k_suffixes[j]);
                if (rlen > slen && strcmp(rest + rlen - slen, k_suffixes[j]) == 0) {
                    char stem[256];
                    size_t base_len = rlen - slen;
                    if (base_len >= 3 &&
                        (unsigned char)rest[base_len - 3] == 0xE2 &&
                        (unsigned char)rest[base_len - 2] == 0x80 &&
                        (unsigned char)rest[base_len - 1] == 0x8C) {
                        base_len -= 3;
                    }
                    if (base_len > 0 && base_len < sizeof(stem)) {
                        memcpy(stem, rest, base_len);
                        stem[base_len] = '\0';
                        if (kh_utf8_char_count(stem) >= 3 && has_fa_flag(dict, stem, out_info)) {
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

size_t kh_dict_load_file(kh_dict_t *dict, const char *path, uint32_t flags, bool line_order_is_rank) {
    FILE *fp;
    char line[512];
    size_t loaded = 0;
    uint32_t seq = 0;
    if (!dict || !path) return 0;

    fp = fopen(path, "rb");
    if (!fp) return 0;

    while (fgets(line, (int)sizeof(line), fp)) {
        char *p = line;
        char *sep;
        uint32_t rank = 0;

        /* Skip UTF-8 BOM on first line. */
        if (seq == 0 && (unsigned char)p[0] == 0xEF &&
            (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
            p += 3;
        }
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '\r' || *p == '\n' || *p == '#') continue;

        /* Strip trailing newline/whitespace. */
        {
            size_t len = strlen(p);
            while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == '\n' ||
                               p[len - 1] == ' ' || p[len - 1] == '\t')) {
                p[--len] = '\0';
            }
        }
        /* Support Lilak hunspell affix syntax (word/flags) or frequency tab (word\trank). */
        sep = strpbrk(p, "\t /");
        if (sep) {
            if (*sep == '\t' || *sep == ' ') {
                const char *r = sep + 1;
                while (*r == ' ' || *r == '\t') r++;
                if (*r >= '0' && *r <= '9') {
                    rank = (uint32_t)strtoul(r, NULL, 10);
                }
            }
            *sep = '\0';
        }
        if (*p == '\0') continue;
        seq++;
        if (rank == 0 && line_order_is_rank) rank = seq;

        if (kh_dict_add(dict, p, flags, rank)) {
            loaded++;
        }
    }
    fclose(fp);
    return loaded;
}

void kh_dict_load_builtin_seed(kh_dict_t *dict) {
    static const char *const k_fa_seed[] = {
        "سلام", "خوبی", "خوبم", "خوب", "بد", "ممنون", "مرسی", "تشکر", "لطفا", "بله", "نه",
        "آره", "آری", "خیلی", "خیار", "دیار", "ایران", "تهران", "فارسی", "انگلیسی", "زبان",
        "برنامه", "کد", "کامپیوتر", "لینوکس", "ویندوز", "مک", "کیبورد", "تایپ", "متن", "کلمه",
        "کتاب", "خانه", "مدرسه", "دانشگاه", "دوست", "خانواده", "پدر", "مادر", "برادر", "خواهر",
        "من", "تو", "او", "ما", "شما", "آنها", "این", "آن", "همه", "هیچ", "چند", "چه", "کی", "کجا",
        "چرا", "چطور", "چجوری", "وقتی", "اگر", "اگه", "ولی", "اما", "چون", "برای", "واسه", "درباره",
        "است", "هست", "نیست", "بود", "شد", "شود", "می", "نمی", "باید", "نباید", "می‌شود", "می‌کنم",
        "می‌خواهم", "می‌خوام", "می‌روم", "می‌دانم", "نمی‌دانم", "دارم", "داری", "دارد", "داریم",
        "گفت", "گفتم", "کرد", "کردم", "رفت", "رفتم", "آمد", "آمدم", "دید", "دیدم", "داد", "دادم",
        "کار", "روز", "شب", "صبح", "عصر", "امروز", "فردا", "دیروز", "الان", "حالا", "بعدا", "قبلا",
        "زمان", "ساعت", "دقیقه", "ثانیه", "سال", "ماه", "هفته", "آب", "نان", "غذا", "چای", "قهوه",
        "زیبا", "بزرگ", "کوچک", "جدید", "قدیمی", "سریع", "آسان", "سخت", "مهم", "جالب", "عالی",
        "درست", "غلط", "شروع", "پایان", "ادامه", "تست", "آزمایش", "نسخه", "فایل", "پوشه", "تنظیمات",
        "صفحه", "پنجره", "دکمه", "فونت", "رنگ", "روشن", "تاریک", "تیره", "سیستم", "پروژه", "ساخت",
        "نصب", "اجرا", "خطا", "موفق", "ناموفق", "ذخیره", "حذف", "اضافه", "ویرایش", "جستجو",
        "باز", "بسته", "تبدیل", "خودکار", "دستی", "هوشمند", "ساده", "کامل", "بهتر", "بهترین",
        "کمک", "سوال", "جواب", "پاسخ", "پیام", "ارسال", "دریافت", "دانلود", "آپلود", "لینک",
        "شماره", "نام", "اسم", "عنوان", "توضیح", "مثال", "نمونه", "فهرست", "لیست", "جدول",
        "یکی", "دو", "سه", "چهار", "پنج", "شش", "هفت", "هشت", "نه", "ده", "صد", "هزار"
    };
    static const char *const k_en_seed[] = {
        "the", "be", "to", "of", "and", "a", "in", "that", "have", "it", "for", "not", "on", "with",
        "he", "as", "you", "do", "at", "this", "but", "his", "by", "from", "they", "we", "say", "her",
        "she", "or", "an", "will", "my", "one", "all", "would", "there", "their", "what", "so", "up",
        "out", "if", "about", "who", "get", "which", "go", "me", "when", "make", "can", "like", "time",
        "no", "just", "him", "know", "take", "people", "into", "year", "your", "good", "some", "could",
        "them", "see", "other", "than", "then", "now", "look", "only", "come", "its", "over", "think",
        "also", "back", "after", "use", "two", "how", "our", "work", "first", "well", "way", "even",
        "new", "want", "because", "any", "these", "give", "day", "most", "us", "hello", "world",
        "yes", "please", "thanks", "thank", "sorry", "ok", "okay", "help", "test", "code", "file",
        "open", "close", "save", "edit", "view", "run", "build", "start", "stop", "check", "update",
        "install", "remove", "delete", "create", "read", "write", "search", "find", "replace",
        "window", "linux", "windows", "macos", "apple", "persian", "english", "keyboard", "layout",
        "language", "settings", "theme", "light", "dark", "system", "auto", "manual", "fast", "clean",
        "error", "warning", "info", "debug", "release", "version", "project", "name", "user", "home",
        "data", "config", "default", "custom", "enable", "disable", "true", "false", "null", "void"
    };
    static const char *const k_tech_seed[] = {
        "git", "github", "gitlab", "commit", "push", "pull", "clone", "branch", "merge", "rebase",
        "cmake", "ninja", "make", "gcc", "clang", "msvc", "mingw", "llvm", "gdb", "lldb", "valgrind",
        "c99", "c11", "cpp", "rust", "cargo", "python", "pip", "node", "npm", "npx", "yarn", "pnpm",
        "docker", "podman", "kubectl", "helm", "nginx", "redis", "postgres", "mysql", "sqlite",
        "http", "https", "tcp", "udp", "dns", "ssh", "scp", "ftp", "tls", "ssl", "vpn", "vps",
        "api", "rest", "grpc", "graphql", "json", "yaml", "toml", "xml", "html", "css", "svg", "pdf",
        "utf8", "ascii", "unicode", "zwnj", "rtl", "ltr", "bidi", "ibus", "fcitx", "wayland", "x11",
        "evdev", "uinput", "win32", "cocoa", "cui", "gui", "cli", "tui", "sdk", "ide", "vim", "nvim",
        "sudo", "chmod", "chown", "grep", "awk", "sed", "curl", "wget", "tar", "zip", "unzip", "ls",
        "cd", "pwd", "mkdir", "rmdir", "cp", "mv", "rm", "cat", "less", "head", "tail", "ps", "kill",
        "top", "htop", "df", "du", "man", "echo", "env", "export", "source", "bash", "zsh", "fish",
        "int", "char", "bool", "float", "double", "struct", "enum", "typedef", "const", "static",
        "extern", "return", "sizeof", "malloc", "calloc", "realloc", "free", "memcpy", "memset",
        "printf", "snprintf", "strlen", "strcmp", "strncmp", "fopen", "fclose", "stdint", "stdbool",
        "ui", "ux", "ai", "ml", "dl", "llm", "rag", "nlp", "ocr", "tts", "vr", "ar", "xr", "iot",
        "os", "db", "ci", "cd", "pr", "mr", "qa", "js", "ts", "jsx", "tsx", "py", "rb", "rs", "cs",
        "kt", "php", "sql", "vue", "svelte", "wasm", "pwa", "seo", "cdn", "cors", "csrf", "xss",
        "dom", "jwt", "oauth", "sso", "mfa", "otp", "rsa", "aes", "sha", "md5", "uuid", "guid",
        "url", "uri", "ip", "ipv4", "ipv6", "lan", "wan", "mac", "nat", "dhcp", "smtp", "imap",
        "cpu", "gpu", "ram", "rom", "ssd", "hdd", "nvme", "usb", "hdmi", "bios", "uefi", "wsl", "vm",
        "rgb", "rgba", "hsl", "hex", "oklch", "dpi", "fps", "vsync", "png", "jpg", "jpeg", "webp",
        "gif", "ico", "bmp", "ttf", "otf", "woff", "mp3", "mp4", "mkv", "wav", "csv", "tsv", "txt",
        "md", "doc", "docx", "xlsx", "exe", "dll", "so", "dylib", "apk", "ipa", "dmg", "iso", "msi",
        "cab", "deb", "rpm", "pkg", "src", "dst", "dir", "cfg", "conf", "ini", "var", "tmp", "bin",
        "lib", "obj", "dev", "prod", "ctx", "buf", "len", "cap", "idx", "ptr", "str", "fmt", "err",
        "id", "uid", "pid", "tid", "fd", "io", "eof", "crlf", "lf", "k8s", "aws", "gcp", "sre",
        "orm", "crud", "mvc", "mvvm", "oop", "ast", "jit", "aot", "gc", "raii", "simd", "avx", "sse",
        "neon", "lto", "asan", "ubsan", "repo", "diff", "patch", "stash", "tag", "qt", "gtk", "sdl",
        "glfw", "opengl", "vulkan", "d3d", "gdi", "dwm", "uia", "hwnd", "dotnet", "jdk", "jvm",
        "khiyar"
    };
    size_t i;
    for (i = 0; i < sizeof(k_fa_seed) / sizeof(k_fa_seed[0]); i++) {
        kh_dict_add(dict, k_fa_seed[i], KH_WORD_FA, (uint32_t)(i + 1));
    }
    for (i = 0; i < sizeof(k_en_seed) / sizeof(k_en_seed[0]); i++) {
        kh_dict_add(dict, k_en_seed[i], KH_WORD_EN, (uint32_t)(i + 1));
    }
    for (i = 0; i < sizeof(k_tech_seed) / sizeof(k_tech_seed[0]); i++) {
        kh_dict_add(dict, k_tech_seed[i], KH_WORD_EN | KH_WORD_TECH, (uint32_t)(i + 1));
    }
}

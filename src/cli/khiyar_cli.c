#include "khiyar/config.h"
#include "khiyar/dict.h"
#include "khiyar/engine.h"
#include "khiyar/keymap.h"
#include "khiyar/platform.h"

#include <stdio.h>
#include <string.h>

static void try_load_dicts(kh_dict_t *dict) {
    char exe_dir[512];
    char path[768];
    const char *rel_paths[][2] = {
        { "assets/dicts/fa_lilak.txt", "fa" },
        { "assets/dicts/fa_freq.txt",  "fa_rank" },
        { "assets/dicts/en_words.txt", "en_rank" },
        { "../assets/dicts/fa_lilak.txt", "fa" },
        { "../assets/dicts/fa_freq.txt",  "fa_rank" },
        { "../assets/dicts/en_words.txt", "en_rank" }
    };
    size_t i;

    kh_dict_load_builtin_seed(dict);

    for (i = 0; i < sizeof(rel_paths) / sizeof(rel_paths[0]); i++) {
        uint32_t flags = (rel_paths[i][1][0] == 'f') ? KH_WORD_FA : KH_WORD_EN;
        bool ranked = (strstr(rel_paths[i][1], "rank") != NULL);
        kh_dict_load_file(dict, rel_paths[i][0], flags, ranked);
    }

    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        snprintf(path, sizeof(path), "%s/assets/dicts/fa_lilak.txt", exe_dir);
        kh_dict_load_file(dict, path, KH_WORD_FA, false);
        snprintf(path, sizeof(path), "%s/assets/dicts/fa_freq.txt", exe_dir);
        kh_dict_load_file(dict, path, KH_WORD_FA, true);
        snprintf(path, sizeof(path), "%s/assets/dicts/en_words.txt", exe_dir);
        kh_dict_load_file(dict, path, KH_WORD_EN, true);
    }
}

int main(int argc, char **argv) {
    kh_dict_t dict;
    kh_config_t cfg;
    kh_engine_t eng;
    char out[1024];

    if (!kh_dict_init(&dict, 131072)) {
        fprintf(stderr, "Khiyar CLI: out of memory\n");
        return 1;
    }
    kh_config_set_defaults(&cfg);
    try_load_dicts(&dict);
    kh_engine_init(&eng, &dict, &cfg);

    if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("Khiyar CLI %s (backend: %s)\n", KH_VERSION_STRING, kh_platform_backend_name());
        printf("Dictionary loaded: %lu Persian, %lu English (%lu total)\n",
               (unsigned long)dict.fa_count, (unsigned long)dict.en_count, (unsigned long)dict.count);
        printf("Usage:\n");
        printf("  khiyar_cli \"sghl o,fd?\"            Auto-convert a sentence\n");
        printf("  khiyar_cli --select \"sghl\\nld v,l\" Flip entire selection\n");
        printf("  khiyar_cli                           Interactive mode (Ctrl+C / EOF to quit)\n");
        kh_dict_free(&dict);
        return 0;
    }

    if (argc >= 3 && strcmp(argv[1], "--select") == 0) {
        kh_lang_t target = KH_LANG_UNKNOWN;
        cfg.convert_digits = true;
        kh_engine_update_config(&eng, &cfg);
        kh_engine_convert_selection(&eng, argv[2], out, sizeof(out), &target);
        printf("%s\n", out);
        kh_dict_free(&dict);
        return 0;
    }

    if (argc >= 2) {
        char joined[1024];
        int i;
        size_t pos = 0;
        joined[0] = '\0';
        for (i = 1; i < argc && pos + 1 < sizeof(joined); i++) {
            size_t alen, avail;
            if (i > 1 && pos + 1 < sizeof(joined)) joined[pos++] = ' ';
            alen = strlen(argv[i]);
            avail = (sizeof(joined) - 1) - pos;
            if (alen > avail) alen = avail;
            memcpy(joined + pos, argv[i], alen);
            pos += alen;
            joined[pos] = '\0';
        }
        kh_engine_process_text(&eng, joined, KH_LANG_UNKNOWN, out, sizeof(out));
        printf("%s\n", out);
    } else {
        char line[1024];
        printf("Khiyar CLI %s | FA=%lu EN=%lu | type text and press Enter:\n",
               KH_VERSION_STRING, (unsigned long)dict.fa_count, (unsigned long)dict.en_count);
        while (fgets(line, (int)sizeof(line), stdin)) {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
            if (len == 0) continue;
            kh_engine_process_text(&eng, line, KH_LANG_UNKNOWN, out, sizeof(out));
            printf("=> %s\n", out);
        }
    }

    kh_dict_free(&dict);
    return 0;
}

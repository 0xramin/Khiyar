#ifndef KHIYAR_DIAGNOSTICS_H
#define KHIYAR_DIAGNOSTICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KH_DIAG_MAX_ENTRIES 128

typedef enum kh_diag_level {
    KH_DIAG_INFO  = 0,
    KH_DIAG_WARN  = 1,
    KH_DIAG_ERROR = 2
} kh_diag_level_t;

typedef struct kh_diag_entry {
    kh_diag_level_t level;
    char timestamp[32];
    char component[32];
    char message[160];
} kh_diag_entry_t;

/* Initialize diagnostic journal and install privacy-safe crash handler (logs zero typed text). */
void kh_diag_init(const char *config_dir);
void kh_diag_shutdown(void);

/* Append a privacy-safe diagnostic event (never pass user keystrokes or typed text). */
void kh_diag_log(kh_diag_level_t level, const char *component, const char *fmt, ...);

/* Snapshot recent log entries (returns count copied, newest first). */
int kh_diag_get_entries(kh_diag_entry_t *out, int max_entries);

/* Export full diagnostic report (version, OS, backend, recent journal) to a text file. */
bool kh_diag_export_report(const char *path, const char *backend_name,
                           size_t fa_words, size_t en_words);

/* Check if a previous session left an unhandled crash file (copies path to out_path). */
bool kh_diag_last_crash_file(char *out_path, size_t out_cap);

/* Write a synthetic crash record (for testing the crash recorder cleanly). */
bool kh_diag_write_crash_record(const char *reason, unsigned long code);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_DIAGNOSTICS_H */

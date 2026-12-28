#include "khiyar/diagnostics.h"
#include "khiyar/types.h"

#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

static kh_diag_entry_t g_ring[KH_DIAG_MAX_ENTRIES];
static int g_ring_head = 0;
static int g_ring_count = 0;
static char g_crash_dir[512];
static char g_last_crash[640];
static bool g_diag_initialized = false;

static void format_now(char *out, size_t cap) {
    time_t t = time(NULL);
    struct tm *tm_p = localtime(&t);
    if (tm_p) {
        strftime(out, cap, "%Y-%m-%d %H:%M:%S", tm_p);
    } else {
        snprintf(out, cap, "0000-00-00 00:00:00");
    }
}

static void make_dir_safe(const char *path) {
#if defined(_WIN32)
    CreateDirectoryA(path, NULL);
#else
    mkdir(path, 0755);
#endif
}

static const char *os_name_str(void) {
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "Linux";
#endif
}

bool kh_diag_write_crash_record(const char *reason, unsigned long code) {
    char stamp[32];
    char path[640];
    time_t t = time(NULL);
    struct tm *tm_p = localtime(&t);
    FILE *fp;

    if (g_crash_dir[0] == '\0') return false;
    make_dir_safe(g_crash_dir);

    if (tm_p) {
        strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", tm_p);
    } else {
        snprintf(stamp, sizeof(stamp), "00000000-000000");
    }
#if defined(_WIN32)
    snprintf(path, sizeof(path), "%s\\crash-%s.txt", g_crash_dir, stamp);
#else
    snprintf(path, sizeof(path), "%s/crash-%s.txt", g_crash_dir, stamp);
#endif
    fp = fopen(path, "wb");
    if (!fp) return false;
    fprintf(fp, "Khiyar Crash Report (Privacy-Safe: No typed text or keystrokes recorded)\n");
    fprintf(fp, "Version: %s\n", KH_VERSION_STRING);
    fprintf(fp, "OS: %s\n", os_name_str());
    fprintf(fp, "Timestamp: %s\n", stamp);
    fprintf(fp, "Reason: %s\n", reason ? reason : "Unhandled Fault");
    fprintf(fp, "Code: 0x%08lX\n", code);
    fclose(fp);

    snprintf(g_last_crash, sizeof(g_last_crash), "%s", path);
    return true;
}

#if defined(_WIN32)
static LONG WINAPI kh_win32_crash_filter(EXCEPTION_POINTERS *info) {
    unsigned long code = info && info->ExceptionRecord ? (unsigned long)info->ExceptionRecord->ExceptionCode : 0UL;
    kh_diag_write_crash_record("Win32 Unhandled Exception", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
#else
static void kh_posix_crash_handler(int sig) {
    kh_diag_write_crash_record("POSIX Signal", (unsigned long)sig);
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

void kh_diag_init(const char *config_dir) {
    if (g_diag_initialized) return;
    g_diag_initialized = true;
    g_ring_head = 0;
    g_ring_count = 0;
    g_last_crash[0] = '\0';

    if (config_dir && config_dir[0] != '\0') {
        make_dir_safe(config_dir);
#if defined(_WIN32)
        snprintf(g_crash_dir, sizeof(g_crash_dir), "%s\\crashes", config_dir);
#else
        snprintf(g_crash_dir, sizeof(g_crash_dir), "%s/crashes", config_dir);
#endif
        make_dir_safe(g_crash_dir);
    }

#if defined(_WIN32)
    SetUnhandledExceptionFilter(kh_win32_crash_filter);
#else
    signal(SIGSEGV, kh_posix_crash_handler);
    signal(SIGABRT, kh_posix_crash_handler);
#endif

    kh_diag_log(KH_DIAG_INFO, "core", "Khiyar v%s diagnostics initialized (%s)", KH_VERSION_STRING, os_name_str());
}

void kh_diag_shutdown(void) {
    g_diag_initialized = false;
}

void kh_diag_log(kh_diag_level_t level, const char *component, const char *fmt, ...) {
    kh_diag_entry_t *slot = &g_ring[g_ring_head];
    va_list ap;

    slot->level = level;
    format_now(slot->timestamp, sizeof(slot->timestamp));
    snprintf(slot->component, sizeof(slot->component), "%s", component ? component : "app");

    va_start(ap, fmt);
    vsnprintf(slot->message, sizeof(slot->message), fmt ? fmt : "", ap);
    va_end(ap);

    g_ring_head = (g_ring_head + 1) % KH_DIAG_MAX_ENTRIES;
    if (g_ring_count < KH_DIAG_MAX_ENTRIES) g_ring_count++;
}

int kh_diag_get_entries(kh_diag_entry_t *out, int max_entries) {
    int n, i;
    if (!out || max_entries <= 0) return 0;
    n = g_ring_count < max_entries ? g_ring_count : max_entries;
    for (i = 0; i < n; i++) {
        int idx = (g_ring_head - 1 - i + KH_DIAG_MAX_ENTRIES) % KH_DIAG_MAX_ENTRIES;
        out[i] = g_ring[idx];
    }
    return n;
}

bool kh_diag_export_report(const char *path, const char *backend_name,
                           size_t fa_words, size_t en_words) {
    FILE *fp;
    kh_diag_entry_t entries[KH_DIAG_MAX_ENTRIES];
    int count, i;
    char now[32];
    static const char *const k_lvls[] = { "INFO", "WARN", "ERROR" };

    if (!path || path[0] == '\0') return false;
    fp = fopen(path, "wb");
    if (!fp) return false;

    format_now(now, sizeof(now));
    fprintf(fp, "=== Khiyar Diagnostic Report ===\n");
    fprintf(fp, "Privacy Notice: Zero typed text or keystrokes are stored in this report.\n");
    fprintf(fp, "Generated: %s\n", now);
    fprintf(fp, "Version: %s\n", KH_VERSION_STRING);
    fprintf(fp, "OS: %s\n", os_name_str());
    fprintf(fp, "Backend: %s\n", backend_name ? backend_name : "unknown");
    fprintf(fp, "Dictionary: %lu Persian, %lu English\n\n", (unsigned long)fa_words, (unsigned long)en_words);
    fprintf(fp, "--- Recent Journal (newest first) ---\n");

    count = kh_diag_get_entries(entries, KH_DIAG_MAX_ENTRIES);
    for (i = 0; i < count; i++) {
        int lvl = (int)entries[i].level;
        if (lvl < 0 || lvl > 2) lvl = 0;
        fprintf(fp, "[%s] [%s] [%s] %s\n",
                entries[i].timestamp, k_lvls[lvl], entries[i].component, entries[i].message);
    }
    fclose(fp);
    return true;
}

bool kh_diag_last_crash_file(char *out_path, size_t out_cap) {
    if (!out_path || out_cap == 0) return false;
    if (g_last_crash[0] == '\0') {
        out_path[0] = '\0';
        return false;
    }
    snprintf(out_path, out_cap, "%s", g_last_crash);
    return true;
}

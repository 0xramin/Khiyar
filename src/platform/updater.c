#if !defined(_WIN32)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#endif

#include "khiyar/updater.h"
#include "khiyar/diagnostics.h"
#include "khiyar/types.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#else
#include <pthread.h>
#endif

static void parse_semver_nums(const char *s, int *maj, int *min, int *pat, bool *is_pre) {
    const char *p = s;
    *maj = 0; *min = 0; *pat = 0; *is_pre = false;
    if (!p) return;
    while (*p == ' ' || *p == 'v' || *p == 'V') p++;
    *maj = (int)strtol(p, (char **)&p, 10);
    if (*p == '.') { p++; *min = (int)strtol(p, (char **)&p, 10); }
    if (*p == '.') { p++; *pat = (int)strtol(p, (char **)&p, 10); }
    if (*p == '-') *is_pre = true;
}

int kh_semver_compare(const char *a, const char *b) {
    int a1, a2, a3, b1, b2, b3;
    bool ap, bp;
    parse_semver_nums(a, &a1, &a2, &a3, &ap);
    parse_semver_nums(b, &b1, &b2, &b3, &bp);
    if (a1 != b1) return (a1 < b1) ? -1 : 1;
    if (a2 != b2) return (a2 < b2) ? -1 : 1;
    if (a3 != b3) return (a3 < b3) ? -1 : 1;
    if (ap != bp) return ap ? -1 : 1; /* prerelease < final */
    return 0;
}

/* Minimal, safe JSON string value extractor for top-level/sequential GitHub API keys. */
static bool json_extract_string(const char *json, const char *key, char *out, size_t out_cap) {
    char pat[64];
    const char *p;
    size_t pos = 0;
    if (!json || !key || !out || out_cap == 0) return false;
    out[0] = '\0';
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return false;
    p++;

    while (*p && *p != '"' && pos + 1 < out_cap) {
        if (*p == '\\' && *(p + 1)) {
            p++;
            if (*p == 'n') out[pos++] = ' ';
            else if (*p == 'r') { /* skip */ }
            else if (*p == 't') out[pos++] = ' ';
            else out[pos++] = *p;
            p++;
        } else {
            out[pos++] = *p++;
        }
    }
    out[pos] = '\0';
    return pos > 0;
}

static bool valid_github_repo(const char *repo) {
    const char *slash;
    const char *p;
    if (!repo || repo[0] == '\0') return false;
    slash = strchr(repo, '/');
    if (!slash || slash == repo || *(slash + 1) == '\0' || strchr(slash + 1, '/') != NULL) {
        return false;
    }
    for (p = repo; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.' || c == '/')) return false;
    }
    return true;
}

bool kh_updater_parse_github_json(const char *json, const char *current_version,
                                  kh_update_info_t *out_info) {
    char tag[64];
    const char *assets;

    if (!json || !out_info) return false;
    memset(out_info, 0, sizeof(*out_info));
    snprintf(out_info->current_version, sizeof(out_info->current_version), "%s",
             current_version ? current_version : KH_VERSION_STRING);

    if (!json_extract_string(json, "tag_name", tag, sizeof(tag))) {
        out_info->status = KH_UPDATE_ERROR;
        if (!json_extract_string(json, "message", out_info->error_msg, sizeof(out_info->error_msg))) {
            snprintf(out_info->error_msg, sizeof(out_info->error_msg), "No GitHub release found");
        }
        return false;
    }

    snprintf(out_info->latest_version, sizeof(out_info->latest_version), "%s",
             (tag[0] == 'v' || tag[0] == 'V') ? (tag + 1) : tag);
    json_extract_string(json, "html_url", out_info->release_url, sizeof(out_info->release_url));
    json_extract_string(json, "body", out_info->notes_summary, sizeof(out_info->notes_summary));

    /* Look for a platform-matching asset browser_download_url. */
    assets = strstr(json, "\"assets\"");
    if (assets) {
        const char *scan = assets;
        char first_url[256];
        first_url[0] = '\0';
        while ((scan = strstr(scan, "\"browser_download_url\"")) != NULL) {
            char url[256];
            if (json_extract_string(scan, "browser_download_url", url, sizeof(url))) {
                if (first_url[0] == '\0') snprintf(first_url, sizeof(first_url), "%s", url);
#if defined(_WIN32)
                if (strstr(url, "win") || strstr(url, ".exe") || strstr(url, ".msi")) {
                    snprintf(out_info->download_url, sizeof(out_info->download_url), "%s", url);
                    break;
                }
#elif defined(__APPLE__)
                if (strstr(url, "mac") || strstr(url, "darwin") || strstr(url, ".dmg")) {
                    snprintf(out_info->download_url, sizeof(out_info->download_url), "%s", url);
                    break;
                }
#else
                if (strstr(url, "linux") || strstr(url, ".AppImage") || strstr(url, ".tar")) {
                    snprintf(out_info->download_url, sizeof(out_info->download_url), "%s", url);
                    break;
                }
#endif
            }
            scan += 22;
        }
        if (out_info->download_url[0] == '\0' && first_url[0] != '\0') {
            snprintf(out_info->download_url, sizeof(out_info->download_url), "%s", first_url);
        }
    }

    if (kh_semver_compare(out_info->current_version, out_info->latest_version) < 0) {
        out_info->status = KH_UPDATE_AVAILABLE;
    } else {
        out_info->status = KH_UPDATE_UP_TO_DATE;
    }
    return true;
}

bool kh_updater_check_github(const char *github_repo, const char *current_version,
                             kh_update_info_t *out_info) {
    char *body = NULL;
    size_t body_len = 0;
    size_t body_cap = 65536;

    if (!out_info) return false;
    memset(out_info, 0, sizeof(*out_info));
    snprintf(out_info->current_version, sizeof(out_info->current_version), "%s",
             current_version ? current_version : KH_VERSION_STRING);

    if (!valid_github_repo(github_repo)) {
        out_info->status = KH_UPDATE_ERROR;
        snprintf(out_info->error_msg, sizeof(out_info->error_msg), "Invalid GitHub repo (expected owner/repo)");
        return false;
    }

    kh_diag_log(KH_DIAG_INFO, "updater", "Checking GitHub releases for %s", github_repo);
    body = (char *)malloc(body_cap);
    if (!body) {
        out_info->status = KH_UPDATE_ERROR;
        snprintf(out_info->error_msg, sizeof(out_info->error_msg), "Out of memory");
        return false;
    }
    body[0] = '\0';

#if defined(_WIN32)
    {
        wchar_t wpath[256];
        char apipath[256];
        HINTERNET hSession = NULL, hConnect = NULL, hRequest = NULL;
        DWORD status_code = 0, status_sz = sizeof(status_code);
        bool ok = false;

        snprintf(apipath, sizeof(apipath), "/repos/%s/releases/latest", github_repo);
        MultiByteToWideChar(CP_UTF8, 0, apipath, -1, wpath, 256);

        hSession = WinHttpOpen(L"Khiyar/" L"0.3.0",
                               WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (hSession) {
            WinHttpSetTimeouts(hSession, 6000, 6000, 6000, 8000);
            hConnect = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        }
        if (hConnect) {
            hRequest = WinHttpOpenRequest(hConnect, L"GET", wpath, NULL,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE);
        }
        if (hRequest) {
            WinHttpAddRequestHeaders(hRequest, L"Accept: application/vnd.github+json\r\n",
                                     (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
            if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hRequest, NULL)) {
                WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_sz, WINHTTP_NO_HEADER_INDEX);
                for (;;) {
                    DWORD avail = 0, got = 0;
                    if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
                    if (body_len + avail + 1 > body_cap) {
                        if (body_cap >= 512 * 1024) break;
                        body_cap *= 2;
                        {
                            char *nb = (char *)realloc(body, body_cap);
                            if (!nb) break;
                            body = nb;
                        }
                    }
                    if (!WinHttpReadData(hRequest, body + body_len, avail, &got) || got == 0) break;
                    body_len += got;
                    body[body_len] = '\0';
                }
                ok = (status_code == 200 && body_len > 0);
                if (!ok) {
                    out_info->status = KH_UPDATE_ERROR;
                    snprintf(out_info->error_msg, sizeof(out_info->error_msg),
                             status_code == 404 ? "No published GitHub releases yet (HTTP 404)"
                                                : "GitHub API returned HTTP %lu",
                             (unsigned long)status_code);
                }
            } else {
                out_info->status = KH_UPDATE_ERROR;
                snprintf(out_info->error_msg, sizeof(out_info->error_msg),
                         "Could not reach api.github.com (WinHTTP error %lu)",
                         (unsigned long)GetLastError());
            }
        } else {
            out_info->status = KH_UPDATE_ERROR;
            snprintf(out_info->error_msg, sizeof(out_info->error_msg), "WinHTTP initialization failed");
        }
        if (hRequest) WinHttpCloseHandle(hRequest);
        if (hConnect) WinHttpCloseHandle(hConnect);
        if (hSession) WinHttpCloseHandle(hSession);

        if (!ok) {
            free(body);
            return false;
        }
    }
#else
    {
        char cmd[512];
        FILE *pipe;
        snprintf(cmd, sizeof(cmd),
                 "curl -fsSL --max-time 10 -H 'User-Agent: Khiyar/%s' "
                 "-H 'Accept: application/vnd.github+json' "
                 "'https://api.github.com/repos/%s/releases/latest' 2>/dev/null",
                 KH_VERSION_STRING, github_repo);
        pipe = popen(cmd, "r");
        if (!pipe) {
            free(body);
            out_info->status = KH_UPDATE_ERROR;
            snprintf(out_info->error_msg, sizeof(out_info->error_msg), "Failed to invoke curl");
            return false;
        }
        for (;;) {
            size_t got = fread(body + body_len, 1, body_cap - body_len - 1, pipe);
            if (got == 0) break;
            body_len += got;
            body[body_len] = '\0';
            if (body_len + 1024 >= body_cap && body_cap < 512 * 1024) {
                char *nb = (char *)realloc(body, body_cap * 2);
                if (!nb) break;
                body = nb;
                body_cap *= 2;
            }
        }
        if (pclose(pipe) != 0 || body_len == 0) {
            free(body);
            out_info->status = KH_UPDATE_ERROR;
            snprintf(out_info->error_msg, sizeof(out_info->error_msg),
                     "Could not fetch GitHub release for %s", github_repo);
            return false;
        }
    }
#endif

    {
        bool parsed = kh_updater_parse_github_json(body, current_version, out_info);
        free(body);
        if (parsed) {
            kh_diag_log(KH_DIAG_INFO, "updater", "GitHub check complete: latest=%s status=%d",
                        out_info->latest_version, (int)out_info->status);
        }
        return parsed;
    }
}

typedef struct kh_upd_job {
    char repo[128];
    char cur[32];
    kh_update_callback_t cb;
    void *user;
} kh_upd_job_t;

#if defined(_WIN32)
static DWORD WINAPI upd_thread_main(LPVOID arg) {
    kh_upd_job_t *job = (kh_upd_job_t *)arg;
    kh_update_info_t info;
    kh_updater_check_github(job->repo, job->cur, &info);
    if (job->cb) job->cb(&info, job->user);
    free(job);
    return 0;
}
#else
static void *upd_thread_main(void *arg) {
    kh_upd_job_t *job = (kh_upd_job_t *)arg;
    kh_update_info_t info;
    kh_updater_check_github(job->repo, job->cur, &info);
    if (job->cb) job->cb(&info, job->user);
    free(job);
    return NULL;
}
#endif

void kh_updater_check_async(const char *github_repo, const char *current_version,
                            kh_update_callback_t cb, void *user) {
    kh_upd_job_t *job = (kh_upd_job_t *)calloc(1, sizeof(kh_upd_job_t));
    if (!job) return;
    snprintf(job->repo, sizeof(job->repo), "%s", github_repo ? github_repo : "");
    snprintf(job->cur, sizeof(job->cur), "%s", current_version ? current_version : KH_VERSION_STRING);
    job->cb = cb;
    job->user = user;

#if defined(_WIN32)
    {
        HANDLE h = CreateThread(NULL, 0, upd_thread_main, job, 0, NULL);
        if (h) CloseHandle(h);
        else free(job);
    }
#else
    {
        pthread_t th;
        if (pthread_create(&th, NULL, upd_thread_main, job) == 0) pthread_detach(th);
        else free(job);
    }
#endif
}

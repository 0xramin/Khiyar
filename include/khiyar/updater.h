#ifndef KHIYAR_UPDATER_H
#define KHIYAR_UPDATER_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kh_update_status {
    KH_UPDATE_IDLE            = 0,
    KH_UPDATE_CHECKING        = 1,
    KH_UPDATE_UP_TO_DATE      = 2,
    KH_UPDATE_AVAILABLE       = 3,
    KH_UPDATE_ERROR           = 4
} kh_update_status_t;

typedef struct kh_update_info {
    kh_update_status_t status;
    char current_version[32];
    char latest_version[32];
    char release_url[256];
    char download_url[256];
    char notes_summary[256];
    char error_msg[160];
} kh_update_info_t;

/* Compare two semantic versions (e.g. "0.3.0" vs "v0.4.0").
 * Returns <0 if a < b, 0 if equal, >0 if a > b. */
int kh_semver_compare(const char *a, const char *b);

/* Parse a GitHub Releases API JSON response (pure C99, zero external JSON libs). */
bool kh_updater_parse_github_json(const char *json, const char *current_version,
                                  kh_update_info_t *out_info);

/* Synchronously query GitHub Releases API: https://api.github.com/repos/<repo>/releases/latest */
bool kh_updater_check_github(const char *github_repo, const char *current_version,
                             kh_update_info_t *out_info);

/* Launch an asynchronous background GitHub update check and invoke callback on completion. */
typedef void (*kh_update_callback_t)(const kh_update_info_t *info, void *user);
void kh_updater_check_async(const char *github_repo, const char *current_version,
                            kh_update_callback_t cb, void *user);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_UPDATER_H */

#ifndef KHIYAR_CONFIG_H
#define KHIYAR_CONFIG_H

#include "khiyar/dict.h"
#include "khiyar/types.h"

#ifdef __cplusplus
extern "C" {
#endif

void kh_config_set_defaults(kh_config_t *cfg);
bool kh_config_load(kh_config_t *cfg, const char *path);
bool kh_config_save(const kh_config_t *cfg, const char *path);

/* Export/Import user settings + exceptions + excluded apps to a portable INI file. */
bool kh_config_export_file(const kh_config_t *cfg, const char *path);
bool kh_config_import_file(kh_config_t *cfg, const char *path);

bool kh_config_is_app_excluded(const kh_config_t *cfg, const char *process_name);
bool kh_config_add_excluded_app(kh_config_t *cfg, const char *process_name);
bool kh_config_remove_excluded_app(kh_config_t *cfg, int index);

bool kh_config_add_exception(kh_config_t *cfg, const char *word);
bool kh_config_remove_exception(kh_config_t *cfg, int index);

/* Sync user exceptions from config into the runtime dictionary. */
void kh_config_apply_exceptions_to_dict(const kh_config_t *cfg, kh_dict_t *dict);

#ifdef __cplusplus
}
#endif

#endif /* KHIYAR_CONFIG_H */

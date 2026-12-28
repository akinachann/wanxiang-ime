/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <rime_api_stdbool.h>
#include <rime_levers_api.h>
#include <rime/key_table.h>
#include "../../../shared/brand/settings-palette.h"

typedef struct {
#define WANXIANG_COLOR(field, light, dark) unsigned char field;
  WANXIANG_SETTINGS_PALETTE(WANXIANG_COLOR)
#undef WANXIANG_COLOR
} WanxiangSettingsColors;

static inline WanxiangSettingsColors WanxiangGetSettingsColors(bool dark_mode) {
  WanxiangSettingsColors colors;
#define WANXIANG_COLOR(field, light, dark) colors.field = dark_mode ? dark : light;
  WANXIANG_SETTINGS_PALETTE(WANXIANG_COLOR)
#undef WANXIANG_COLOR
  return colors;
}

static inline void WanxiangSetup(RimeApi_stdbool* api, const char* shared_dir,
                                 const char* user_dir, const char* log_dir,
                                 const char* version) {
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = shared_dir;
  traits.user_data_dir = user_dir;
  traits.log_dir = log_dir;
  traits.distribution_name = "万象拼音";
  traits.distribution_code_name = "wanxiang-ime-macos";
  traits.distribution_version = version;
  traits.app_name = "rime.wanxiang-ime-macos";
  api->setup(&traits);
}

static inline void WanxiangInitialize(RimeApi_stdbool* api) {
  // Load the packaged plugins before deploying and expose the stdbool Levers API.
  static const char* modules[] = {"default", "plugins", "deployer", "levers_stdbool", NULL};
  RIME_STRUCT(RimeTraits, traits);
  traits.modules = modules;
  api->initialize(&traits);
}

static inline const RimeLeversApi_stdbool* WanxiangLevers(RimeApi_stdbool* api) {
  RimeModule* module = api->find_module("levers_stdbool");
  return module && module->get_api
    ? (const RimeLeversApi_stdbool*)module->get_api()
    : NULL;
}

static inline bool WanxiangHasRuntimeSettings(RimeApi_stdbool* api) {
  return RIME_API_AVAILABLE(api, get_settings) &&
         RIME_API_AVAILABLE(api, get_setting_info) &&
         RIME_API_AVAILABLE(api, get_setting) &&
         RIME_API_AVAILABLE(api, select_setting) &&
         RIME_API_AVAILABLE(api, free_string_list) &&
         RIME_API_AVAILABLE(api, free_setting_values);
}

#include "../../../shared/desktop/desktop.h"

static inline bool WanxiangRebuild(const char *file, void *unused) {
  RimeApi_stdbool *api = rime_get_api_stdbool();
  return file ? api->deploy_config_file(file, "schema/version") : api->deploy();
}

static inline char *WanxiangResources(const char *user, const char *request, bool edit) {
  char shared[8192] = {0};
  rime_get_api_stdbool()->get_shared_data_dir_s(shared, sizeof(shared));
  return WXResources(user, shared, request, edit ? WanxiangRebuild : NULL, NULL);
}

static inline bool WanxiangReloadLocation(const char *unused, void *context) {
  return rime_get_api_stdbool()->run_task("installation_update");
}

static inline char *WanxiangChangeLocation(const char *user, const char *folder, const char *id) {
  return WXChangeLocation(user, folder, id, WanxiangReloadLocation, NULL);
}

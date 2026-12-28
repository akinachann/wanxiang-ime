// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// UTF-8 JSON goes over the Swift/Qt boundary, never through a command line.
// Release each non-null result with free(). Errors have an "error" field.
typedef bool (*WXDeploy)(const char *source, void *context);
char *WXResources(const char *user, const char *shared, const char *request, WXDeploy deploy,
                  void *context);
char *WXChangeLocation(const char *user, const char *directory, const char *id, WXDeploy reload,
                       void *context);
char *WXWebDAV(const char *user, const char *operation, const char *request);
typedef void (*WXDownloadProgress)(int percent, void *context);
char *WXDownloadModel(const char *user, WXDownloadProgress report, void *context);
// Zero means no timer. Times are seconds since the Unix epoch.
int64_t WXNextSync(const char *user, int64_t after);
#ifdef __cplusplus
}
#endif

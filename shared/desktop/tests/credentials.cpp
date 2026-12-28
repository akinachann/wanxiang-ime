// SPDX-License-Identifier: GPL-3.0-only
// Tests use an in-memory keychain and never contact a real secret service.
#include "credentials.h"
#include <map>
#include <glib.h>
namespace wanxiang {
std::string credential(const std::string &key, const std::string *value) {
    static std::map<std::string, std::string> secrets;
    if (value)
        secrets[key] = *value;
    return secrets.at(key);
}
std::string digest(const std::string &content) {
    g_autofree auto value = g_compute_checksum_for_data(
        G_CHECKSUM_SHA256, reinterpret_cast<const guchar *>(content.data()), content.size());
    return value;
}
} // namespace wanxiang

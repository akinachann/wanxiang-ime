// SPDX-License-Identifier: GPL-3.0-only
#include "credentials.h"
#include <libsecret/secret.h>
#include <stdexcept>

namespace wanxiang {
std::string credential(const std::string &account, const std::string *password) {
    static const SecretSchema schema{
        "org.wanxiang.IME.WebDAV",
        SECRET_SCHEMA_NONE,
        {{"account", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}};
    g_autoptr(GError) error = nullptr;
    if (password) {
        if (secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "万象拼音 WebDAV",
                                       password->c_str(), nullptr, &error, "account", account.c_str(),
                                       nullptr))
            return *password;
    } else {
        auto value =
            secret_password_lookup_sync(&schema, nullptr, &error, "account", account.c_str(), nullptr);
        if (value) {
            std::string result(value);
            secret_password_free(value);
            return result;
        }
    }
    throw std::runtime_error("无法访问已保存的密码，请解锁系统密钥环或重新填写密码");
}
std::string digest(const std::string &content) {
    g_autofree auto value = g_compute_checksum_for_data(
        G_CHECKSUM_SHA256, reinterpret_cast<const guchar *>(content.data()), content.size());
    return value;
}
} // namespace wanxiang

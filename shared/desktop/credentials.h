// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <string>

namespace wanxiang {
// A null password retrieves an existing secret. Never cache it on disk or
// transmit it via IPC, even when the keyring is unavailable.
std::string credential(const std::string &account, const std::string *password);
std::string digest(const std::string &content);
} // namespace wanxiang

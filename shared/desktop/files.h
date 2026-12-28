// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <stdexcept>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>

namespace wanxiang {
namespace fs = std::filesystem;
using std::string;
inline void check(bool ok, const string &message) {
    if (!ok)
        throw std::runtime_error(message);
}
inline bool safeName(const string &s) {
    return !s.empty() && s.size() <= 255 && s.front() != '.' && s.back() != '.' && s.back() != ' ' &&
           s.find_first_of("/\\:*?\"<>|") == string::npos &&
           std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
inline void directory(const fs::path &p) {
    if (!fs::exists(fs::symlink_status(p)))
        fs::create_directory(p);
    check(fs::is_directory(fs::symlink_status(p)), "目录无效或为符号链接");
}
inline bool regular(const fs::path &p) {
    auto type = fs::symlink_status(p).type();
    check(type == fs::file_type::not_found || type == fs::file_type::regular, "文件无效或为符号链接");
    return type == fs::file_type::regular;
}
inline string read(const fs::path &p, size_t limit = 2 * 1024 * 1024) {
    check(regular(p) && fs::file_size(p) <= limit, "文件缺失或过大");
    string value(fs::file_size(p), '\0');
    std::ifstream in(p, std::ios::binary);
    check(bool(in.read(value.data(), value.size())) && in.peek() == EOF, "读取期间文件发生变化");
    return value;
}
struct Temp {
    fs::path path;
    explicit Temp(const fs::path &parent) {
        auto file = (parent / ".wanxiang-XXXXXX").string();
        int fd = mkstemp(file.data());
        check(fd >= 0, "无法在目标目录创建临时文件");
        close(fd);
        path = file;
    }
    Temp(const Temp &) = delete;
    ~Temp() {
        std::error_code ec;
        fs::remove(path, ec);
    }
    void publish(const fs::path &dest) {
        regular(dest);
        fs::rename(path, dest);
    }
};
inline void write(const fs::path &p, const string &value) {
    Temp tmp(p.parent_path());
    std::ofstream out(tmp.path, std::ios::binary);
    out << value;
    out.close();
    check(bool(out), "写入失败，请检查磁盘空间");
    tmp.publish(p);
}
struct Lock {
    int fd;
    explicit Lock(const fs::path &p) {
        fd = open(p.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
        check(fd >= 0, "无法打开操作锁");
        if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
            close(fd);
            throw std::runtime_error("另一项操作尚未完成，请稍后重试");
        }
    }
    Lock(const Lock &) = delete;
    ~Lock() { close(fd); }
};
inline string quote(const string &text) {
    string out = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\')
            out += '\\';
        if (c < 32) {
            const char hex[] = "0123456789abcdef";
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else
            out += c;
    }
    return out + '"';
}
inline string flag(bool value) { return value ? "true" : "false"; }
template <typename Func> char *result(Func function) noexcept {
    try {
        return strdup(function().c_str());
    } catch (const YAML::Exception &) {
        return strdup(R"({"error":"配置格式有误，请检查 YAML 或导入清单"})");
    } catch (const fs::filesystem_error &) {
        return strdup(R"({"error":"无法操作文件，请检查路径、权限和剩余空间"})");
    } catch (const std::exception &e) {
        return strdup(("{\"error\":" + quote(e.what()) + "}").c_str());
    } catch (...) {
        return strdup(R"({"error":"操作失败"})");
    }
}
} // namespace wanxiang

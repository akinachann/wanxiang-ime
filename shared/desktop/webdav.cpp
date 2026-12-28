// SPDX-License-Identifier: GPL-3.0-only
#include "desktop.h"
#include "files.h"
#include "credentials.h"
#include "WanxiangWebDavPlan.h"
#include "WanxiangWebDavSchedule.h"
#include <curl/curl.h>
#include <libxml/parser.h>
#include <map>
#include <memory>
#include <strings.h>
#include <regex>
#include <set>

namespace wanxiang {
namespace {
using namespace weasel::webdav;
using Names = std::vector<string>;
using Doc = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;
constexpr size_t maxSnapshot = 128ULL << 20;

struct Settings {
    string scheme, host, folder, account;
    int port;
    bool enabled;
    Schedule schedule;
    Names segments;
    explicit Settings(const YAML::Node &n)
        : scheme(n["scheme"].as<string>()), host(n["host"].as<string>()),
          folder(n["folder"].as<string>()), account(n["account"].as<string>()),
          port(n["port"].as<int>()), enabled(n["enabled"].as<bool>()),
          schedule{static_cast<ScheduleMode>(n["mode"].as<unsigned>()), n["minutes"].as<unsigned>()} {
        check(scheme == "https" || scheme == "http", "请选择 https 或 http");
        check(std::regex_match(host, std::regex("([A-Za-z0-9][a-zA-Z0-9.-]*|\\[[a-fA-F0-9:]+\\])")) &&
                  host.size() <= 253,
              "服务器只填主机名或 IP，请分开填写协议、端口和目录");
        check(port > 0 && port <= 65535, "端口应在 1 到 65535 之间");
        check(!folder.empty() && folder.front() != '/' && folder.back() != '/' && folder.size() <= 1024,
              "请填写相对目录，例如 home/rime-sync，首尾不加斜杠");
        check(!account.empty() && account.size() <= 256 &&
                  account.find_first_of(":\n\r") == string::npos && account.find('\0') == string::npos,
              "请填写有效的账号");
        check(ValidSchedule(schedule),
              "定时间隔应为 15 至 1440 分钟，每日时间应在 00:00 至 23:59 之间");
        std::istringstream path(folder);
        string part;
        while (std::getline(path, part, '/')) {
            check(safeName(part) && segments.size() < 32 && part.find('%') == string::npos,
                  "远端目录包含无效路径，请直接填写目录名");
            segments.push_back(part);
        }
    }
    string server() const { return scheme + "://" + host + ":" + std::to_string(port); }
    string key() const { return server() + "/" + EncodeSegment(account); }
    string json() const {
        return "{\"scheme\":" + quote(scheme) + ",\"host\":" + quote(host) +
               ",\"port\":" + std::to_string(port) + ",\"folder\":" + quote(folder) +
               ",\"account\":" + quote(account) + ",\"enabled\":" + flag(enabled) +
               ",\"mode\":" + std::to_string(static_cast<unsigned>(schedule.mode)) +
               ",\"minutes\":" + std::to_string(schedule.minutes) + "}";
    }
};

struct Response {
    long code = 0;
    size_t limit = 0;
    string body;
    string tag;
    static size_t receive(char *ptr, size_t a, size_t b, void *data) noexcept {
        auto &r = *static_cast<Response *>(data);
        if (a * b > r.limit - r.body.size())
            return 0;
        try {
            r.body.append(ptr, a * b);
            return a * b;
        } catch (...) {
            return 0;
        }
    }
    static size_t header(char *ptr, size_t a, size_t b, void *data) noexcept {
        try {
            auto &r = *static_cast<Response *>(data);
            std::string_view line(ptr, a * b);
            if (line.substr(0, 5) == "HTTP/") {
                r.body.clear();
                r.tag.clear();
            }
            if (line.size() > 5 && !strncasecmp(ptr, "etag:", 5)) {
                line.remove_prefix(5);
                auto i = line.find_first_not_of(" \t\r\n");
                if (i != line.npos)
                    r.tag = string(line.substr(i, line.find_last_not_of(" \t\r\n") - i + 1));
            }
            return a * b;
        } catch (...) {
            return 0;
        }
    }
    void expect(const string &method, long status) const {
        check(code == status, method + " 返回 HTTP " + std::to_string(code));
    }
};
xmlNode *child(xmlNode *parent, const char *key) {
    if (parent)
        for (auto p = parent->children; p; p = p->next)
            if (p->type == XML_ELEMENT_NODE && xmlStrEqual(p->name, BAD_CAST key))
                return p;
    return nullptr;
}
string value(xmlNode *node) {
    auto content = node ? xmlNodeGetContent(node) : nullptr;
    if (!content)
        return {};
    string s(reinterpret_cast<const char *>(content));
    xmlFree(content);
    return s;
}
bool strong(const string &tag) {
    return StrongEtag(std::wstring(tag.begin(), tag.end())) &&
           tag.find_first_of("\r\n") == string::npos;
}
struct Entry {
    bool folder;
    string tag;
};
using Entries = std::map<string, Entry>;
struct Client {
    Settings config;
    string password;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle{nullptr, &curl_easy_cleanup};
    Client(Settings s, string secret) : config(std::move(s)), password(std::move(secret)) {
        static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
        check(init == CURLE_OK, "网络初始化失败");
        handle.reset(curl_easy_init());
        check(handle != nullptr, "网络初始化失败");
    }
    Response request(const string &method, const Names &path, bool folder, const string &body = {},
                     const string &guard = {}) {
        string url = config.server();
        for (auto &p : path)
            url += "/" + EncodeSegment(p);
        if (folder)
            url += "/";
        auto c = handle.get();
        curl_easy_reset(c);
        Response result;
        result.limit = method == "GET" ? maxSnapshot : 4ULL << 20;
        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method.c_str());
        curl_easy_setopt(c, CURLOPT_HTTPAUTH, CURLAUTH_BASIC | CURLAUTH_DIGEST);
        curl_easy_setopt(c, CURLOPT_USERNAME, config.account.c_str());
        curl_easy_setopt(c, CURLOPT_PASSWORD, password.c_str());
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, method == "GET" || method == "PUT" ? 120L : 25L);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, &Response::receive);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &result);
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, &Response::header);
        curl_easy_setopt(c, CURLOPT_HEADERDATA, &result);
        curl_slist *headers = nullptr;
        if (method == "PROPFIND") {
            headers = curl_slist_append(headers, "Depth: 1");
            headers = curl_slist_append(headers, "Content-Type: application/xml; charset=utf-8");
        }
        if (method == "PUT")
            headers =
                curl_slist_append(headers, "Content-Type: text/tab-separated-values; charset=utf-8");
        if (!guard.empty())
            headers = curl_slist_append(headers, guard.c_str());
        std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> keep(headers, &curl_slist_free_all);
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
        if (!body.empty()) {
            curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.data());
            curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
        }
        auto code = curl_easy_perform(c);
        check(code == CURLE_OK, method + " " + curl_easy_strerror(code));
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &result.code);
        return result;
    }
    Entries list(const Names &path, bool create = false) {
        const string query =
            R"(<D:propfind xmlns:D="DAV:"><D:prop><D:resourcetype/><D:getetag/></D:prop></D:propfind>)";
        auto reply = request("PROPFIND", path, true, query);
        if (create && reply.code == 404) {
            Names here;
            for (auto &name : path) {
                here.push_back(name);
                if (here != path && request("PROPFIND", here, true, query).code == 207)
                    continue;
                auto made = request("MKCOL", here, true);
                if (made.code != 405)
                    made.expect("MKCOL", 201);
            }
            reply = request("PROPFIND", path, true, query);
        }
        reply.expect("PROPFIND", 207);
        check(reply.body.find("<!DOCTYPE") == string::npos, "服务器返回了无效目录");
        Doc doc(xmlReadMemory(reply.body.data(), int(reply.body.size()), nullptr, "UTF-8",
                              XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING),
                &xmlFreeDoc);
        auto root = doc ? xmlDocGetRootElement(doc.get()) : nullptr;
        check(root && !doc->intSubset && !doc->extSubset &&
                  xmlStrEqual(root->name, BAD_CAST "multistatus"),
              "无法读取 WebDAV 目录");
        Entries result;
        bool self = false;
        for (auto p = root->children; p; p = p->next) {
            if (!xmlStrEqual(p->name, BAD_CAST "response"))
                continue;
            auto href = RelativePath(path, value(child(p, "href")));
            if (!href || href->size() > 1)
                continue;
            auto prop = child(child(p, "propstat"), "prop");
            if (!prop)
                continue;
            bool folder = child(child(prop, "resourcetype"), "collection") != nullptr;
            if (href->empty()) {
                self = folder;
                continue;
            }
            auto name = href->front();
            if (!safeName(name))
                continue;
            check(result.size() < 4096 &&
                      result.emplace(name, Entry{folder, value(child(prop, "getetag"))}).second,
                  "远端目录过大或含重复文件");
        }
        check(self, "服务端返回的目录和设置不一致，请检查远端路径");
        return result;
    }
};

bool snapshot(const string &name) {
    return safeName(name) && SnapshotName(std::wstring(name.begin(), name.end()));
}
void validate(const string &data, const string &name) {
    const auto end = data.find("#-------------------");
    const auto key = "#@/db_name\t" + name.substr(0, name.size() - 11);
    const auto header = std::string_view(data).substr(0, end);
    check(SnapshotHeader(header) && end != string::npos && data.find('\0') == string::npos &&
              (header.find(key + "\n") != header.npos || header.find(key + "\r\n") != header.npos),
          "快照格式或词典名不匹配，请检查 " + name);
}

string sync(Client &client, const fs::path &user, const fs::path &state) {
    const auto install = YAML::Load(read(user / "installation.yaml"));
    fs::path root = install["sync_dir"].as<string>((user / "sync").string());
    const auto id = install["installation_id"].as<string>();
    check(root.is_absolute() && safeName(id), "请检查本地同步目录和同步 ID");
    directory(root);
    directory(root / id);
    auto folder = client.config.segments;
    const auto cache = state / "versions.yaml";
    const auto identity =
        digest(client.config.key() + "/" + client.config.folder + "\n" + root.string() + "\n" + id);
    YAML::Node versions(YAML::NodeType::Map);
    if (regular(cache)) {
        const auto saved = YAML::Load(read(cache, 16 << 20));
        if (saved["key"].as<string>("") == identity)
            versions = YAML::Clone(saved["versions"]);
    }
    auto devices = client.list(folder, true);
    int downloads = 0, uploads = 0;
    size_t count = 0;
    std::set<string> unique;
    auto remember = [&](const string &key, const string &tag, const string &hash) {
        versions[key]["tag"] = tag;
        versions[key]["hash"] = hash;
    };
    // A device only owns its own directory. Never mirror deletes or forward a
    // foreign snapshot. Peer data is merged by EVO after the transfer.
    Entries own;
    for (const auto &[device, entry] : devices) {
        if (!entry.folder)
            continue;
        auto folded = device;
        for (auto &c : folded)
            if (c >= 'A' && c <= 'Z')
                c += 32;
        check(unique.insert(folded).second && unique.size() <= 256, "设备名称冲突或过多");
        auto path = folder;
        path.push_back(device);
        auto files = client.list(path);
        if (device == id) {
            own = std::move(files);
            continue;
        }
        check(strcasecmp(id.c_str(), device.c_str()) != 0, "远端同步 ID 仅大小写不同，请更换本机 ID");
        for (auto &[name, file] : files) {
            if (file.folder || !snapshot(name))
                continue;
            check(++count <= 4096, "快照文件过多");
            directory(root / device);
            const auto dest = root / device / name;
            const auto key = device + "/" + name;
            auto old = versions[key];
            const bool present = regular(dest);
            string local = present ? digest(read(dest, maxSnapshot)) : "";
            if (present && strong(file.tag) && old["tag"].as<string>("") == file.tag &&
                old["hash"].as<string>("") == local)
                continue;
            auto request = path;
            request.push_back(name);
            auto response = client.request("GET", request, false, {},
                                           strong(file.tag) ? "If-Match: " + file.tag : "");
            response.expect("GET", 200);
            validate(response.body, name);
            auto hash = digest(response.body);
            if (local != hash) {
                check(!present || old["hash"].as<string>("") == local,
                      "本地已有不同的设备快照，已保留原文件 " + key);
                check(present == regular(dest) &&
                          (!present || digest(read(dest, maxSnapshot)) == local),
                      "本地快照已变化，请重试");
                write(dest, response.body);
                ++downloads;
            }
            remember(key, file.tag, hash);
        }
    }
    auto path = folder;
    path.push_back(id);
    if (!devices.count(id))
        client.request("MKCOL", path, true).expect("MKCOL", 201);
    for (auto &[name, file] : own)
        if (!file.folder && snapshot(name))
            check(regular(root / id / name), "远端已占用此同步 ID，请为每台设备设置不同的 ID");
    for (auto &item : fs::directory_iterator(root / id)) {
        auto name = item.path().filename().string();
        if (!snapshot(name) || !fs::is_regular_file(item.symlink_status()))
            continue;
        auto data = read(item.path(), maxSnapshot);
        validate(data, name);
        const auto key = id + "/" + name, hash = digest(data);
        auto request = path;
        request.push_back(name);
        auto old = versions[key];
        string guard = "If-None-Match: *";
        if (own.count(name)) {
            auto tag = own.at(name).tag;
            if (strong(tag) && old["tag"].as<string>("") == tag) {
                if (old["hash"].as<string>("") == hash)
                    continue;
            } else {
                auto reply = client.request("GET", request, false);
                reply.expect("GET", 200);
                auto remote = digest(reply.body);
                check(remote == hash || remote == old["hash"].as<string>(""),
                      "远端已有同名设备的不同快照，请修改本机同步 ID");
                if (!reply.tag.empty())
                    tag = reply.tag;
                if (remote == hash) {
                    remember(key, tag, hash);
                    continue;
                }
            }
            check(strong(tag), "服务器不支持安全覆盖，请检查 WebDAV ETag");
            guard = "If-Match: " + tag;
        }
        auto sent = client.request("PUT", request, false, data, guard);
        check(sent.code == 200 || sent.code == 201 || sent.code == 204,
              "PUT 返回 HTTP " + std::to_string(sent.code));
        remember(key, sent.tag, hash);
        ++uploads;
    }
    YAML::Node saved;
    saved["key"] = identity;
    saved["versions"] = versions;
    write(cache, YAML::Dump(saved));
    return "{\"downloaded\":" + std::to_string(downloads) + ",\"uploaded\":" + std::to_string(uploads) +
           "}";
}
} // namespace
} // namespace wanxiang

extern "C" char *WXWebDAV(const char *user, const char *operation, const char *request) {
    using namespace wanxiang;
    return result([&]() -> string {
        const fs::path state = fs::path(user) / ".webdav", file = state / "settings.json";
        const string op = operation;
        if (op == "load" && !fs::exists(fs::symlink_status(state)))
            return "{}";
        directory(state);
        const bool exists = regular(file);
        if (op == "load")
            return exists ? Settings(YAML::Load(read(file, 16384))).json() : "{}";
        Lock lock(state / "lock");
        const auto params = YAML::Load(request);
        if (op == "disable") {
            if (exists) {
                auto stored = Settings(YAML::Load(read(file, 16384)));
                stored.enabled = false;
                stored.schedule = {};
                write(file, stored.json());
            }
            return "{}";
        }
        const bool syncing = op == "sync";
        Settings config(syncing ? YAML::Load(read(file, 16384)) : params);
        check(!syncing || config.enabled, "未启用 WebDAV");
        string secret = params["password"].as<string>("");
        check(secret.find('\0') == string::npos && secret.size() < 4096, "密码格式无效");
        if (secret.empty()) {
            check(exists && Settings(YAML::Load(read(file, 16384))).key() == config.key(),
                  "账号或服务器已变化，请重新填写密码");
            secret = credential(config.key(), nullptr);
        } else if (op == "save")
            credential(config.key(), &secret);
        if (op == "save") {
            write(file, config.json());
            return "{}";
        }
        Client client(config, secret);
        if (op == "test") {
            client.list(config.segments, true);
            return "{}";
        }
        check(syncing, "未知 WebDAV 操作");
        return sync(client, user, state);
    });
}

// SPDX-License-Identifier: GPL-3.0-only
#include "desktop.h"
#include "files.h"
#include "WanxiangResourcePatch.h"
#include <map>
#include <optional>
#include <tuple>

namespace wanxiang {
namespace {
using namespace patch;
using Strings = std::vector<string>;
using Group = std::pair<string, string>; // type and shared build symbol
struct Target {
    string schema, title, kind, symbol, label;
    fs::path source;
    Strings effective;
    string field() const {
        return kind == "dictionary" ? "packs" : kind == "auxiliary" ? "source" : "files";
    }
    Group key() const { return {kind, symbol}; }
};
string suffix(const string &kind) {
    if (kind == "dictionary")
        return ".dict.yaml";
    if (kind == "rewrite")
        return ".txt";
    check(kind == "auxiliary", "无法识别的资源类型");
    return ".yaml";
}
bool ends(const string &s, const string &tail) {
    return s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}
bool symbolOK(const string &name) {
    static const std::regex valid("\\$[A-Za-z0-9_-]{1,119}");
    return std::regex_match(name, valid);
}
string lower(string s) {
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z')
            c += 32;
    return s;
}
string kindName(string s) {
    for (auto &c : s)
        if (c >= 'a' && c <= 'z')
            c -= 32;
    return s;
}
struct Asset {
    string kind, file, name;
    bool downloaded = false;
    string path() const {
        const auto ext = suffix(kind);
        static const std::regex reserved("(con|prn|aux|nul|conin[$]|conout[$]|com[1-9]|lpt[1-9]) *");
        check(file.size() <= 200 && safeName(file) && ends(file, ext) &&
                  !std::regex_match(lower(file.substr(0, file.find('.'))), reserved) &&
                  !(kind == "auxiliary" && ends(file, ".dict.yaml")),
              "资源文件名或扩展名有误");
        check(!downloaded ||
                  (kind == "dictionary" &&
                   std::regex_match(file, std::regex("[a-z0-9][a-z0-9_-]{0,63}\\.dict\\.yaml"))),
              "无效的下载词库");
        return (downloaded ? "dicts/" : "resource_imports/" + kind + "/") + file;
    }
    string ref() const {
        auto p = path();
        return kind == "dictionary" ? p.substr(0, p.size() - 10) : p;
    }
};
struct Binding {
    string kind, symbol, file;
    bool enabled, original;
    Group key() const { return {kind, symbol}; }
};
struct Library {
    std::vector<Asset> assets;
    std::vector<Binding> bindings;
    Asset *find(const string &kind, const string &file) {
        for (auto &a : assets)
            if (a.kind == kind && a.file == file)
                return &a;
        return nullptr;
    }
    explicit Library(const fs::path &path) {
        if (!regular(path))
            return;
        const auto doc = ParseYaml(read(path), true);
        // Kotlin serialization omits empty lists and fields with default values.
        const auto list = [&](const char *key) {
            auto node = Member(doc, key);
            if (!node.IsDefined()) return YAML::Node(YAML::NodeType::Sequence);
            check(node.IsSequence(), "导入清单损坏");
            return node;
        };
        std::set<Group> names;
        for (const auto &v : list("assets")) {
            Asset a{lower(v["kind"].as<string>()), v["file"].as<string>(), v["name"].as<string>(),
                    v["downloaded"].as<bool>(false)};
            a.path();
            check(names.emplace(a.kind, lower(a.file)).second, "清单中有重复文件");
            assets.push_back(a);
        }
        std::set<std::pair<Group, string>> seen;
        for (const auto &v : list("bindings")) {
            Binding b{lower(v["kind"].as<string>()), v["symbol"].as<string>(), v["file"].as<string>(),
                      v["enabled"].as<bool>(true), v["originalLocal"].as<bool>(false)};
            check(symbolOK(b.symbol) && find(b.kind, b.file) &&
                      seen.emplace(b.key(), b.kind == "auxiliary" ? "" : b.file).second,
                  "清单中有无效或重复的挂载");
            bindings.push_back(b);
        }
    }
    string json() const {
        string s = R"({"assets":[)";
        for (auto &a : assets) {
            if (s.back() != '[')
                s += ',';
            s += "{\"kind\":" + quote(kindName(a.kind)) + ",\"file\":" + quote(a.file) +
                 ",\"name\":" + quote(a.name) + ",\"downloaded\":" + flag(a.downloaded) + "}";
        }
        s += "],\"bindings\":[";
        for (auto &b : bindings) {
            if (s.back() != '[')
                s += ',';
            s += "{\"kind\":" + quote(kindName(b.kind)) + ",\"file\":" + quote(b.file) +
                 ",\"symbol\":" + quote(b.symbol) + ",\"enabled\":" + flag(b.enabled) +
                 ",\"originalLocal\":" + flag(b.original) + "}";
        }
        return s + "]}";
    }
};
std::vector<Target> targets(const fs::path &root, const fs::path &shared) {
    std::vector<Target> out;
    const auto build = root / "build";
    check(fs::is_directory(fs::symlink_status(build)), "请先部署输入方案");
    const auto active = ParseYaml(read(build / "default.yaml"), false)["schema_list"];
    std::set<string> selected;
    for (const auto &item : active)
        selected.insert(Scalar(item["schema"]));
    // A schema may share a compiled table before it has ever been enabled.
    // Include literal declarations from inactive owners in the same operation.
    std::set<string> names;
    for (const auto &dir : {root, shared}) {
        for (const auto &file : fs::directory_iterator(dir)) {
            auto name = file.path().filename().string();
            if (ends(name, ".schema.yaml") && safeName(name))
                names.insert(name);
        }
    }
    for (const auto &name : names) {
        const auto id = name.substr(0, name.size() - 12);
        if (!safeName(id))
            continue;
        const auto source = regular(root / name) ? root / name : shared / name;
        if (!regular(source))
            continue;
        const auto compiled = build / name;
        const bool deployed = regular(compiled);
        if (selected.count(id) && !deployed)
            continue;
        const auto schema = ParseYaml(read(deployed ? compiled : source), false);
        if (Scalar(schema["schema"]["schema_id"]) != id || !schema["build"].IsMap())
            continue;
        for (const auto &item : schema["build"]) {
            auto symbol = Scalar(item.first);
            if (!symbolOK(symbol) || !item.second.IsMap())
                continue;
            auto kind = Scalar(Member(item.second, "type"));
            if (kind == "rewrite") {
                if (Member(item.second, "preset").IsDefined() ||
                    !Member(item.second, "files").IsSequence())
                    continue;
            } else if (kind != "dictionary" && kind != "auxiliary")
                continue;
            auto label = Scalar(Member(item.second, "label"));
            out.push_back({id,
                           selected.count(id) ? schema["schema"]["name"].as<string>(id) : "",
                           kind,
                           symbol,
                           label.empty() ? symbol : label,
                           source,
                           {}});
            out.back().effective = Refs(schema, symbol, out.back().field());
        }
    }
    std::sort(out.begin(), out.end(), [](const Target &a, const Target &b) {
        return std::tie(a.schema, a.kind, a.symbol) < std::tie(b.schema, b.kind, b.symbol);
    });
    return out;
}
string catalog(const std::vector<Target> &targets, const Library &library) {
    string s = R"({"targets":[)";
    for (const auto &t : targets)
        if (!t.title.empty()) {
            if (s.back() != '[')
                s += ',';
            string warning;
            for (auto &b : library.bindings)
                if (b.key() == t.key()) {
                    const auto &vals = t.effective;
                    auto a = std::find_if(library.assets.begin(), library.assets.end(), [&](auto &x) {
                        return x.kind == b.kind && x.file == b.file;
                    });
                    if ((std::find(vals.begin(), vals.end(), a->ref()) != vals.end()) != b.enabled)
                        warning = "挂载配置与清单不一致，请重新应用";
                }
            s += "{\"warning\":" + quote(warning) + ",\"scheme\":" + quote(t.schema) +
                 ",\"title\":" + quote(t.title) + ",\"kind\":" + quote(kindName(t.kind)) +
                 ",\"symbol\":" + quote(t.symbol) + ",\"label\":" + quote(t.label) + "}";
        }
    return s + "]," + library.json().substr(1);
}

// All files live on the same volume. Hold originals until the kernel has
// successfully rebuilt and verified every affected declaration.
class Transaction {
    fs::path root;
    std::map<fs::path, std::optional<fs::path>> undo;
    std::vector<std::unique_ptr<Temp>> temps;
    fs::path save(const fs::path &p) {
        auto temp = std::make_unique<Temp>(p.parent_path());
        fs::copy_file(p, temp->path, fs::copy_options::overwrite_existing);
        temps.push_back(std::move(temp));
        return temps.back()->path;
    }

  public:
    explicit Transaction(fs::path r) : root(std::move(r)) {}
    fs::path stage(const string &name) {
        auto path = root / name;
        directory(path.parent_path());
        if (!undo.count(path)) {
            if (regular(path))
                undo[path] = save(path);
            else
                undo[path] = std::nullopt;
        }
        return path;
    }
    void copy(const fs::path &source, const string &name) {
        check(regular(source), "源文件不存在");
        auto dest = stage(name);
        Temp temp(dest.parent_path());
        fs::copy_file(source, temp.path, fs::copy_options::overwrite_existing);
        temp.publish(dest);
    }
    void rollback() {
        for (const auto &[path, backup] : undo) {
            if (backup)
                fs::rename(*backup, path);
            else
                fs::remove(path);
        }
    }
};

string assetName(const fs::path &file, const string &kind) {
    const auto name = file.filename().string();
    check(file.is_absolute() && regular(file) && fs::file_size(file) > 0 &&
              fs::file_size(file) <= 512ULL * 1024 * 1024,
          "请选择非空的常规文件，最大 512 MiB");
    if (kind != "dictionary")
        return name.substr(0, name.size() - suffix(kind).size());
    std::ifstream input(file, std::ios::binary);
    string header(65536, '\0');
    input.read(header.data(), header.size());
    header.resize(input.gcount());
    std::istringstream lines(header);
    string line, text;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line == "...") {
            auto title = Scalar(Member(ParseYaml(text, true), "name"));
            check(!title.empty() && title.size() <= 240, "词库头部缺少 name");
            return title;
        }
        text += line + "\n";
    }
    throw std::runtime_error("词库应包含 YAML 头部和独占一行的 ...");
}
string apply(const fs::path &root, const fs::path &shared, const YAML::Node &job, WXDeploy deploy,
             void *ctx) {
    const auto imports = root / "resource_imports";
    if (fs::exists(fs::symlink_status(imports)))
        directory(imports);
    const string manifest = "resource_imports/manifest.json";
    auto action = job["action"].as<string>();
    const auto docs = targets(root, shared);
    if (action == "list")
        return catalog(docs, Library(root / manifest));
    check(deploy != nullptr, "请在输入法内执行挂载");
    directory(imports);
    Lock lock(imports / ".lock");
    auto old = Library(root / manifest), next = old;
    auto scheme = job["scheme"].as<string>(), symbol = job["symbol"].as<string>(),
         kind = lower(job["kind"].as<string>());
    Group group{kind, symbol};
    suffix(kind);
    if (action != "delete")
        check(std::any_of(
                  docs.begin(), docs.end(),
                  [&](auto &d) { return d.schema == scheme && !d.title.empty() && d.key() == group; }),
              "该方案未启用或资源声明已变化，请刷新");
    directory(imports / kind);
    if (fs::exists(fs::symlink_status(root / "dicts")))
        directory(root / "dicts");
    Transaction txn(root);
    std::map<string, fs::path> affected;
    std::set<Group> groups;
    std::map<Group, Strings> refs;
    std::map<Group, std::set<string>> removed;
    auto rebuild = [&] {
        if (affected.empty())
            return true;
        // A newly written patch can have the same mtime (seconds) as the
        // previous one. Invalidate only its compiled declaration. Inactive
        // owners must not independently overwrite shared binary resources.
        for (auto &[id, source] : affected) {
            auto path = root / "build" / (id + ".schema.yaml");
            if (regular(path))
                fs::remove(path);
            auto active = std::any_of(docs.begin(), docs.end(), [&](const auto &d) {
                return d.schema == id && !d.title.empty();
            });
            if (!active && !deploy(path.filename().c_str(), ctx))
                return false;
        }
        return deploy(nullptr, ctx);
    };
    bool compiling = false;
    try {
        const bool importing = action == "import" || action == "replace";
        Strings files;
        if (importing) {
            check(job["paths"].IsSequence() && job["paths"].size() && job["paths"].size() <= 128 &&
                      (kind != "auxiliary" || job["paths"].size() == 1),
                  "每次可导入 1 至 128 个文件，辅助码每次一个");
            std::set<string> names;
            for (const auto &item : job["paths"]) {
                fs::path source(item.as<string>());
                const auto name = source.filename().string();
                check(names.insert(lower(name)).second, "有同名文件，请分别导入");
                Asset asset{kind, name, assetName(source, kind)};
                auto existing = next.find(kind, name);
                if (action == "replace" || existing) {
                    check(existing && (action != "replace" ||
                                       (job["paths"].size() == 1 && job["file"].as<string>() == name)),
                          "请重新选择同名的本地文件");
                    asset.downloaded = existing->downloaded;
                    *existing = asset;
                    for (auto &b : next.bindings)
                        if (b.kind == kind && b.file == name && b.enabled)
                            groups.insert(b.key());
                    files.push_back(name);
                } else {
                    for (auto &a : next.assets)
                        check(a.kind != kind || lower(a.file) != lower(name),
                              "已有同名文件，请从库中挂载或重新导入");
                    check(!regular(root / asset.path()), "目录中已有同名文件");
                    next.assets.push_back(asset);
                    files.push_back(name);
                }
                txn.copy(source, asset.path());
            }
        } else
            files.push_back(job["file"].as<string>());
        for (auto &file : files) {
            auto asset = next.find(kind, file);
            check(asset != nullptr, "文件不在导入清单中");
            auto &bindings = next.bindings;
            auto it = std::find_if(bindings.begin(), bindings.end(),
                                   [&](auto &b) { return b.key() == group && b.file == file; });
            if (action == "delete") {
                check(std::none_of(bindings.begin(), bindings.end(),
                                   [&](auto &b) { return b.kind == kind && b.file == file; }),
                      "请先移除该文件的全部挂载");
                std::set<string> checked;
                for (const auto &doc : docs) {
                    if (!checked.insert(doc.schema).second)
                        continue;
                    auto custom = root / (doc.schema + ".custom.yaml");
                    for (const auto &path :
                         {doc.source, custom, root / "build" / (doc.schema + ".schema.yaml")})
                        if (regular(path))
                            check(!ContainsReference(ParseYaml(read(path), false), asset->ref()),
                                  "还有方案引用该文件");
                }
                fs::remove(txn.stage(asset->path()));
                next.assets.erase(next.assets.begin() + (asset - next.assets.data()));
                continue;
            }
            groups.insert(group);
            if (action == "attach" || action == "import" || action == "replace") {
                if (it != bindings.end()) {
                    it->enabled = true;
                    continue;
                }
                check(regular(root / asset->path()), "文件已挂载或不存在");
                if (kind == "auxiliary") {
                    bindings.erase(std::remove_if(bindings.begin(), bindings.end(),
                                                  [&](auto &b) { return b.key() == group; }),
                                   bindings.end());
                }
                bindings.push_back({kind, symbol, file, true, false});
            } else {
                check(it != bindings.end(), "挂载已变化，请刷新");
                if (action == "remove")
                    bindings.erase(it);
                else {
                    check(action == "enable" || action == "disable", "未知挂载操作");
                    it->enabled = action == "enable";
                    if (it->enabled)
                        check(regular(root / asset->path()), "挂载来源已丢失");
                }
            }
        }
        for (auto &key : groups) {
            for (auto &b : old.bindings)
                if (b.key() == key)
                    removed[key].insert(old.find(kind, b.file)->ref());
            for (auto &b : next.bindings)
                if (b.key() == key && b.enabled)
                    refs[key].push_back(next.find(kind, b.file)->ref());
            bool found = false;
            for (const auto &d : docs)
                if (d.key() == key) {
                    found = true;
                    bool changed = false;
                    {
                        string path = d.schema + ".custom.yaml";
                        const auto original = regular(root / path) ? read(root / path) : "";
                        for (auto &ref : Refs(ParseYaml(read(d.source), false), d.symbol, d.field()))
                            check(!removed[key].count(ref) &&
                                      std::find(refs[key].begin(), refs[key].end(), ref) ==
                                          refs[key].end(),
                                  "该词库已由方案直接引用");
                        auto patched =
                            EditPatch(original, d.symbol, d.field(), removed[key], refs[key]);
                        changed = original != patched || importing;
                        if (original != patched) {
                            directory(imports / "patch_backups");
                            const auto backup = "resource_imports/patch_backups/" + path;
                            if (regular(root / path) && !regular(root / backup))
                                txn.copy(root / path, backup);
                            write(txn.stage(path), patched);
                        }
                    }
                    if (changed)
                        affected[d.schema] = d.source;
                }
            check(found, "资源所属方案不可用，请重新部署");
        }
        const auto encoded = next.json();
        check(next.assets.size() <= 2000 && next.bindings.size() <= 8000 &&
                  encoded.size() <= kMaxMetadata,
              "导入清单过大");
        write(txn.stage(manifest), encoded);
        compiling = true;
        check(rebuild(), "词库部署失败，已回滚导入");
        for (auto &[id, source] : affected) {
            auto built = ParseYaml(read(root / "build" / (id + ".schema.yaml")), false);
            for (auto &d : docs)
                if (d.schema == id && groups.count(d.key())) {
                    auto list = Refs(built, d.symbol, d.field());
                    const auto &expected = refs[d.key()];
                    auto has = [](const auto &v, const auto &item) {
                        return std::find(v.begin(), v.end(), item) != v.end();
                    };
                    for (auto &v : expected)
                        check(has(list, v), "部署后未找到新挂载");
                    for (auto &v : removed[d.key()])
                        check(has(list, v) == has(expected, v), "仍有其他配置引用此挂载");
                }
        }
        return "{\"updated\":" + std::to_string(affected.size()) + "}";
    } catch (...) {
        txn.rollback();
        if (compiling)
            check(rebuild(), "源文件已恢复，请重新部署以修复编译产物");
        throw;
    }
}

bool moveDevice(const fs::path &from, const fs::path &to) {
#ifdef __APPLE__
    return renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) == 0;
#else
    return renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0;
#endif
}
} // namespace
} // namespace wanxiang

extern "C" char *WXResources(const char *user, const char *shared, const char *request, WXDeploy deploy,
                             void *ctx) {
    return wanxiang::result(
        [&] { return wanxiang::apply(user, shared, YAML::Load(request), deploy, ctx); });
}

extern "C" char *WXChangeLocation(const char *user, const char *directory, const char *id,
                                  WXDeploy reload, void *ctx) {
    using namespace wanxiang;
    return result([&] {
        const fs::path path = fs::path(user) / "installation.yaml", next(directory);
        const string before = read(path);
        auto config = patch::ParseYaml(before, true);
        const string old = config["installation_id"].as<string>();
        const fs::path prev = config["sync_dir"].as<string>((path.parent_path() / "sync").string());
        check(next.is_absolute() && prev.is_absolute() && safeName(old) && safeName(id) && reload,
              "同步目录或 ID 无效");
        const bool rename = old != id;
        check(rename ? next == prev : fs::is_directory(fs::symlink_status(next)),
              "请分别修改同步目录和 ID");
        bool moved = false;
        if (rename) {
            check(!fs::exists(fs::symlink_status(next / id)), "该同步 ID 已占用");
            if (fs::exists(fs::symlink_status(prev / old))) {
                check(fs::is_directory(fs::symlink_status(prev / old)) &&
                          moveDevice(prev / old, next / id),
                      "无法重命名设备目录");
                moved = true;
            }
        }
        try {
            config["installation_id"] = string(id);
            config["sync_dir"] = next.string();
            write(path, YAML::Dump(config) + "\n");
            check(reload(nullptr, ctx), "内核未能刷新同步位置");
            return string("{}");
        } catch (...) {
            if (moved)
                check(moveDevice(next / id, prev / old), "无法恢复设备目录，请检查同步目录");
            write(path, before);
            check(reload(nullptr, ctx), "无法恢复同步配置");
            throw;
        }
    });
}

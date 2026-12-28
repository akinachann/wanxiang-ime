// SPDX-License-Identifier: GPL-2.0-or-later
#include "rimeengine.h"
#include "rimeservice.h"
#include "rimestate.h"
#include "desktop.h"
#include <fcitx-utils/misc.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <stdio.h>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <rime/algo/fs.h>
#include <rime/config.h>
#include <rime/deployer.h>
#include <rime/lever/switcher_settings.h>
#include <rime/lever/user_dict_manager.h>
#include <rime/path_resolver.h>
#include <rime/service.h>

namespace fcitx::rime {
namespace {
namespace fs = std::filesystem;
using Strings = std::vector<std::string>;

[[noreturn]] void rejected(const char *reason) {
    throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.Rejected", reason);
}

::rime::Deployer &idleDeployer() {
    auto &deployer = ::rime::Service::instance().deployer();
    if (deployer.IsWorking() || deployer.HasPendingTasks()) {
        throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.Busy",
                                    "Wanxiang is performing maintenance");
    }
    return deployer;
}

// Levers scans both directories. Its selection is the compiled default.yaml,
// which can differ from available sources and from successfully built schemas.
class Catalog : public ::rime::SwitcherSettings {
  public:
    explicit Catalog(::rime::Deployer &deployer) : SwitcherSettings(&deployer) {
        std::error_code ec;
        const bool loaded = Load();
        const auto patch = deployer.user_data_dir / "default.custom.yaml";
        writable = (loaded || !fs::exists(patch, ec)) && !ec &&
                   (custom_config_.IsNull("patch") || custom_config_.GetMap("patch"));
    }

    bool writeSelection(const Strings &ids) {
        if (!writable || !Select(ids) || !Save()) {
            return false;
        }
        // Levers reports whether the configuration was modified, even when
        // saving the YAML failed. Verify the patch before restarting EVO.
        ::rime::Config saved;
        const auto patch = deployer_->user_data_dir / "default.custom.yaml";
        if (!saved.LoadFromFile(patch)) {
            return false;
        }
        const auto list = saved.GetList("patch/schema_list");
        if (!list || list->size() != ids.size()) {
            return false;
        }
        for (size_t i = 0; i < ids.size(); ++i) {
            std::string actual;
            if (!saved.GetString("patch/schema_list/@" + std::to_string(i) + "/schema", &actual) ||
                actual != ids[i]) {
                return false;
            }
        }
        // EVO compares source timestamps in whole seconds. Two selections
        // in the same second must still invalidate the previous build.
        int recorded = 0;
        if (config_.GetInt("__build_info/timestamps/default.custom", &recorded)) {
            std::error_code ec;
            const auto written = fs::last_write_time(patch, ec);
            if (ec) return false;
            if (::rime::filesystem::to_time_t(written) == recorded) {
                fs::last_write_time(patch, written + std::chrono::seconds(1), ec);
                if (ec) return false;
            }
        }
        return true;
    }

  private:
    bool writable = false;
};

std::string resourceOperation(::rime::Deployer &d, const std::string &request, rime_api_t *api) {
    const auto rebuild = [](const char *file, void *ctx) -> bool {
        auto *rime = static_cast<rime_api_t *>(ctx);
        return file ? rime->deploy_config_file(file, "schema/version") : rime->deploy();
    };
    std::unique_ptr<char, decltype(&free)> reply(
        WXResources(d.user_data_dir.c_str(), d.shared_data_dir.c_str(), request.c_str(),
                    api ? +rebuild : nullptr, api), &free);
    return reply ? reply.get() : R"({"error":"无法读取资源"})";
}

class ResourceTask final : public ::rime::DeploymentTask {
  public:
    ResourceTask(std::string request, rime_api_t *api, std::shared_ptr<std::string> result)
        : request_(std::move(request)), api_(api), result_(std::move(result)) {}
    bool Run(::rime::Deployer *d) override {
        *result_ = resourceOperation(*d, request_, api_);
        return result_->starts_with(R"({"updated":)");
    }
  private:
    std::string request_;
    rime_api_t *api_;
    std::shared_ptr<std::string> result_;
};

class DictionaryTask final : public ::rime::DeploymentTask {
  public:
    DictionaryTask(std::string action, std::string name, ::rime::path file)
        : action_(std::move(action)), name_(std::move(name)), file_(std::move(file)) {}

    bool Run(::rime::Deployer *deployer) override {
        ::rime::UserDictManager manager(deployer);
        // Only take LevelDB locks here, after releasing sessions and prewarm.
        Strings local;
        if (!manager.GetUserDictList(&local) ||
            std::find(local.begin(), local.end(), name_) == local.end()) {
            return false;
        }
        if (action_ == "backup") {
            return manager.Backup(name_);
        }
        if (action_ == "restore") {
            return manager.Restore(file_);
        }
        if (action_ == "import") {
            return manager.Import(name_, file_) >= 0;
        }
        // Export to a private staging directory. Publish without replacing
        // an existing file, including one created while the export runs.
        auto pattern = (file_.parent_path() / ".wanxiang-XXXXXX").string();
        if (!mkdtemp(pattern.data())) {
            return false;
        }
        const ::rime::path staging = fs::path(pattern) / file_.filename();
        std::error_code ec;
        const bool written = manager.Export(name_, staging) >= 0;
        const bool published = written && renameat2(AT_FDCWD, staging.c_str(), AT_FDCWD,
                                                    file_.c_str(), RENAME_NOREPLACE) == 0;
        fs::remove(staging, ec);
        fs::remove(pattern, ec);
        return published;
    }

  private:
    std::string action_;
    std::string name_;
    ::rime::path file_;
};

} // namespace

std::vector<RimeService::SchemaEntry> RimeService::listSchemaCatalog() {
    Catalog catalog(idleDeployer());
    std::set<std::string> deployed;
    for (const auto &schema : listSettingsSchemas()) {
        deployed.insert(std::get<0>(schema.data()));
    }
    std::vector<SchemaEntry> result;
    std::set<std::string> seen;
    auto append = [&](const ::rime::SchemaInfo &item, bool enabled) {
        if (seen.insert(item.schema_id).second) {
            result.emplace_back(item.schema_id, item.name, enabled,
                                deployed.contains(item.schema_id));
        }
    };
    for (const auto &id : catalog.selection()) {
        for (const auto &item : catalog.available()) {
            if (id == item.schema_id) {
                append(item, true);
                break;
            }
        }
    }
    for (const auto &item : catalog.available()) {
        append(item, false);
    }
    return result;
}

void RimeService::deploySchemas(const Strings &ids) {
    {
        Catalog catalog(idleDeployer());
        if (ids.empty()) {
            rejected("Enable at least one scheme");
        }
        std::set<std::string> available;
        for (const auto &item : catalog.available()) {
            available.insert(item.schema_id);
        }
        for (const auto &id : ids) {
            if (!available.erase(id)) {
                rejected("Unknown or duplicate scheme");
            }
        }
        if (catalog.selection() != ids && !catalog.writeSelection(ids)) {
            rejected("Cannot update default.custom.yaml");
        }
    }
    engine_->deploy();
}

void RimeService::redeploy() {
    idleDeployer();
    if (auto *state = currentState()) {
        if (auto session = state->session(false)) {
            const char *text = engine_->api()->get_input(session);
            if (text && *text)
                throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.Busy", "正在输入");
        }
    }
    engine_->deploy();
}

Strings RimeService::userDataPaths() {
    const auto &deployer = idleDeployer();
    return {deployer.user_data_dir.string(), deployer.sync_dir.string(), deployer.user_id};
}

void RimeService::changeSyncLocation(const std::string &directory, const std::string &id) {
    auto &deployer = idleDeployer();
    const ::rime::path next(directory);
    const auto &current = deployer.sync_dir;
    const auto &previous = deployer.user_id;
    const bool rename = previous != id;
    std::error_code ec;
    if (!next.is_absolute() || !::rime::safe_path::ValidRelativeName(id, false) ||
        id.front() == '.' || id.size() > 255 ||
        (rename && (current != next || !::rime::safe_path::ValidRelativeName(previous, false))) ||
        (!rename && !fs::is_directory(next, ec))) {
        rejected("Invalid sync directory or device ID");
    }
    const auto path = deployer.user_data_dir / "installation.yaml";
    ::rime::Config config;
    std::string stored;
    if (!config.LoadFromFile(path) || !config.GetString("installation_id", &stored) ||
        stored != previous) {
        rejected("Refresh the current installation first");
    }
    const auto oldDir = current / previous;
    const auto newDir = current / id;
    bool moved = false;
    if (rename) {
        if (fs::symlink_status(newDir, ec).type() != fs::file_type::not_found) {
            rejected("The new device directory already exists");
        }
        if (fs::exists(oldDir, ec)) {
            if (!fs::is_directory(fs::symlink_status(oldDir, ec)) || ec) {
                rejected("Invalid device directory");
            }
            if (renameat2(AT_FDCWD, oldDir.c_str(), AT_FDCWD, newDir.c_str(), RENAME_NOREPLACE) !=
                0) {
                rejected("Could not rename device directory");
            }
            moved = true;
        }
        if (ec) {
            rejected("Could not rename device directory");
        }
    }
    if (!config.SetString("installation_id", id) || !config.SetString("sync_dir", directory) ||
        !config.SaveToFile(path)) {
        if (moved) {
            if (renameat2(AT_FDCWD, newDir.c_str(), AT_FDCWD, oldDir.c_str(), RENAME_NOREPLACE) !=
                0) {
                rejected("Unable to restore the previous device directory");
            }
        }
        rejected("Could not save installation.yaml");
    }
    deployer.user_id = id;
    deployer.sync_dir = next;
}

std::string RimeService::resourceCatalog() {
    return resourceOperation(idleDeployer(), R"({"action":"list"})", nullptr);
}

std::string RimeService::lastResourceResult() {
    idleDeployer();
    return resourceResult_ ? *resourceResult_ : "{}";
}

void RimeService::applyResource(const std::string &request) {
    auto &d = idleDeployer();
    if (request.empty() || request.size() > 65536) rejected("Invalid resource request");
    auto *api = engine_->api();
    engine_->releaseAllSession(true);
    api->cleanup_all_sessions();
    api->release_prewarm();
    resourceResult_ = std::make_shared<std::string>();
    d.ScheduleTask(std::make_shared<ResourceTask>(request, api, resourceResult_));
    if (!d.StartMaintenance()) rejected("Unable to start resource maintenance");
}

void RimeService::reloadSchedule() {
    syncTimer_.reset();
    const auto user = ::rime::Service::instance().deployer().user_data_dir.string();
    const auto due = WXNextSync(user.c_str(), std::time(nullptr));
    if (!due || !engine_->dbus()) return;
    syncTimer_ = engine_->instance()->eventLoop().addTimeEvent(
        CLOCK_REALTIME, due * 1000000ULL, 1000000,
        [this, user](EventSourceTime *timer, uint64_t) {
            const auto current = std::time(nullptr);
            auto next = WXNextSync(user.c_str(), current);
            if (!next) return false;
            bool idle = !engine_->api()->is_maintenance_mode();
            if (idle) {
                if (auto *state = currentState()) {
                    if (auto session = state->session(false)) {
                        const char *input = engine_->api()->get_input(session);
                        idle = !input || !*input;
                    }
                }
            }
            if (idle) startProcess({"wanxiang-settings", "--scheduled-sync"});
            else next = current + 60;
            timer->setTime(next * 1000000ULL);
            timer->setOneShot();
            return true;
        });
    syncTimer_->setOneShot();
}

void RimeService::manageUserDictionary(const std::string &action, const std::string &name,
                                       const std::string &file) {
    auto &deployer = idleDeployer();
    auto *api = engine_->api();
    if ((action == "sync" || action == "scheduled-sync") && name.empty() && file.empty()) {
        if (action == "scheduled-sync") {
            if (auto *state = currentState()) {
                if (auto session = state->session(false)) {
                    if (const auto *text = api->get_input(session); text && *text)
                        rejected("Composition in progress");
                }
            }
        }
        engine_->releaseAllSession(true);
        if (!api->sync_user_data()) {
            rejected("Unable to start synchronization");
        }
        return;
    }
    const ::rime::path path(file);
    if (!::rime::safe_path::ValidRelativeName(name, false) || name.front() == '.' ||
        (action != "backup" && action != "restore" && action != "import" && action != "export") ||
        (action == "backup" ? !file.empty()
                            : (!path.is_absolute() || path.filename() != name + ".userdb.tsv"))) {
        rejected("Invalid user dictionary operation or snapshot name");
    }
    std::error_code ec;
    if ((action == "restore" &&
         ::rime::safe_path::ExistingFileNoSymlinks(deployer.sync_dir, path).empty()) ||
        (action == "import" && !fs::is_regular_file(fs::symlink_status(path, ec))) ||
        (action == "export" && (fs::exists(path, ec) || ec))) {
        rejected("Invalid snapshot path or destination already exists");
    }
    engine_->releaseAllSession(true);
    api->cleanup_all_sessions();
    api->release_prewarm();
    deployer.ScheduleTask(std::make_shared<DictionaryTask>(action, name, path));
    if (!deployer.StartMaintenance()) {
        rejected("Unable to start dictionary maintenance");
    }
}

} // namespace fcitx::rime

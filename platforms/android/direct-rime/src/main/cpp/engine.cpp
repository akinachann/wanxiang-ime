#include "engine.h"
#include "io-trace.h"
#include <cstring>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <set>
#include <rime_levers_api.h>
#include <stdexcept>
#include <string_view>
#include <utility>
#if INPUT_DIAGNOSTICS
#include <sys/resource.h>
#endif
#ifdef __ANDROID__
#include <android/trace.h>
#endif

namespace direct_rime {
namespace {
template <typename Cleanup>
class ScopeExit {
public:
    explicit ScopeExit(Cleanup cleanup) : cleanup_(std::move(cleanup)) {}
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
    ~ScopeExit() { cleanup_(); }
private:
    Cleanup cleanup_;
};
template <typename Cleanup> ScopeExit(Cleanup) -> ScopeExit<Cleanup>;

struct Trace {
    explicit Trace(const char* name) {
#ifdef __ANDROID__
        ATrace_beginSection(name);
#else
        (void)name;
#endif
    }
    ~Trace() {
#ifdef __ANDROID__
        ATrace_endSection();
#endif
    }
};
struct TimedTrace {
    Trace trace;
#if INPUT_DIAGNOSTICS
    int64_t& elapsed;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    TimedTrace(const char* name, int64_t& elapsed) : trace(name), elapsed(elapsed) {}
    ~TimedTrace() {
        elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
    }
#else
    TimedTrace(const char* name, int64_t&) : trace(name) {}
#endif
};
struct CoreTrace {
    TimedTrace trace;
#if INPUT_DIAGNOSTICS
    std::array<int64_t, 16>& timing;
    IoScope io;
    rusage before{};
    bool valid;
    CoreTrace(const char* name, std::array<int64_t, 16>& values)
        : trace(name, values[0]), timing(values), valid(getrusage(RUSAGE_THREAD, &before) == 0) {}
    ~CoreTrace() {
        std::copy(io.values.nanos.begin(), io.values.nanos.end(), timing.begin() + 10);
        timing[15] = io.values.calls;
        rusage after{};
        if (!valid || getrusage(RUSAGE_THREAD, &after) != 0) {
            std::fill(timing.begin() + 5, timing.begin() + 10, -1);
            return;
        }
        auto cpu = [](const rusage& usage) -> int64_t {
            return (static_cast<int64_t>(usage.ru_utime.tv_sec) + usage.ru_stime.tv_sec) * 1000000000LL +
                   (static_cast<int64_t>(usage.ru_utime.tv_usec) + usage.ru_stime.tv_usec) * 1000;
        };
        timing[5] = cpu(after) - cpu(before);
        timing[6] = after.ru_minflt - before.ru_minflt;
        timing[7] = after.ru_majflt - before.ru_majflt;
        timing[8] = after.ru_nvcsw - before.ru_nvcsw;
        timing[9] = after.ru_nivcsw - before.ru_nivcsw;
    }
#else
    CoreTrace(const char* name, std::array<int64_t, 16>& values) : trace(name, values[0]) {}
#endif
};
std::string safe(const char* value) { return value ? value : ""; }

std::vector<std::string> failedSchemas(RimeApi* api) {
    std::vector<std::string> failed;
#if defined(RIME_SCHEMA_PREWARM) && defined(RIME_DEPLOYMENT_FAILURE_SCOPE)
    if (RIME_API_AVAILABLE(api, get_deployment_result) &&
        RIME_API_AVAILABLE(api, free_deployment_result)) {
        RimeDeploymentResult result{};
        if (api->get_deployment_result(&result)) {
            ScopeExit cleanup([&] { api->free_deployment_result(&result); });
            for (size_t i = 0; i < result.failed_schemas.size; ++i)
                failed.push_back(safe(result.failed_schemas.list[i]));
        }
    }
#else
    (void)api;
#endif
    return failed;
}
// Exactly the mask used by fcitx5-rime, including IBus's virtual Super and release.
int rimeMask(int mask, bool release) {
    int states = mask & ((1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 6));
    if (states & (1 << 6)) states |= (1 << 26);
    if (release) states |= (1 << 30);
    return states;
}
}

bool utf16(const std::string& input, std::u16string& output) {
    output.clear();
    for (size_t i = 0; i < input.size();) {
        auto c = static_cast<unsigned char>(input[i++]);
        uint32_t cp = c;
        int n = 0;
        if (c >= 0xc2 && c <= 0xdf) { cp = c & 31; n = 1; }
        else if (c >= 0xe0 && c <= 0xef) { cp = c & 15; n = 2; }
        else if (c >= 0xf0 && c <= 0xf4) { cp = c & 7; n = 3; }
        else if (c >= 0x80) return false;
        if (i + n > input.size()) return false;
        for (int j = 0; j < n; ++j) {
            auto next = static_cast<unsigned char>(input[i++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 63);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) ||
            (n == 3 && cp < 0x10000) || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
            return false;
        if (cp <= 0xffff) output.push_back(static_cast<char16_t>(cp));
        else { cp -= 0x10000; output.push_back(0xd800 + (cp >> 10)); output.push_back(0xdc00 + (cp & 1023)); }
    }
    return true;
}

bool Snapshot::canReusePresentation(const Snapshot& previous) const {
    return !handled && commit.empty() && gate == Ready && previous.gate == Ready &&
        generation == previous.generation && optionsRevision == previous.optionsRevision &&
        tabsRevision == previous.tabsRevision &&
        ascii == previous.ascii && page == previous.page && lastPage == previous.lastPage &&
        cursor == previous.cursor && selStart == previous.selStart && selEnd == previous.selEnd &&
        highlighted == previous.highlighted &&
        preedit == previous.preedit && schema == previous.schema && schemaName == previous.schemaName &&
        preview == previous.preview && candidates == previous.candidates && comments == previous.comments &&
        tabs == previous.tabs && labels == previous.labels &&
        tabAliases == previous.tabAliases;
}
bool Snapshot::canCachePresentation() const {
    if (gate != Ready) return false;
    constexpr size_t maxBytes = 64 * 1024, maxStrings = 1024;
    size_t bytes = 0, strings = 0;
    auto fits = [&](const std::string& text) {
        if (text.size() > maxBytes - bytes) return false;
        bytes += text.size();
        return true;
    };
    for (const auto* text : {&commit, &preedit, &schema, &schemaName, &preview})
        if (!fits(*text)) return false;
    for (const auto* values : {&candidates, &comments, &tabs, &labels, &tabAliases}) {
        if (values->size() > maxStrings - strings) return false;
        strings += values->size();
        for (const auto& text : *values) if (!fits(text)) return false;
    }
    return true;
}

Engine::Engine(RimeApi* api) : api_(api), owner_(std::this_thread::get_id()) {}
void Engine::owner() const {
    if (owner_ != std::this_thread::get_id()) throw std::logic_error("librime thread owner violated");
}
void Engine::notification(void* context, RimeSessionId, const char* type, const char* value) {
    // librime can call this from its maintenance thread. Do not touch JNI/session state.
    auto* engine = static_cast<Engine*>(context);
    const std::string_view category = type ? type : "";
    if (category == "schema" || category == "option" || category == "setting")
        ++engine->optionsRevision_;
    if (category != "deploy") return;

    // Deployment and user-data sync share this notification channel. The owner
    // joins the worker before accepting results for another operation.
    const std::string_view message = value ? value : "";
    const auto next = message == "start" ? MaintenanceResult::Started
        : message == "success" ? MaintenanceResult::Succeeded
        : message == "failure" ? MaintenanceResult::Failed : MaintenanceResult::Idle;
    if (next == MaintenanceResult::Idle) return;
    auto current = engine->maintenanceResult_.load();
    while (current != MaintenanceResult::Idle && current != MaintenanceResult::Failed) {
        // A new start invalidates an earlier success. A failure is sticky until
        // the joined operation ends, even if the worker emits another result.
        if (engine->maintenanceResult_.compare_exchange_weak(current, next)) return;
    }
}
bool Engine::start(const std::string& shared, const std::string& user,
                   const std::string& version, bool fullCheck, int minLogLevel,
                   bool keepFailedWorkspace) {
    Trace trace("rime.direct.initialize");
    owner();
    if (started_) throw std::logic_error("engine already started");
    shared_ = shared; user_ = user; version_ = version;
    minLogLevel_ = std::clamp(minLogLevel, 0, 3);
    initialize(fullCheck);
    if (fullCheck && deployFailed_.load()) {
        const auto failed = failedSchemas(api_);
        // Built-in startup may retain a known failed workspace for management.
        // The input gate remains DeployFailed; strict activation/update callers
        // still throw and roll back exactly as before.
        if (keepFailedWorkspace && !failed.empty()) return false;
        std::string message = "部署失败";
        if (!failed.empty()) {
            message += "：";
            for (size_t i = 0; i < failed.size(); ++i) {
                if (i) message += "、";
                message += failed[i];
            }
        }
        message += "。请查看实时日志，修正配置后重新部署";
        stop();
        throw std::runtime_error(message);
    }
    return !deployFailed_.load();
}
void Engine::initialize(bool fullCheck) {
    deployedSchemaEntries_.reset();
    invalidateStatusCache();
    deployFailed_.store(false);
    deployDegraded_.store(false);
    // fullCheck requests a complete native maintenance check, not a clean build.
    // Keep compiled artifacts so Rime can decide which dependencies need rebuilding.
    RimeTraits traits{}; RIME_STRUCT_INIT(RimeTraits, traits);
    traits.shared_data_dir = shared_.c_str(); traits.user_data_dir = user_.c_str();
    traits.app_name = "rime.wanxiang.pinyin.ime"; traits.distribution_name = "万象拼音";
    traits.distribution_code_name = "wanxiang-ime-android"; traits.distribution_version = version_.c_str();
    // librime applies min_log_level in setup(), which runs once per process; a later start
    // cannot change it, so the developer switch takes effect after the app restarts.
    traits.log_dir = ""; traits.min_log_level = minLogLevel_;
    if (!setup_) { api_->setup(&traits); setup_ = true; }
    api_->initialize(&traits);
    started_ = true;
    saveOptionsLoaded_ = false; // a deployment can change switcher/save_options
    api_->set_notification_handler(notification, this);
    Trace maintenance("rime.direct.startup_maintenance");
    maintenanceResult_.store(MaintenanceResult::Requested);
    ScopeExit resetResult([&] { maintenanceResult_.store(MaintenanceResult::Idle); });
    const bool launched = api_->start_maintenance(fullCheck);
    api_->join_maintenance_thread();
    const auto result = maintenanceResult_.load();
    // Optional startup may find nothing to do and emit no notifications.
    // A forced check or a launched worker must have a terminal success.
    const bool noWork = !fullCheck && !launched && result == MaintenanceResult::Requested;
    deployFailed_.store(!noWork && (!launched || result != MaintenanceResult::Succeeded));
    if (result == MaintenanceResult::Failed) acceptPartialDeployment();
    // A workspace deployment compiles the enabled schemas. The resource manager also
    // needs the real, reconciled declarations of inactive schemas sharing a build
    // resource name. Compile their configurations with Rime's own compiler, without
    // selecting those schemas or building their dictionaries. Never do this on a
    // no-work startup, a settings page visit or a user dictionary sync.
    if (result == MaintenanceResult::Succeeded && RIME_API_AVAILABLE(api_, deploy_config_file)) {
        Trace supplementary("rime.direct.inactive_schema_configs");
        namespace fs = std::filesystem;
        std::set<std::string> files;
        for (const auto& directory : {shared_, user_}) {
            std::error_code ec;
            for (fs::directory_iterator it(fs::path(directory), ec), end;
                 !ec && it != end; it.increment(ec)) {
                std::error_code typeError;
                if (!it->is_regular_file(typeError)) continue;
                const auto name = it->path().filename().string();
                constexpr std::string_view suffix = ".schema.yaml";
                if (name.size() > suffix.size() &&
                    name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
                    files.insert(name);
            }
        }
        // The joined workspace deployment has already checked these configs.
        // Only its actual successful schema IDs are authoritative; never guess
        // from enabled IDs, output mtimes or existing compiled files.
#ifdef RIME_SCHEMA_PREWARM
        if (RIME_API_AVAILABLE(api_, get_deployment_result) &&
            RIME_API_AVAILABLE(api_, free_deployment_result)) {
            RimeDeploymentResult deployment{};
            if (api_->get_deployment_result(&deployment)) {
                ScopeExit cleanup([&] { api_->free_deployment_result(&deployment); });
                if (deployment.success) {
                    for (size_t i = 0; i < deployment.successful_schemas.size; ++i)
                        files.erase(safe(deployment.successful_schemas.list[i]) + ".schema.yaml");
                }
            }
        }
#endif
        // Older engines without a deployment result retain the previous
        // incremental configuration-check path for all candidates.
        for (const auto& name : files)
            api_->deploy_config_file(name.c_str(), "schema/version");
    }
}
void Engine::stop() {
    owner();
    deployedSchemaEntries_.reset();
    invalidateStatusCache();
    if (!started_) return;
    api_->join_maintenance_thread();
    if (session_) api_->destroy_session(session_);
    session_ = 0; active_ = false; sessionProgram_.clear(); tabs_.clear();
    clearCodeChoices();
    api_->set_notification_handler(nullptr, nullptr);
    api_->finalize(); started_ = false;
}
Gate Engine::gate(int64_t generation) const {
    if (generation != generation_) return Stale;
    if (!started_) return NoSession;
    if (api_->is_maintenance_mode()) return Maintenance;
    if (deployFailed_.load()) return DeployFailed;
    if (!active_ || !session_ || !api_->find_session(session_)) return NoSession;
    return Ready;
}
void Engine::clearSession() {
    invalidateStatusCache();
    clearCodeChoices();
    if (!session_) return;
#ifdef RIME_EVO_EDITOR_CONTEXT
    if (RIME_API_AVAILABLE(api_, set_editor_context))
        api_->set_editor_context(session_, nullptr);
#endif
    // Never learn or deliver unfinished input from the previous editor.
    api_->set_option(session_, "_no_learning", true);
    api_->clear_composition(session_);
    RimeCommit commit{}; RIME_STRUCT_INIT(RimeCommit, commit);
    if (api_->get_commit(session_, &commit)) {
        ScopeExit cleanup([&] { api_->free_commit(&commit); });
    }
    tabs_.clear();
}
Snapshot Engine::begin(int64_t generation, const std::string& program, bool noLearning) {
    Trace trace("rime.direct.bind");
    owner();
    timing_.fill(0);
    if (generation <= generation_) { Snapshot s; s.generation = generation; s.gate = Stale; return s; }
    invalidateStatusCache();
    ++optionsRevision_;
    generation_ = generation; active_ = false;
    { CoreTrace core("rime.direct.bind_core", timing_);
      if (started_ && !api_->is_maintenance_mode() && !deployFailed_.load()) {
        // Lua components can retain private context beyond clear_composition.
        // Do not carry that runtime across sensitive fields in either direction.
        const bool reuse = session_ && !noLearning && !sessionNoLearning_ &&
            !program.empty() && program == sessionProgram_ && api_->find_session(session_);
        if (reuse) {
            Trace reuseTrace("rime.direct.reuse_session");
            clearSession(); ++sessionsReused_;
        } else {
            if (session_) { clearSession(); api_->destroy_session(session_); }
            session_ = 0;
            if (!schemas().empty()) {
                Trace createTrace("rime.direct.create_session");
                session_ = api_->create_session();
                if (session_) {
                    ++sessionsCreated_;
                }
            }
        }
        if (session_) {
            sessionProgram_ = program;
            sessionNoLearning_ = noLearning;
            api_->set_option(session_, "_no_learning", noLearning);
            api_->set_property(session_, "client_app", program.c_str());
#ifdef RIME_EVO_CODE_CHOICE_PREPARE
            if (RIME_API_AVAILABLE(api_, prepare_code_choice_layers))
                api_->prepare_code_choice_layers(session_);
#endif
            active_ = true;
        }
      } }
    return snapshot(generation);
}
Snapshot Engine::end(int64_t generation) {
    owner();
    if (generation == generation_) {
        invalidateStatusCache();
        Trace trace("rime.direct.end_binding");
        if (active_) { clearSession(); ++sessionsEnded_; }
        active_ = false;
    }
    return snapshot(generation);
}
std::vector<int64_t> Engine::sessionStats() const {
    owner(); return {sessionsCreated_, sessionsReused_, sessionsEnded_};
}
std::array<int64_t, 16> Engine::operationTiming() const { owner(); return timing_; }
Snapshot Engine::key(int64_t generation, int sym, int mask, bool release, bool statistics) {
    owner();
    timing_.fill(0);
    if (gate(generation) != Ready) return snapshot(generation);
    const auto inputStatistics = captureInputStatistics(statistics);
    const int states = rimeMask(mask, release);
    bool handled;
    { CoreTrace trace("rime.direct.process_key", timing_); handled = api_->process_key(session_, sym, states); }
    return snapshot(generation, handled, inputStatistics);
}
bool Engine::setEditorContext(int64_t generation, uint64_t id, const std::optional<std::string>& before,
                              const std::optional<std::string>& after, int selection) {
    owner();
    if (gate(generation) != Ready) return false;
#ifdef RIME_EVO_EDITOR_CONTEXT
    if (RIME_API_AVAILABLE(api_, set_editor_context)) {
        RIME_STRUCT(RimeEditorContext, context);
        context.id = id;
        if (!sessionNoLearning_) {
            if (before) context.text_before = {before->data(), before->size()};
            if (after) context.text_after = {after->data(), after->size()};
            context.selection = static_cast<RimeEditorSelection>(selection);
        }
        return api_->set_editor_context(session_, &context);
    }
#else
    (void)id;
    (void)before;
    (void)after;
    (void)selection;
#endif
    return true; // Older SDKs continue without host-editor context.
}
void Engine::clearCodeChoices() {
    selectedCode_.reset();
#ifdef RIME_EVO_CODE_CHOICE_GRAPH
    picker_ = {};
#endif
}
void Engine::rememberCodeChoice(const Tab& choice) {
    selectedCode_.reset();
    if (!RIME_API_AVAILABLE(api_, get_input)) return;
    const char* input = api_->get_input(session_);
    if (!input) return;
    const std::string_view raw(input);
    if (choice.start <= raw.size() &&
        raw.substr(choice.start, choice.replacement.size()) == choice.replacement) {
        // Include any delimiter inserted by Rime. The selection survives edits after it.
        selectedCode_ = SelectedCode{
            choice.start, std::string(raw.substr(0, choice.start + choice.replacement.size())),
        };
    }
}
Snapshot Engine::action(int64_t generation, int64_t revision, int action, int index, const std::string& value, bool statistics) {
    Trace trace(action == 1 || action == 11 ? "rime.direct.select_candidate" : "rime.direct.action");
    owner();
    timing_.fill(0);
    if (gate(generation) != Ready) return snapshot(generation);
    if (revision != revision_) { Snapshot s; s.generation = generation; s.gate = Stale; return s; }
    const auto inputStatistics = captureInputStatistics(statistics);
    bool handled = action != 13;
    { CoreTrace core("rime.direct.action_core", timing_);
      switch (action) {
    case 0: api_->clear_composition(session_); clearCodeChoices(); break;
    case 1: if (index >= 0) api_->select_candidate_on_current_page(session_, index); break;
    case 2: if (RIME_API_AVAILABLE(api_, change_page)) api_->change_page(session_, index < 0); break;
    case 3:
        handled = api_->select_schema(session_, value.c_str());
        if (handled) {
            clearCodeChoices();
            api_->set_option(session_, "ascii_mode", false);
        }
        break;
    case 4:
        handled = false;
#ifdef RIME_EVO_CODE_CHOICE_GRAPH
        if (hasCodeChoiceGraph(api_)) {
            if (index >= 0 && static_cast<size_t>(index) < tabs_.size())
                handled = applyCodeChoice(tabs_[index]);
            break;
        }
#endif
#ifdef RIME_EVO_CODE_CHOICE_DETAILS
        if (index >= 0 && static_cast<size_t>(index) < tabs_.size() &&
            RIME_API_AVAILABLE(api_, select_code_choice)) {
            const auto& choice = tabs_[index];
            handled = api_->select_code_choice(session_, choice.start, choice.end, choice.replacement.c_str());
            if (handled) rememberCodeChoice(choice);
        }
#endif
        break;
    case 5:
        if (index >= 0 && RIME_API_AVAILABLE(api_, delete_candidate_on_current_page))
            api_->delete_candidate_on_current_page(session_, index);
        break;
    case 6: {
        const bool nextAscii = !api_->get_option(session_, "ascii_mode");
        // Finish the current composition in its original mode before switching.
        api_->commit_composition(session_);
        clearCodeChoices();
        setOption("ascii_mode", nextAscii);
        break;
    }
    case 8: setOption(value, index != 0); break;
    case 9: if (index >= 0 && RIME_API_AVAILABLE(api_, set_caret_pos)) api_->set_caret_pos(session_, index); break;
    case 10: api_->commit_composition(session_); break;
    case 11: if (index >= 0) api_->select_candidate(session_, index); break;
    case 12: if (index >= 0 && RIME_API_AVAILABLE(api_, delete_candidate)) api_->delete_candidate(session_, index); break;
    case 13: break; // Read current output without moving the caret or recomposing.
    case 14: case 15: {
        handled = false;
        if (index < 0) break;
#ifdef RIME_CANDIDATE_EDIT_ACTIONS
        if (RIME_API_AVAILABLE(api_, edit_candidate))
            handled = api_->edit_candidate(session_, static_cast<size_t>(index), action == 14, value.c_str());
        else
#endif
        if (value == "auto_delete") {
            if (action == 14 && RIME_API_AVAILABLE(api_, delete_candidate_on_current_page))
                handled = api_->delete_candidate_on_current_page(session_, index);
            else if (action == 15 && RIME_API_AVAILABLE(api_, delete_candidate))
                handled = api_->delete_candidate(session_, index);
        }
        break;
    }
    default: throw std::invalid_argument("unknown direct Rime action");
      } }
    const auto refresh = action == 13 ? ChoiceRefresh::Display
        : (action == 4 && handled) ? ChoiceRefresh::Replacement : ChoiceRefresh::Context;
    return snapshot(generation, handled, inputStatistics, refresh);
}
int64_t Engine::captureInputStatistics(bool requested) const {
    if (!requested || sessionNoLearning_ || !RIME_API_AVAILABLE(api_, get_input)) return -1;
    const char* text;
    try { text = api_->get_input(session_); }
    catch (const std::exception&) { return -1; } // Optional observation must not reject the real operation.
    if (!text) return 0;
    const bool command = *text == '/';
    const auto* cursor = reinterpret_cast<const unsigned char*>(text);
    int64_t units = 0;
    // Count standard UTF-8 directly, without copying a string or allocating UTF-16.
    // Like jni::string, a malformed sequence represents one replacement character.
    constexpr int64_t replacement = 1LL << 1;
    while (*cursor) {
        const auto lead = *cursor++;
        uint32_t cp = lead;
        int continuation = 0;
        if (lead >= 0xc2 && lead <= 0xdf) { cp = lead & 31; continuation = 1; }
        else if (lead >= 0xe0 && lead <= 0xef) { cp = lead & 15; continuation = 2; }
        else if (lead >= 0xf0 && lead <= 0xf4) { cp = lead & 7; continuation = 3; }
        else if (lead >= 0x80) return replacement;
        for (int i = 0; i < continuation; ++i) {
            const auto next = *cursor++;
            if ((next & 0xc0) != 0x80) return replacement;
            cp = (cp << 6) | (next & 63);
        }
        if ((continuation == 1 && cp < 0x80) || (continuation == 2 && cp < 0x800) ||
            (continuation == 3 && cp < 0x10000) || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
            return replacement;
        units += cp > 0xffff ? 2 : 1;
        // Consumers add the commit-trigger key to this length using an Int.
        if (units >= std::numeric_limits<int>::max()) return -1;
    }
    return (units << 1) | (command ? 1 : 0);
}
std::optional<RawInput> Engine::rawInput(int64_t generation, int64_t revision) {
    owner();
    if (gate(generation) != Ready || revision != revision_ ||
        !RIME_API_AVAILABLE(api_, get_input) || !RIME_API_AVAILABLE(api_, get_caret_pos)) return std::nullopt;
    auto text = safe(api_->get_input(session_));
    const auto caret = api_->get_caret_pos(session_);
    if (caret > text.size() || text.size() > static_cast<size_t>(std::numeric_limits<int>::max())) return std::nullopt;
    return RawInput{std::move(text), static_cast<int>(caret)};
}
void Engine::invalidateStatusCache() { statusCache_.reset(); }
void Engine::readStatus(Snapshot& result) {
    struct StatusFields { std::string schema, schemaName; bool ascii = false; };
    auto apply = [&](const auto& value) {
        result.schema = value.schema;
        result.schemaName = value.schemaName;
        result.ascii = value.ascii;
    };
    auto clearResult = [&] {
        result.schema.clear();
        result.schemaName.clear();
        result.ascii = false;
    };

    const auto observed = optionsRevision_.load();
    if (statusCache_ && statusCache_->generation == result.generation &&
        statusCache_->session == session_ && statusCache_->optionsRevision == observed) {
        apply(*statusCache_);
        if (optionsRevision_.load() == observed) return;
    }

    // Never let a failed or unstable refresh fall back to fields from an older
    // editor or option revision. A later snapshot will retry the native API.
    invalidateStatusCache();
    clearResult();
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto before = optionsRevision_.load();
        RimeStatus status{}; RIME_STRUCT_INIT(RimeStatus, status);
        bool read;
        { Trace trace("rime.direct.get_status"); read = api_->get_status(session_, &status); }
        if (!read) return;
        StatusFields fresh;
        {
            ScopeExit cleanup([&] { api_->free_status(&status); });
            fresh.schema = safe(status.schema_id);
            fresh.schemaName = safe(status.schema_name);
            fresh.ascii = status.is_ascii_mode;
        }
        const auto after = optionsRevision_.load();
        if (before == after) {
            apply(fresh);
            constexpr size_t maxBytes = 64 * 1024;
            if (fresh.schema.size() <= maxBytes && fresh.schemaName.size() <= maxBytes - fresh.schema.size()) {
                statusCache_ = StatusCache{result.generation, session_, after,
                    std::move(fresh.schema), std::move(fresh.schemaName), fresh.ascii};
            }
            return;
        }
        if (attempt == 1) {
            // Continuous notifications cannot be made atomic here. Return the
            // last fresh fields, but deliberately leave the cache invalid.
            apply(fresh);
        }
    }
}
Snapshot Engine::snapshot(int64_t generation, bool handled, int64_t inputStatistics, [[maybe_unused]] ChoiceRefresh refresh) {
    Trace trace("rime.direct.snapshot");
    Snapshot s; s.generation = generation; s.revision = revision_; s.handled = handled; s.gate = gate(generation);
    if (s.gate == Stale) return s;
    s.revision = ++revision_;
    if (s.gate != Ready) {
        invalidateStatusCache();
        clearCodeChoices();
        return s; // Gated keys are always swallowed, including release.
    }
    s.inputStatistics = inputStatistics;
    RimeCommit commit{}; RIME_STRUCT_INIT(RimeCommit, commit);
    { TimedTrace trace("rime.direct.read_commit", timing_[1]);
      if (api_->get_commit(session_, &commit)) {
        ScopeExit cleanup([&] { api_->free_commit(&commit); });
        s.commit = safe(commit.text);
      } }
    RimeContext context{}; RIME_STRUCT_INIT(RimeContext, context);
    { TimedTrace trace("rime.direct.read_context", timing_[2]);
      if (api_->get_context(session_, &context)) {
        ScopeExit cleanup([&] { api_->free_context(&context); });
        s.preedit = safe(context.composition.preedit); s.cursor = context.composition.cursor_pos;
        s.selStart = context.composition.sel_start;
        s.selEnd = context.composition.sel_end;
        s.highlighted = context.menu.highlighted_candidate_index;
        s.preview = safe(context.commit_text_preview);
        s.page = context.menu.page_no; s.lastPage = context.menu.is_last_page;
        const auto keys = safe(context.menu.select_keys);
        s.labels.reserve(context.menu.num_candidates);
        s.candidates.reserve(context.menu.num_candidates);
        s.comments.reserve(context.menu.num_candidates);
        for (int i = 0; i < context.menu.num_candidates; ++i) {
            s.labels.push_back(RIME_STRUCT_HAS_MEMBER(context, context.select_labels) && context.select_labels
                ? safe(context.select_labels[i]) + " "
                : i < static_cast<int>(keys.size()) ? keys.substr(i, 1) + " " : std::to_string((i + 1) % 10) + " ");
            s.candidates.push_back(safe(context.menu.candidates[i].text));
            s.comments.push_back(safe(context.menu.candidates[i].comment));
        }
      } }
    std::vector<Tab> nextTabs;
    { TimedTrace tabsTrace("rime.direct.read_code_choices", timing_[4]);
#ifdef RIME_EVO_CODE_CHOICE_GRAPH
      if (hasCodeChoiceGraph(api_)) {
          if (!s.commit.empty()) clearCodeChoices();
          nextTabs = positionedTabs(s.commit.empty() ? refresh : ChoiceRefresh::Context);
      }
#ifdef RIME_EVO_CODE_CHOICE_DETAILS
      else
#endif
#endif
#ifdef RIME_EVO_CODE_CHOICE_DETAILS
      if (RIME_API_AVAILABLE(api_, select_code_choice) &&
          RIME_API_AVAILABLE(api_, get_code_choice_details) &&
          RIME_API_AVAILABLE(api_, free_code_choice_details)) {
          if (selectedCode_) {
              const char* input = api_->get_input(session_);
              const auto& prefix = selectedCode_->inputPrefix;
              if (!input || !s.commit.empty() ||
                  std::strncmp(input, prefix.c_str(), prefix.size()) != 0) {
                  clearCodeChoices();
              }
          }
          RimeCodeChoiceDetail* choices = nullptr;
          size_t count = 0;
          if (api_->get_code_choice_details(session_, &choices, &count)) {
              ScopeExit cleanup([&] { api_->free_code_choice_details(choices, count); });
              std::u16string decoded;
              for (size_t i = 0; choices && i < count; ++i) {
                  const auto& detail = choices[i];
                  const auto& choice = detail.choice;
                  if (selectedCode_ &&
                      choice.start >= selectedCode_->start &&
                      choice.end <= selectedCode_->inputPrefix.size()) continue;
                  auto label = safe(choice.label);
                  auto replacement = safe(choice.replacement);
                  if (choice.start >= choice.end || label.empty() || replacement.empty() ||
                      !utf16(label, decoded) || !utf16(replacement, decoded)) continue;
                  auto alias = safe(detail.display_code);
                  if (alias == label || !utf16(alias, decoded)) alias.clear();
                  nextTabs.push_back({std::move(label), std::move(replacement),
                                      choice.start, choice.end, std::move(alias)});
              }
          }
      }
#endif
    }
    if (nextTabs != tabs_) {
        tabs_ = std::move(nextTabs);
        ++tabsRevision_;
    }
    s.tabsRevision = tabsRevision_;
    for (const auto& tab : tabs_) {
        s.tabs.push_back(tab.label);
        s.tabAliases.push_back(tab.alias);
    }
    { TimedTrace statusTrace("rime.direct.read_status", timing_[3]); readStatus(s); }
    s.optionsRevision = optionsRevision_.load();
    return s;
}
bool Engine::deploy() {
    owner();
    // A failed forced initialization may already have finalized the runtime.
    // Keep deployment retryable after the user fixes the files/permissions.
    if (shared_.empty() || user_.empty()) return false;
    // Recreating only the session retains Lua require()'s module cache and
    // component-held config. Finalize unloads those modules and flushes DBs;
    // setup/logging remains process-wide and must not be run a second time.
    stop();
    initialize(true);
    return !deployFailed_.load();
}
bool Engine::deploymentDegraded() const {
    return deployDegraded_.load();
}
void Engine::acceptPartialDeployment() {
    if (!deployFailed_.load()) return;
#if defined(RIME_SCHEMA_PREWARM) && defined(RIME_DEPLOYMENT_FAILURE_SCOPE)
    if (!RIME_API_AVAILABLE(api_, deployment_has_other_failure) ||
        api_->deployment_has_other_failure() ||
        !RIME_API_AVAILABLE(api_, get_deployment_result) ||
        !RIME_API_AVAILABLE(api_, free_deployment_result) ||
        !RIME_API_AVAILABLE(api_, get_initial_schema)) return;
    RimeDeploymentResult result{};
    if (!api_->get_deployment_result(&result)) return;
    ScopeExit cleanup([&] { api_->free_deployment_result(&result); });
    // Only a known successful initial schema in a partial batch can downgrade
    // the failure. A global/unknown failure is never guessed from files.
    if (result.success || result.failed_schemas.size == 0) return;
    char schema[1024]{};
    if (!api_->get_initial_schema(schema, sizeof(schema))) return;
    auto contains = [&](const RimeStringList& list) {
        for (size_t i = 0; i < list.size; ++i)
            if (safe(list.list[i]) == schema) return true;
        return false;
    };
    if (!contains(result.schema_ids) || !contains(result.successful_schemas) ||
        contains(result.failed_schemas)) return;
    deployFailed_.store(false);
    deployDegraded_.store(true);
#endif
}
std::vector<std::string> Engine::schemas() {
    const auto entries = schemaEntries();
    std::vector<std::string> result;
    result.reserve(entries.size() / 2);
    for (size_t i = 0; i < entries.size(); i += 2) result.push_back(entries[i]);
    return result;
}

std::vector<std::string> Engine::schemaEntries() {
    owner();
    if (!started_ || api_->is_maintenance_mode()) return {};
    if (deployedSchemaEntries_) return *deployedSchemaEntries_;
    RimeSchemaList list{};
    if (!api_->get_schema_list(&list)) return {};  // failed reads are retryable
    ScopeExit cleanup([&] { api_->free_schema_list(&list); });
    std::vector<std::string> result;
    result.reserve(list.size * 2);
    for (size_t i = 0; i < list.size; ++i) {
        result.push_back(safe(list.list[i].schema_id));
        result.push_back(safe(list.list[i].name));
    }
    deployedSchemaEntries_ = result;
    return result;
}

bool Engine::hasDeployedSchema(const std::string& schema) {
    // The Kotlin backend already called schemaEntries() at the end of deployment.
    // Also support standalone callers that haven't enumerated the list yet.
    if (!deployedSchemaEntries_) schemaEntries();
    if (!deployedSchemaEntries_) return false;
    const auto& entries = *deployedSchemaEntries_;
    for (size_t i = 0; i < entries.size(); i += 2)
        if (entries[i] == schema) return true;
    return false;
}
std::vector<std::string> Engine::prewarmAssets([[maybe_unused]] bool codeChoices,
                                               Bool (*cancelled)(void*),
                                               void* userdata) {
    owner();
    std::vector<std::string> result;
    if (cancelled && cancelled(userdata)) return result;
#ifdef RIME_EVO_INTERRUPTIBLE_PREWARM
    if (!started_ || api_->is_maintenance_mode() || deployFailed_.load() ||
        !RIME_API_AVAILABLE(api_, free_string_list) ||
        !RIME_API_AVAILABLE(api_, prewarm_schema_interruptible)) return result;
    RimeStringList paths{};
    if (!api_->prewarm_schema_interruptible(nullptr, &paths, codeChoices, cancelled, userdata))
        return result;
    ScopeExit cleanup([&] { api_->free_string_list(&paths); });
    for (size_t i = 0; i < paths.size; ++i) result.push_back(safe(paths.list[i]));
#endif
    return result;
}

void Engine::releasePrewarm() {
    owner();
#ifdef RIME_SCHEMA_PREWARM
    if (started_ && RIME_API_AVAILABLE(api_, release_prewarm)) api_->release_prewarm();
#endif
}

bool Engine::schemaSwitchSelectionAvailable() {
    owner();
#ifdef RIME_SCHEMA_SWITCH_SELECTION
    return started_ && RIME_API_AVAILABLE(api_, select_switch);
#else
    return false;
#endif
}
int Engine::candidateEditMask(int64_t generation, int64_t revision, int index, bool global) {
    owner();
    if (index < 0 || gate(generation) != Ready || revision != revision_) return 0;
#ifdef RIME_CANDIDATE_EDIT_ACTIONS
    if (RIME_API_AVAILABLE(api_, edit_candidate)) {
        // Each bit is an existing DirectRimeCandidateSequence operation ID.
        const auto allowed = [&](const char* action) {
            return api_->edit_candidate(session_, static_cast<size_t>(index), !global, action);
        };
        if (!allowed("can_auto_delete")) return 0;
        int mask = 1;
        if (allowed("can_manual_up")) mask |= 1 << 2;
        if (allowed("can_manual_down")) mask |= 1 << 3;
        if (allowed("can_manual_delete")) mask |= 1 << 4;
        return mask;
    }
#endif
    return global ? (RIME_API_AVAILABLE(api_, delete_candidate) ? 1 : 0)
                  : (RIME_API_AVAILABLE(api_, delete_candidate_on_current_page) ? 1 : 0);
}

std::vector<std::string> Engine::options() {
    owner();
    std::vector<std::string> result;
    if (gate(generation_) != Ready) return result;
    char schema[1024]{};
    if (!api_->get_current_schema(session_, schema, sizeof(schema))) return result;
    RimeConfig config{};
    if (!api_->schema_open(schema, &config)) return result;
    ScopeExit cleanup([&] { api_->config_close(&config); });
    auto get = [&](const std::string& key) { return safe(api_->config_get_cstring(&config, key.c_str())); };
    for (size_t i = 0; i < api_->config_list_size(&config, "switches"); ++i) {
        auto prefix = "switches/@" + std::to_string(i);
        const auto states = api_->config_list_size(&config, (prefix + "/states").c_str());
        // A switch without states is intentionally hidden, as in fcitx5-rime.
        if (states <= 1) continue;
        auto name = get(prefix + "/name");
        auto group = std::to_string(i);
        if (!name.empty()) {
            if (states != 2) continue;
            auto state = api_->get_option(session_, name.c_str());
            auto current = get(prefix + "/states/@" + (state ? "1" : "0"));
            auto target = get(prefix + "/states/@" + (state ? "0" : "1"));
            result.insert(result.end(), {name, current + " → " + target, state ? "1" : "0", ""});
        } else {
            const auto count = api_->config_list_size(&config, (prefix + "/options").c_str());
            if (count != states) continue;
            for (size_t j = 0; j < count; ++j) {
                name = get(prefix + "/options/@" + std::to_string(j));
                if (name.empty()) continue;
                auto label = get(prefix + "/states/@" + std::to_string(j));
                result.insert(result.end(), {name, label.empty() ? name : label,
                    api_->get_option(session_, name.c_str()) ? "1" : "0", group});
            }
        }
    }
    return result;
}
std::vector<std::vector<std::string>> Engine::runtimeSettings(const std::string& schema) {
    owner();
    std::vector<std::vector<std::string>> result;
#ifdef RIME_EVO_SETTINGS
    if (!started_ || api_->is_maintenance_mode() || deployFailed_.load())
        throw std::runtime_error("Rime runtime settings are unavailable");
    if (!RIME_API_AVAILABLE(api_, get_settings) || !RIME_API_AVAILABLE(api_, free_string_list) ||
        !RIME_API_AVAILABLE(api_, get_setting) || !RIME_API_AVAILABLE(api_, free_setting_values) ||
        !RIME_API_AVAILABLE(api_, get_setting_info) || !RIME_API_AVAILABLE(api_, select_setting))
        return result;
    if (!hasDeployedSchema(schema))
        throw std::runtime_error("Rime scheme is unavailable: " + schema);

    // EVO's ConfigComponent caches weak references. Hold a schema Config for the
    // entire enumeration so get_settings/get_setting_info/get_setting reuse its
    // ConfigData instead of repeatedly parsing the compiled YAML. The public API
    // still resolves every descriptor and value; do not duplicate its semantics.
    const bool canClose = RIME_API_AVAILABLE(api_, config_close);
    RimeConfig schemaConfig{};
    const bool schemaPinned = canClose && RIME_API_AVAILABLE(api_, schema_open) &&
        api_->schema_open(schema.c_str(), &schemaConfig);
    ScopeExit closeSchema([&] { if (schemaPinned) api_->config_close(&schemaConfig); });

    RimeStringList groups{};
    if (!api_->get_settings(schema.c_str(), &groups))
        throw std::runtime_error("Cannot read runtime settings for " + schema);
    ScopeExit freeGroups([&] { api_->free_string_list(&groups); });
    if (!groups.size) return result;

    // Inactive schemas resolve each group's saved values through user_config.
    // Pin it once for this schema's batch, and release both handles on every exit.
    RimeConfig userConfig{};
    const bool userPinned = canClose && RIME_API_AVAILABLE(api_, user_config_open) &&
        api_->user_config_open("user", &userConfig);
    ScopeExit closeUser([&] { if (userPinned) api_->config_close(&userConfig); });
    result.reserve(groups.size);
    for (size_t i = 0; i < groups.size; ++i) {
        const auto group = safe(groups.list[i]);
        auto row = readRuntimeSetting(schema, group);
        row.insert(row.begin(), group);
        result.push_back(std::move(row));
    }
#else
    (void)schema;
#endif
    return result;
}

std::vector<std::string> Engine::runtimeSetting(const std::string& schema, const std::string& group) {
    owner();
#ifdef RIME_EVO_SETTINGS
    if (!started_ || api_->is_maintenance_mode() || deployFailed_.load() ||
        !RIME_API_AVAILABLE(api_, get_setting) || !RIME_API_AVAILABLE(api_, free_setting_values) ||
        !RIME_API_AVAILABLE(api_, get_setting_info))
        throw std::runtime_error("Rime runtime settings are unavailable");
    if (!hasDeployedSchema(schema))
        throw std::runtime_error("Rime scheme is unavailable: " + schema);
#endif
    return readRuntimeSetting(schema, group);
}

std::vector<std::string> Engine::readRuntimeSetting(const std::string& schema, const std::string& group) {
#ifdef RIME_EVO_SETTINGS
    char label[4096]{};
    Bool fixed = False;
    const std::string name = schema + "/" + group;
    if (!api_->get_setting_info(schema.c_str(), group.c_str(), label, sizeof(label), &fixed))
        throw std::runtime_error("Cannot read runtime setting metadata for " + name);
    RimeSettingMode mode{};
    RimeSettingValue* values = nullptr;
    size_t count = 0;
    if (!api_->get_setting(session_, schema.c_str(), group.c_str(), &mode, &values, &count))
        throw std::runtime_error("Cannot read runtime setting values for " + name);
    ScopeExit cleanup([&] { api_->free_setting_values(values, count); });
    if (!values || !count || mode < kRimeSettingBoolean || mode > kRimeSettingMultiple)
        throw std::runtime_error("Invalid runtime setting descriptor for " + name);
    std::vector<std::string> result{label, std::to_string(static_cast<int>(mode)), fixed ? "1" : "0"};
    for (size_t i = 0; i < count; ++i) {
        const auto& item = values[i];
        result.insert(result.end(), {safe(item.value), safe(item.label), item.selected ? "1" : "0"});
    }
    return result;
#else
    (void)schema;
    (void)group;
    return {};
#endif
}

bool Engine::selectRuntimeSetting(const std::string& schema, const std::string& group,
                                  const std::vector<std::string>& values) {
    owner();
#ifdef RIME_EVO_SETTINGS
    if (!started_ || api_->is_maintenance_mode() || deployFailed_.load() ||
        !RIME_API_AVAILABLE(api_, select_setting)) return false;
    if (!hasDeployedSchema(schema)) return false;
    std::vector<const char*> selected;
    selected.reserve(values.size());
    for (const auto& value : values) selected.push_back(value.c_str());
    if (!api_->select_setting(session_, schema.c_str(), group.c_str(), selected.data(), selected.size())) return false;
    invalidateStatusCache();
    ++optionsRevision_;
    return true;
#else
    (void)schema;
    (void)group;
    (void)values;
    return false;
#endif
}

void Engine::setOption(const std::string& option, bool value) {
#ifdef RIME_SCHEMA_SWITCH_SELECTION
    if (RIME_API_AVAILABLE(api_, select_switch)) {
        // The core owns schema-scoped preference and radio-group selection.
        // Undeclared options (including _no_learning) remain temporary.
        if (!api_->select_switch(session_, option.c_str(), value))
            api_->set_option(session_, option.c_str(), value);
        return;
    }
#endif
    api_->set_option(session_, option.c_str(), value);
    // Legacy/external engines still use their traditional save_options contract.
    if (saveableOption(option)) rememberOption(option, value);
}
bool Engine::saveableOption(const std::string& option) {
    // Only the options librime's own switcher persists are remembered; an option a
    // schema pins with `reset` keeps its declared default, exactly as upstream.
    if (option.empty() || option[0] == '_') return false;
    if (!started_ || !session_) return false;
    if (!RIME_API_AVAILABLE(api_, config_open) || !RIME_API_AVAILABLE(api_, config_list_size) ||
        !RIME_API_AVAILABLE(api_, config_get_cstring) || !RIME_API_AVAILABLE(api_, config_close)) return false;
    if (!saveOptionsLoaded_) {
        // Switcher owns the .default schema, not the active input schema. Its
        // restore whitelist therefore comes only from the deployed default config.
        RimeConfig config{};
        if (!api_->config_open("default", &config)) return false;
        ScopeExit cleanup([&] { api_->config_close(&config); });
        saveOptions_.clear();
        const auto count = api_->config_list_size(&config, "switcher/save_options");
        for (size_t i = 0; i < count; ++i) {
            auto name = safe(api_->config_get_cstring(&config, ("switcher/save_options/@" + std::to_string(i)).c_str()));
            if (!name.empty()) saveOptions_.insert(name);
        }
        saveOptionsLoaded_ = true;
    }
    return saveOptions_.count(option) != 0;
}
void Engine::rememberOption(const std::string& option, bool value) {
    // librime restores config var/option/<name> when a session starts; without this
    // write the frontend's own toggle lives only in the session that set it.
    if (!RIME_API_AVAILABLE(api_, user_config_open) || !RIME_API_AVAILABLE(api_, config_set_bool) ||
        !RIME_API_AVAILABLE(api_, config_close)) return;
    RimeConfig config{};
    if (!api_->user_config_open("user", &config)) return;
    ScopeExit cleanup([&] { api_->config_close(&config); });
    api_->config_set_bool(&config, ("var/option/" + option).c_str(), value);
}
namespace {
RimeLeversApi* levers(RimeApi* api) {
    if (!RIME_API_AVAILABLE(api, find_module)) return nullptr;
    auto* module = api->find_module("levers");
    auto* result = module && module->get_api ? reinterpret_cast<RimeLeversApi*>(module->get_api()) : nullptr;
    if (!result || !RIME_STRUCT_HAS_MEMBER(*result, result->select_schemas) ||
        !result->switcher_settings_init || !result->load_settings || !result->save_settings ||
        !result->select_schemas || !result->get_available_schema_list ||
        !result->get_selected_schema_list || !result->schema_list_destroy || !result->custom_settings_destroy) return nullptr;
    return result;
}
}
std::string Engine::schemaSelection() {
    owner();
    auto* api = started_ ? levers(api_) : nullptr;
    if (!api) return {};
    auto* settings = api->switcher_settings_init();
    if (!settings) return {};
    auto* custom = reinterpret_cast<RimeCustomSettings*>(settings);
    ScopeExit settingsCleanup([&] { api->custom_settings_destroy(custom); });
    api->load_settings(custom);
    RimeSchemaList available{}, selected{};
    std::vector<std::string> selectedIds;
    if (api->get_selected_schema_list(settings, &selected)) {
        ScopeExit selectedCleanup([&] { api->schema_list_destroy(&selected); });
        for (size_t i = 0; i < selected.size; ++i) selectedIds.push_back(safe(selected.list[i].schema_id));
    }
    const auto failed = failedSchemas(api_);
    std::ostringstream result;
    if (api->get_available_schema_list(settings, &available)) {
        ScopeExit availableCleanup([&] { api->schema_list_destroy(&available); });
        for (size_t i = 0; i < available.size; ++i) {
            auto id = safe(available.list[i].schema_id);
            auto enabled = std::find(selectedIds.begin(), selectedIds.end(), id) != selectedIds.end();
            if (i) result << '\n';
            const bool invalid = std::find(failed.begin(), failed.end(), id) != failed.end();
            result << (invalid ? (enabled ? '2' : '3') : (enabled ? '1' : '0'))
                   << '\t' << id << '\t' << safe(available.list[i].name);
        }
    }
    return result.str();
}
bool Engine::fixSchemaListOrder() {
    if (!api_ || !RIME_API_AVAILABLE(api_, config_open) ||
        !RIME_API_AVAILABLE(api_, config_get_bool) || !RIME_API_AVAILABLE(api_, config_close))
        return false;
    RimeConfig config{};
    if (!api_->config_open("default", &config)) return false;
    ScopeExit cleanup([&] { api_->config_close(&config); });
    Bool value = False;
    return api_->config_get_bool(&config, "switcher/fix_schema_list_order", &value) && value;
}
std::string Engine::currentSchema() {
    owner();
    if (started_ && !api_->is_maintenance_mode() && session_ && api_->find_session(session_) &&
        RIME_API_AVAILABLE(api_, get_current_schema)) {
        char schema[1024]{};
        if (api_->get_current_schema(session_, schema, sizeof(schema))) return safe(schema);
    }
#ifdef RIME_SCHEMA_PREWARM
    if (started_ && !api_->is_maintenance_mode() && RIME_API_AVAILABLE(api_, get_initial_schema)) {
        char schema[1024]{};
        return api_->get_initial_schema(schema, sizeof(schema)) ? safe(schema) : std::string();
    }
#endif
    // Legacy engine fallback for settings only; never used to downgrade deployment.
    // Settings can be opened before any editor created a session. librime then restores
    // var/previously_selected_schema from user.yaml; only when that is absent does it activate
    // the first schema of schema_list.
    if (!started_ || api_->is_maintenance_mode()) return {};
    RimeSchemaList list{};
    if (!api_->get_schema_list(&list)) return {};
    ScopeExit cleanup([&] { api_->free_schema_list(&list); });
    if (list.size == 0) return {};
    // With fixed ordering librime ignores var/previously_selected_schema and activates the
    // first entry, so reporting the stored preference would disagree with the next session.
    if (fixSchemaListOrder()) return safe(list.list[0].schema_id);
    std::string preferred;
    if (std::ifstream input{std::filesystem::path(user_) / "user.yaml"}) {
        std::string line;
        const std::string key = "previously_selected_schema:";
        while (std::getline(input, line)) {
            const auto first = line.find_first_not_of(" \t");
            if (first == std::string::npos) continue;
            const std::string trimmed = line.substr(first);
            if (trimmed.compare(0, key.size(), key)) continue;
            std::string value = trimmed.substr(key.size());
            const auto begin = value.find_first_not_of(" \t\"");
            const auto end = value.find_last_not_of(" \t\"");
            if (begin != std::string::npos && end != std::string::npos)
                preferred = value.substr(begin, end - begin + 1);
            break;
        }
    }
    for (size_t i = 0; i < list.size; ++i) {
        const auto id = safe(list.list[i].schema_id);
        if (!preferred.empty() && id == preferred) return id;
    }
    return safe(list.list[0].schema_id);
}
bool Engine::selectSchemas(const std::vector<std::string>& ids) {
    owner();
    auto* api = started_ ? levers(api_) : nullptr;
    if (!api || ids.empty()) return false;
    auto* settings = api->switcher_settings_init();
    if (!settings) return false;
    auto* custom = reinterpret_cast<RimeCustomSettings*>(settings);
    ScopeExit cleanup([&] { api->custom_settings_destroy(custom); });
    api->load_settings(custom);
    std::vector<const char*> values;
    for (const auto& id : ids) values.push_back(id.c_str());
    const bool ok = api->select_schemas(settings, values.data(), values.size()) && api->save_settings(custom);
    if (ok) deployedSchemaEntries_.reset();
    return ok;
}
bool Engine::resetForUserData() {
    if (!started_ || api_->is_maintenance_mode()) return false;
    try {
        // Session cleanup alone leaves Lua-owned Memory/LevelDB objects alive
        // until GC. Finalize releases plugin resources and flushes databases
        // before the maintenance worker opens them for backup/merge. Reuse the
        // process-wide setup and avoid a forced schema rebuild on every sync.
        stop();
        initialize(false);
    } catch (...) {
        // Only a failure to restart the runtime can invalidate deployment here.
        deployFailed_.store(true);
        active_ = false;
        throw;
    }
    return !deployFailed_.load();
}

bool Engine::sync() {
    owner();
    Trace trace("rime.direct.sync");
    if (!resetForUserData()) return false;
    // Startup maintenance has already joined. Route only the following worker's
    // notifications to the sync result, including failures to launch or complete.
    maintenanceResult_.store(MaintenanceResult::Requested);
    ScopeExit resetResult([&] { maintenanceResult_.store(MaintenanceResult::Idle); });
    // stop() has invalidated all editor sessions before sync_user_data().
    const bool launched = api_->sync_user_data();
    api_->join_maintenance_thread();
    return launched && maintenanceResult_.load() == MaintenanceResult::Succeeded;
}

std::string Engine::syncId() const {
    owner();
    return started_ && RIME_API_AVAILABLE(api_, get_user_id) ? safe(api_->get_user_id()) : "";
}

bool Engine::changeSyncId(const std::string& expected, const std::string& replacement) {
    owner();
    if (expected.empty() || replacement.empty() || replacement.find('\0') != std::string::npos ||
        syncId() != expected)
        return false;
    if (expected == replacement) return true;
    if (!RIME_API_AVAILABLE(api_, user_config_open) ||
        !RIME_API_AVAILABLE(api_, config_get_cstring) ||
        !RIME_API_AVAILABLE(api_, config_set_string) ||
        !RIME_API_AVAILABLE(api_, config_close) ||
        !RIME_API_AVAILABLE(api_, run_task) || !resetForUserData())
        return false;
    const auto writeId = [&](const std::string& oldId, const std::string& newId) {
        RimeConfig config{};
        if (!api_->user_config_open("installation", &config)) return false;
        const bool written = oldId == safe(api_->config_get_cstring(&config, "installation_id")) &&
            api_->config_set_string(&config, "installation_id", newId.c_str());
        const bool closed = api_->config_close(&config);
        return written && closed;
    };
    if (!writeId(expected, replacement)) return false;
    if (api_->run_task("installation_update")) {
        const auto current = syncId();
        if (current == replacement) return true;
        if (current == expected) return false;
    }
    if (!writeId(replacement, expected) || !api_->run_task("installation_update") ||
        syncId() != expected)
        throw std::runtime_error("Could not roll back the Rime sync ID");
    return false;
}

int Engine::userDictionaryOperation(UserDictionaryOperation operation, const std::string& dictionary,
                                    const std::string& snapshot) {
    owner();
    if (!RIME_API_AVAILABLE(api_, run_task) || !resetForUserData() || !api_->run_task("installation_update"))
        return -1;
    auto* api = levers(api_);
    switch (operation) {
      case UserDictionaryOperation::Backup:
        return RIME_PROVIDED(api, backup_user_dict) && api->backup_user_dict(dictionary.c_str()) ? 0 : -1;
      case UserDictionaryOperation::Restore:
        return RIME_PROVIDED(api, restore_user_dict) && api->restore_user_dict(snapshot.c_str()) ? 0 : -1;
      case UserDictionaryOperation::Export:
        return RIME_PROVIDED(api, export_user_dict) ? api->export_user_dict(dictionary.c_str(), snapshot.c_str()) : -1;
      case UserDictionaryOperation::Import:
        return RIME_PROVIDED(api, import_user_dict) ? api->import_user_dict(dictionary.c_str(), snapshot.c_str()) : -1;
    }
    return -1;
}

std::string Engine::syncDir() const {
    owner();
    if (!started_) throw std::logic_error("Rime is not started");
    if (RIME_API_AVAILABLE(api_, get_sync_dir_s)) {
        // The API has no returned-length value. A non-terminated full buffer means the path
        // exceeded our bound; fail instead of silently mirroring a truncated directory.
        std::vector<char> buffer(32 * 1024, '\0');
        api_->get_sync_dir_s(buffer.data(), buffer.size());
        if (buffer.back() != '\0') throw std::length_error("Rime sync directory path is too long");
        const std::string path(buffer.data());
        if (path.empty()) throw std::runtime_error("Rime returned an empty sync directory");
        return path;
    }
    // Older external engine builds may not provide the bounded API. The legacy getter still
    // reports the deployer's root; never fall back to user_data_dir/sync or the per-device ID.
    if (RIME_API_AVAILABLE(api_, get_sync_dir)) {
        const char* path = api_->get_sync_dir();
        if (path && *path) return path;
    }
    throw std::runtime_error("Rime engine does not expose its sync directory");
}

std::vector<std::string> Engine::candidates(int64_t generation, int offset, int limit) {
    Trace trace("rime.direct.read_candidates");
    owner();
    std::vector<std::string> result;
    if (gate(generation) != Ready || offset < 0 || limit <= 0 || limit > 256) return result;
    RimeCandidateListIterator iter{};
    if (!api_->candidate_list_from_index(session_, &iter, offset)) return result;
    bool canEnd = true;
    ScopeExit cleanup([&] { if (canEnd) api_->candidate_list_end(&iter); });
    for (int i = 0; i < limit; ++i) {
        // The pinned API deletes the previous text/comment before allocating
        // their replacements. If next() throws, its partially updated pointers
        // are not safe to close. Wrapper copies after a normal return are safe.
        canEnd = false;
        const bool hasCandidate = api_->candidate_list_next(&iter);
        canEnd = true;
        if (!hasCandidate) break;
        result.push_back(safe(iter.candidate.text)); result.push_back(safe(iter.candidate.comment));
    }
    return result;
}
}

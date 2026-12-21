#pragma once
#include <rime_api.h>
#include <atomic>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace direct_rime {
// No Android/Fcitx dependencies: exercise the safety contract against a fake RimeApi.
enum Gate { Ready = 0, Maintenance = 1, NoSession = 2, Stale = 3, DeployFailed = 4 };
struct Snapshot {
    int64_t generation = 0, revision = 0, optionsRevision = 0, tabsRevision = 0;
    // -1: absent; otherwise (pre-operation UTF-16 code units << 1) | starts-with-slash.
    int64_t inputStatistics = -1;
    bool handled = true, ascii = false, lastPage = true;
    Gate gate = NoSession;
    int cursor = 0, page = 0, highlighted = -1;
    int selStart = 0, selEnd = 0; // UTF-8 offsets into preedit.
    std::string commit, preedit, schema, schemaName, preview;
    std::vector<std::string> candidates, comments, tabs, labels, tabAliases;
    bool canReusePresentation(const Snapshot& previous) const;
    bool canCachePresentation() const;
};
struct Tab {
    std::string label, replacement;
    size_t start, end;
    std::string alias;
    std::vector<Tab> refinements{};
    bool operator==(const Tab& other) const {
        return label == other.label && replacement == other.replacement &&
               start == other.start && end == other.end &&
               alias == other.alias && refinements == other.refinements;
    }
};
struct RawInput { std::string text; int caret; };

#ifdef RIME_EVO_CODE_CHOICE_GRAPH
bool hasCodeChoiceGraph(RimeApi* api);
#endif

class Engine {
public:
    explicit Engine(RimeApi* api);
    // minLogLevel is librime's min_log_level (0=INFO, 2=ERROR). The logger is process-wide,
    // so only the first start after a process launch can change it.
    bool start(const std::string& shared, const std::string& user,
               const std::string& version = "development", bool fullCheck = false,
               int minLogLevel = 2, bool keepFailedWorkspace = false);
    void stop();
    Snapshot begin(int64_t generation, const std::string& program, bool noLearning = false);
    Snapshot end(int64_t generation);
    Snapshot key(int64_t generation, int sym, int mask, bool release, bool statistics = false);
    bool setEditorContext(int64_t generation, uint64_t id, const std::optional<std::string>& before,
                          const std::optional<std::string>& after, int selection);
    // Candidate/tab indices belong to a particular snapshot, never a later composition.
    Snapshot action(int64_t generation, int64_t revision, int action, int index,
                    const std::string& value, bool statistics = false);
    bool setCodeChoiceSecondLayer(bool enabled);
    std::optional<RawInput> rawInput(int64_t generation, int64_t revision);
    bool deploy();
    // True when the last forced deployment reported failures but left a usable workspace.
    bool deploymentDegraded() const;
    std::vector<std::string> schemas();
    std::vector<std::string> schemaEntries();
    std::vector<std::string> options();
    std::vector<std::vector<std::string>> runtimeSettings(const std::string& schema);
    std::vector<std::string> runtimeSetting(const std::string& schema, const std::string& group);
    bool selectRuntimeSetting(const std::string& schema, const std::string& group, const std::vector<std::string>& values);
    std::vector<std::string> prewarmAssets(bool codeChoices = false,
                                          Bool (*cancelled)(void*) = nullptr,
                                          void* userdata = nullptr);
    void releasePrewarm();
    // Whether the loaded API exposes native candidate editing.
    int candidateEditMask(int64_t generation, int64_t revision, int index, bool global);
    bool schemaSwitchSelectionAvailable();
    std::string schemaSelection();
    // Schema activated for a new session; falls back to the first enabled schema when no
    // input session exists yet (for example, while the settings page is open).
    std::string currentSchema();
    bool selectSchemas(const std::vector<std::string>& ids);
    bool sync();
    std::string syncDir() const;
    std::string syncId() const;
    bool changeSyncId(const std::string& expected, const std::string& replacement);
    enum class UserDictionaryOperation { Backup, Restore, Export, Import };
    int userDictionaryOperation(UserDictionaryOperation operation, const std::string& dictionary,
                                const std::string& snapshot);
    std::vector<std::string> candidates(int64_t generation, int offset, int limit);
    std::vector<int64_t> sessionStats() const;
    // ns: core/session, read_commit/context/status, input_tabs, core thread CPU.
    // Then core deltas: minor/major faults, voluntary/involuntary context switches.
    // Additional owner-thread IO ns: open/read/write/sync/stat, then call count.
    std::array<int64_t, 16> operationTiming() const;
private:
    struct StatusCache {
        int64_t generation;
        RimeSessionId session;
        int64_t optionsRevision;
        std::string schema, schemaName;
        bool ascii;
    };
    void owner() const;
    bool resetForUserData();
    Gate gate(int64_t generation) const;
    enum class ChoiceRefresh { Context, Display, Replacement };
    Snapshot snapshot(int64_t generation, bool handled = true, int64_t inputStatistics = -1,
                      ChoiceRefresh refresh = ChoiceRefresh::Context);
    void invalidateStatusCache();
    void readStatus(Snapshot& snapshot);
    int64_t captureInputStatistics(bool requested) const;
    void rememberCodeChoice(const Tab& choice);
    void clearCodeChoices();
#ifdef RIME_EVO_CODE_CHOICE_GRAPH
    bool applyCodeChoice(const Tab& choice);
    std::vector<Tab> positionedTabs(ChoiceRefresh refresh);
    struct PickedCode {
        size_t start, end;
        bool usesFollowingByte;
        std::vector<Tab> refinements;
    };
    struct {
        std::string input;  // Raw bytes belonging to the displayed snapshot.
        size_t caret = 0;
        int64_t optionsRevision = -1;
        std::vector<PickedCode> selected;
        std::vector<Tab> primary;
    } picker_;
#endif
    void clearSession();
    void initialize(bool fullCheck);
    bool hasDeployedSchema(const std::string& schema);
    std::vector<std::string> readRuntimeSetting(const std::string& schema, const std::string& group);
    void acceptPartialDeployment();
    bool fixSchemaListOrder();
    // Explicit switch selection uses the core's native policy when available.
    // The helpers below are only for older/external librime engines.
    void setOption(const std::string& option, bool value);
    bool saveableOption(const std::string& option);
    void rememberOption(const std::string& option, bool value);
    static void notification(void* context, RimeSessionId, const char* type, const char* value);
    RimeApi* api_;
    const std::thread::id owner_;
    bool started_ = false, setup_ = false, active_ = false, sessionNoLearning_ = false;
    enum class MaintenanceResult { Idle, Requested, Started, Succeeded, Failed };
    std::atomic<MaintenanceResult> maintenanceResult_{MaintenanceResult::Idle};
    std::atomic<bool> deployFailed_{false};
    // A forced deployment can fail one schema task while still producing the workspace and
    // the remaining schemas; frontends such as Foxy keep using that engine. Track the
    // warning state without blocking input.
    std::atomic<bool> deployDegraded_{false};
    std::atomic<int64_t> optionsRevision_{0};
    RimeSessionId session_ = 0;
    int64_t generation_ = 0, revision_ = 0, tabsRevision_ = 0;
    int64_t sessionsCreated_ = 0, sessionsReused_ = 0, sessionsEnded_ = 0;
    std::string sessionProgram_;
    std::string shared_, user_, version_;
    int minLogLevel_ = 2;
    std::vector<Tab> tabs_;
    struct SelectedCode {
        size_t start;
        std::string inputPrefix;
    };
    std::optional<SelectedCode> selectedCode_;
    bool codeChoiceSecondLayer_ = true;
    std::optional<StatusCache> statusCache_;
    // Value-only list of the deployed workspace, invalidated before native finalize
    // and initialize. Never retain a RimeConfig or a core-owned pointer here.
    std::optional<std::vector<std::string>> deployedSchemaEntries_;
    bool saveOptionsLoaded_ = false;
    std::set<std::string> saveOptions_;
    std::array<int64_t, 16> timing_{};
};

// Strict UTF-8 decoding for JNI strings and the patched API's occasionally invalid labels.
bool utf16(const std::string& input, std::u16string& output);
}

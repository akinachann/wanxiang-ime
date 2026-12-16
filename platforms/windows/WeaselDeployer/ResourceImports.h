#pragma once
#include <cstddef>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

class Configurator;

namespace resource_imports {

// Wire format and storage layout match Android's RimeResourceImports.kt.
enum class Kind { Dictionary, Rewrite, Auxiliary };
enum class Action { Import, Attach, Enable, Disable, RemoveBinding, DeleteAsset };

struct Resource {
  Kind kind = Kind::Dictionary;
  std::string symbol, label;
  bool importable = true;
  std::string reason, warning;
};
struct Scheme {
  std::string id, name, error;
  std::vector<Resource> resources;
};
struct Asset {
  Kind kind = Kind::Dictionary;
  std::string file, name;
  bool downloaded = false;
  bool missing = false;
};
struct Binding {
  Kind kind = Kind::Dictionary;
  std::string symbol, file;
  bool enabled = true, original_local = false;
};
struct Catalog {
  std::vector<Scheme> schemes;
  std::vector<Asset> assets;
  std::vector<Binding> bindings;
  std::string error;
  bool incomplete = false;
};
struct ImportFile {
  std::string file;
  std::filesystem::path input;
};
inline constexpr std::size_t kMaxImportFiles = 128;

struct Request {
  Action action;
  Kind kind;
  std::string scheme, symbol, file;
  std::filesystem::path input;
  // Empty keeps the legacy single-file operation. Batch imports are one target.
  std::vector<ImportFile> imports;
};

const char* Suffix(Kind kind);
const char* KindName(Kind kind);
Catalog ReadCatalog();
void PrepareInactiveDeclarations(const std::set<std::string>& deployed);
int RefreshDeclarations(Configurator& configurator, std::string& error);
int Apply(Configurator& configurator, const Request& request, std::string& error);
// Caller must hold maintenance. Replays the durable rollback journal, if any.
bool RecoverPending(Configurator& configurator);
int RunCli(Configurator& configurator, const std::vector<std::wstring>& args);

}  // namespace resource_imports

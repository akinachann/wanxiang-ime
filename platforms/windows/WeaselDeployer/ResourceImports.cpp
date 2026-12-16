#include "stdafx.h"
#include "ResourceImports.h"
#include "Configurator.h"
#include <WeaselUtility.h>
#include <rime_api.h>
#include <WanxiangDeployment.h>

#define YAML_CPP_STATIC_DEFINE
#include <yaml-cpp/yaml.h>
#define BOOST_JSON_NO_LIB
#include <boost/json/src.hpp>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <iostream>
#include <array>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace resource_imports {
namespace fs = std::filesystem;
namespace json = boost::json;

const char* Suffix(Kind kind) {
  return kind == Kind::Dictionary ? ".dict.yaml" :
         kind == Kind::Rewrite ? ".txt" : ".yaml";
}
const char* KindName(Kind kind) {
  return kind == Kind::Dictionary ? "DICTIONARY" :
         kind == Kind::Rewrite ? "REWRITE" : "AUXILIARY";
}

namespace {
constexpr auto kManifest = "resource_imports/manifest.json";
constexpr auto kTxn = "resource_imports/.windows-transaction";
constexpr auto kOwner = "wanxiang-windows-resource-imports-v1\n";
constexpr uintmax_t kMaxAsset = 512ULL * 1024 * 1024;
constexpr uintmax_t kMaxMetadata = 2ULL * 1024 * 1024;

void Require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}
bool Starts(const std::string& value, const std::string& prefix) {
  return value.compare(0, prefix.size(), prefix) == 0;
}
bool Ends(const std::string& value, const std::string& suffix) {
  return value.size() >= suffix.size() &&
         value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}
bool CaseEqual(const std::string& a, const std::string& b) {
  auto x = fs::u8path(a).wstring(), y = fs::u8path(b).wstring();
  return CompareStringOrdinal(x.c_str(), -1, y.c_str(), -1, TRUE) == CSTR_EQUAL;
}
bool SafeName(const std::string& name) {
  if (name.empty() || name.size() > 200 || name.front() == '.' ||
      name.back() == '.' || name.back() == ' ' ||
      name.find_first_of("<>:\"/\\|?*") != std::string::npos ||
      name.find('\0') != std::string::npos) return false;
  const auto wide = fs::u8path(name).wstring();
  if (std::any_of(wide.begin(), wide.end(), [](wchar_t c) {
        return c < 32 || (c >= 127 && c <= 159);
      })) return false;
  auto stem = name.substr(0, name.find('.'));
  while (!stem.empty() && stem.back() == ' ') stem.pop_back();
  for (const auto* reserved : {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"})
    if (CaseEqual(stem, reserved)) return false;
  for (int i = 1; i <= 9; ++i)
    if (CaseEqual(stem, "COM" + std::to_string(i)) ||
        CaseEqual(stem, "LPT" + std::to_string(i))) return false;
  return true;
}
bool ValidSymbol(const std::string& name) {
  return name.size() > 1 && name.size() <= 120 && name.front() == '$' &&
      std::all_of(name.begin() + 1, name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
      });
}
bool ValidFile(Kind kind, const std::string& name) {
  const std::string suffix = Suffix(kind);
  return SafeName(name) && name.size() > suffix.size() && Ends(name, suffix) &&
         (kind != Kind::Auxiliary || !Ends(name, ".dict.yaml"));
}
std::string Type(Kind kind) {
  return kind == Kind::Dictionary ? "dictionary" :
         kind == Kind::Rewrite ? "rewrite" : "auxiliary";
}
std::string Field(Kind kind) {
  return kind == Kind::Dictionary ? "packs" :
         kind == Kind::Rewrite ? "files" : "";
}
Kind ParseKind(const std::string& value) {
  if (value == "DICTIONARY" || value == "dictionary") return Kind::Dictionary;
  if (value == "REWRITE" || value == "rewrite") return Kind::Rewrite;
  if (value == "AUXILIARY" || value == "auxiliary") return Kind::Auxiliary;
  throw std::runtime_error("Unknown resource kind");
}
std::string AuxPath(const std::string& symbol) {
  Require(ValidSymbol(symbol), "Invalid auxiliary resource name");
  auto name = symbol.substr(1);
  for (const char* reserved : {"default", "user", "installation", "weasel", "sync"})
    Require(!CaseEqual(name, reserved), "System configuration cannot be replaced");
  Require(SafeName(name + ".yaml"), "Invalid auxiliary filename");
  return name + ".yaml";
}
std::string AuxBackup(const std::string& symbol) {
  return "resource_imports/original/" + AuxPath(symbol);
}
std::string AssetPath(const Asset& asset) {
  Require(ValidFile(asset.kind, asset.file), "Invalid resource filename: " + asset.file);
  if (asset.downloaded) {
    static const std::regex pattern("[a-z0-9][a-z0-9_-]{0,63}\\.dict\\.yaml");
    Require(asset.kind == Kind::Dictionary && std::regex_match(asset.file, pattern),
            "Invalid downloaded dictionary path");
    return "dicts/" + asset.file;
  }
  return "resource_imports/" + Type(asset.kind) + "/" + asset.file;
}
std::string Reference(const Asset& asset) {
  auto ref = AssetPath(asset);
  if (asset.kind == Kind::Dictionary)
    ref.resize(ref.size() - std::string(Suffix(asset.kind)).size());
  return ref;
}

DWORD Attributes(const fs::path& path) {
  const DWORD attr = GetFileAttributesW(path.c_str());
  if (attr == INVALID_FILE_ATTRIBUTES) {
    const DWORD error = GetLastError();
    Require(error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND,
            "Cannot inspect resource path: " + path.u8string());
  }
  return attr;
}
fs::path Child(const fs::path& root, const std::string& relative) {
  Require(!relative.empty() && relative.find('\\') == std::string::npos &&
          relative.find('\0') == std::string::npos, "Invalid resource path");
  const auto name = fs::u8path(relative);
  Require(!name.is_absolute() && !name.has_root_name(), "Absolute resource path rejected");
  auto path = root;
  for (auto it = name.begin(); it != name.end(); ++it) {
    const auto part = it->wstring();
    Require(!part.empty() && part != L"." && part != L".." &&
            part.find(L':') == std::wstring::npos && part.back() != L'.' &&
            part.back() != L' ', "Unsafe resource path");
    path /= *it;
    const auto attr = Attributes(path);
    if (attr != INVALID_FILE_ATTRIBUTES) {
      Require(!(attr & FILE_ATTRIBUTE_REPARSE_POINT), "Resource path contains a junction or symlink");
      if (std::next(it) != name.end())
        Require((attr & FILE_ATTRIBUTE_DIRECTORY) != 0, "Resource parent is not a directory");
    }
  }
  return path;
}
bool File(const fs::path& path) {
  const auto attr = Attributes(path);
  if (attr == INVALID_FILE_ATTRIBUTES) return false;
  Require(!(attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)),
          "Expected a regular resource file");
  return true;
}
std::string ReadText(const fs::path& path, uintmax_t limit = kMaxMetadata) {
  Require(File(path), "File not found: " + path.u8string());
  const auto size = fs::file_size(path);
  Require(size <= limit, "Configuration exceeds its size limit");
  std::ifstream in(path, std::ios::binary);
  std::string value(static_cast<size_t>(size), '\0');
  Require(static_cast<bool>(in) &&
          (value.empty() || static_cast<bool>(in.read(value.data(),
              static_cast<std::streamsize>(value.size())))), "Cannot read resource");
  return value;
}
void Flush(const fs::path& path) {
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  Require(file != INVALID_HANDLE_VALUE, "Cannot flush staged resource");
  const BOOL ok = FlushFileBuffers(file);
  CloseHandle(file);
  Require(ok != FALSE, "Cannot flush staged resource");
}
void WriteText(const fs::path& path, const std::string& value) {
  Require(value.size() <= kMaxMetadata, "Resource metadata exceeds 2 MiB");
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(value.data(), static_cast<std::streamsize>(value.size()));
  out.close();
  Require(static_cast<bool>(out), "Cannot write resource metadata");
  Flush(path);
}
void Copy(const fs::path& from, const fs::path& to, uintmax_t limit = kMaxAsset) {
  Require(File(from) && fs::file_size(from) <= limit, "Resource is missing or too large");
  fs::create_directories(to.parent_path());
  Require(!File(to), "Staged file already exists");
  Require(CopyFileW(from.c_str(), to.c_str(), TRUE) != FALSE, "Cannot copy resource file");
  auto attr = GetFileAttributesW(to.c_str());
  Require(attr != INVALID_FILE_ATTRIBUTES &&
          SetFileAttributesW(to.c_str(), (attr & ~FILE_ATTRIBUTE_READONLY) ?
              attr & ~FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL),
          "Cannot prepare staged resource");
  Require(fs::file_size(to) <= limit, "Resource exceeds its size limit");
  Flush(to);
}
void Replace(const fs::path& from, const fs::path& to) {
  fs::create_directories(to.parent_path());
  Require(MoveFileExW(from.c_str(), to.c_str(),
      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE,
      "Cannot publish resource: " + to.u8string());
}
void Remove(const fs::path& path) {
  if (File(path)) Require(fs::remove(path), "Cannot remove resource file");
}

struct Manifest {
  std::vector<Asset> assets;
  std::vector<Binding> bindings;
};
std::string Str(const json::object& value, const char* key) {
  const auto& s = value.at(key).as_string();
  return std::string(s.data(), s.size());
}
bool JsonBool(const json::object& value, const char* key, bool fallback) {
  auto* v = value.if_contains(key);
  return v ? v->as_bool() : fallback;
}
const Asset* FindAsset(const Manifest& m, Kind kind, const std::string& file) {
  for (const auto& asset : m.assets)
    if (asset.kind == kind && asset.file == file) return &asset;
  return nullptr;
}
const Asset& GetAsset(const Manifest& m, Kind kind, const std::string& file) {
  auto* asset = FindAsset(m,kind,file);
  Require(asset != nullptr, "Resource library entry is missing");
  return *asset;
}
void ValidateManifest(const Manifest& m) {
  Require(m.assets.size() <= 2000 && m.bindings.size() <= 8000, "Resource catalog is too large");
  for (size_t i = 0; i < m.assets.size(); ++i) {
    const auto& a = m.assets[i];
    AssetPath(a);
    Require(a.name.size() <= 1000 && a.name.find('\0') == std::string::npos,
            "Invalid resource display name");
    for (size_t j = 0; j < i; ++j)
      Require(a.kind != m.assets[j].kind || !CaseEqual(a.file,m.assets[j].file),
              "Duplicate or case-aliased resource filename");
  }
  std::set<std::tuple<Kind,std::string,std::string>> bindings;
  std::vector<std::string> auxiliary;
  for (const auto& b : m.bindings) {
    Require(ValidSymbol(b.symbol) && FindAsset(m,b.kind,b.file) &&
            bindings.emplace(b.kind,b.symbol,b.file).second,
            "Invalid or duplicate resource binding");
    if (b.kind == Kind::Auxiliary) {
      AuxPath(b.symbol);
      for (const auto& prior : auxiliary)
        Require(!CaseEqual(prior,b.symbol), "Duplicate auxiliary resource");
      auxiliary.push_back(b.symbol);
    } else {
      Require(!b.original_local, "Invalid backup flag on a list resource");
    }
  }
}
Manifest ReadManifest(const fs::path& root) {
  Manifest m;
  const auto path = Child(root,kManifest);
  if (!File(path)) return m;
  const auto value = json::parse(ReadText(path));
  const auto& o = value.as_object();
  if (const auto* assets = o.if_contains("assets"))
    for (const auto& item : assets->as_array()) {
      const auto& a = item.as_object();
      m.assets.push_back({ParseKind(Str(a,"kind")),Str(a,"file"),Str(a,"name"),
                          JsonBool(a,"downloaded",false)});
    }
  if (const auto* bindings = o.if_contains("bindings"))
    for (const auto& item : bindings->as_array()) {
      const auto& b = item.as_object();
      m.bindings.push_back({ParseKind(Str(b,"kind")),Str(b,"symbol"),Str(b,"file"),
                            JsonBool(b,"enabled",true),JsonBool(b,"originalLocal",false)});
    }
  ValidateManifest(m);
  return m;
}
std::string ManifestText(const Manifest& m) {
  ValidateManifest(m);
  json::array assets, bindings;
  for (const auto& a : m.assets)
    assets.emplace_back(json::object{{"kind",KindName(a.kind)},{"file",a.file},
        {"name",a.name},{"downloaded",a.downloaded}});
  for (const auto& b : m.bindings)
    bindings.emplace_back(json::object{{"kind",KindName(b.kind)},{"symbol",b.symbol},
        {"file",b.file},{"enabled",b.enabled},{"originalLocal",b.original_local}});
  return json::serialize(json::object{{"assets",std::move(assets)},
                                     {"bindings",std::move(bindings)}});
}

YAML::Node Missing() { return YAML::Node(YAML::NodeType::Undefined); }
YAML::Node Member(const YAML::Node& map, const std::string& key) {
  YAML::Node result = Missing();
  if (map.IsMap())
    for (const auto& pair : map)
      if (pair.first.IsScalar() && pair.first.Scalar() == key)
        result.reset(pair.second);  // Rime's read-only maps use the last key.
  return result;
}
std::string Scalar(const YAML::Node& node) {
  return node.IsScalar() ? node.Scalar() : "";
}
void ValidateYaml(const YAML::Node& node,bool strict,int depth,size_t& count,
                  std::set<int>& collection_marks) {
  Require(depth <= 40 && ++count <= 500000, "YAML nesting or alias expansion exceeds limit");
  if (strict && (node.IsMap() || node.IsSequence()) && node.Mark().pos >= 0)
    Require(collection_marks.insert(node.Mark().pos).second,
            "Shared YAML aliases cannot be safely edited");
  if (node.IsMap()) {
    std::set<std::string> keys;
    for (const auto& item : node) {
      Require(item.first.IsScalar(), "YAML mapping keys must be scalars");
      if (strict)
        Require(keys.insert(item.first.Scalar()).second, "Duplicate key in custom YAML");
      ValidateYaml(item.second,strict,depth+1,count,collection_marks);
    }
  } else if (node.IsSequence()) {
    for (const auto& item : node) ValidateYaml(item,strict,depth+1,count,collection_marks);
  }
  if (strict) {
    const auto tag = node.Tag();
    Require(tag.empty() || tag == "?" || tag == "!" ||
            Starts(tag,"tag:yaml.org,2002:"), "Unsupported custom YAML tag");
  }
}
YAML::Node ParseYaml(const std::string& text,bool strict) {
  Require(text.size() <= kMaxMetadata && text.find('\0') == std::string::npos,
          "Invalid configuration size or embedded NUL");
  const auto docs = YAML::LoadAll(text);
  Require(docs.size() <= 1,"Multiple YAML documents cannot be edited");
  auto node = docs.empty() || docs.front().IsNull() ?
      YAML::Node(YAML::NodeType::Map) : docs.front();
  Require(node.IsMap(),"Configuration root must be a mapping");
  size_t count = 0;
  std::set<int> collection_marks;
  ValidateYaml(node,strict,0,count,collection_marks);
  return node;
}
bool Equivalent(const YAML::Node& a,const YAML::Node& b) {
  if (a.Type() != b.Type()) return false;
  if (a.IsScalar()) return a.Scalar() == b.Scalar();
  if (a.IsSequence()) {
    if (a.size() != b.size()) return false;
    for (size_t i=0; i<a.size(); ++i)
      if (!Equivalent(a[i],b[i])) return false;
  } else if (a.IsMap()) {
    if (a.size() != b.size()) return false;
    for (const auto& item : a)
      if (!Equivalent(item.second,Member(b,item.first.Scalar()))) return false;
  }
  return true;
}
bool ContainsReference(const YAML::Node& node,const std::string& ref) {
  if (node.IsScalar()) return node.Scalar() == ref;
  if (node.IsSequence())
    for (const auto& child : node) if (ContainsReference(child,ref)) return true;
  if (node.IsMap())
    for (const auto& child : node) if (ContainsReference(child.second,ref)) return true;
  return false;
}
std::vector<std::string> Refs(const YAML::Node& root,const Resource& resource) {
  std::vector<std::string> result;
  if (Field(resource.kind).empty()) return result;
  const auto node = Member(Member(Member(root,"build"),resource.symbol),Field(resource.kind));
  if (node.IsScalar()) result.push_back(node.Scalar());
  if (node.IsSequence())
    for (const auto& item : node)
      if (item.IsScalar()) result.push_back(item.Scalar());
  return result;
}

// Keep the user's literal append/replacement semantics. Never flatten
// compiled base packs into a replacement that would freeze future updates.
std::string EditPatch(const std::string& original,const Resource& resource,
                      const std::set<std::string>& before,
                      const std::vector<std::string>& after) {
  auto root = ParseYaml(original,true);
  auto patch = Member(root,"patch");
  Require(!patch.IsDefined() || patch.IsMap(),"Existing patch is not a mapping");
  auto changed = YAML::Clone(root);
  if (!patch.IsDefined()) changed["patch"] = YAML::Node(YAML::NodeType::Map);
  auto next = changed["patch"];
  const auto field = "build/" + resource.symbol + "/" + Field(resource.kind);
  const auto append = field + "/+", replace = field + "/=";
  std::string destination = append, previous;
  static const std::regex operator_suffix("/(?:[+=]|[0-9]+\\+)$");
  if (patch.IsMap()) for (const auto& entry : patch) {
    const auto key = entry.first.Scalar();
    const auto normalized = std::regex_replace(key,operator_suffix,"");
    Require(!Starts(key,"__") &&
            !(Starts(key,field+"/") && key != append && key != replace) &&
            !(normalized != field && Starts(field,normalized+"/")),
            "Overlapping or external patch; resolve it before importing");
    if (key == field || key == append || key == replace) {
      Require(previous.empty(),"Conflicting resource list patches");
      previous = destination = key;
      Require(entry.second.IsSequence(),"Existing resource patch is not a literal list");
    }
  }
  std::set<std::string> remove = before;
  remove.insert(after.begin(),after.end());
  YAML::Node list(YAML::NodeType::Sequence);
  if (!previous.empty()) for (const auto& item : Member(patch,previous)) {
    Require(item.IsScalar(),"Resource patch contains non-scalar entries");
    if (!remove.count(item.Scalar())) list.push_back(YAML::Clone(item));
  }
  std::set<std::string> seen;
  for (const auto& ref : after)
    if (seen.insert(ref).second) list.push_back(ref);
  if (list.size() || (destination != append && !previous.empty())) next[destination] = list;
  else next.remove(destination);
  if (!next.size()) changed.remove("patch");
  if (Equivalent(root,changed)) return original;

  auto acceptable = [&](const std::string& text) {
    try { return Equivalent(ParseYaml(text,true),changed); }
    catch (...) { return false; }
  };
  auto line_start = [&](size_t pos) {
    if (pos > original.size()) return original.size();
    if (!pos) return size_t(0);
    auto p = original.rfind('\n',pos-1);
    return p == std::string::npos ? size_t(0) : p+1;
  };
  // For ordinary block patches edit only the resource's literal node.
  // Retain all unrelated bytes, and verify the entire semantic result.
  if (patch.IsMap() && patch.Style() != YAML::EmitterStyle::Flow && patch.size() &&
      Member(changed,"patch").IsDefined()) {
    size_t end = original.size();
    int mark = -1;
    for (const auto& entry : root) {
      if (entry.first.Scalar() == "patch") mark = entry.first.Mark().pos;
      else if (mark >= 0 && entry.first.Mark().pos > mark) {
        end = line_start(static_cast<size_t>(entry.first.Mark().pos)); break;
      }
    }
    size_t from=end,to=end;
    int indent=-1;
    bool found=previous.empty();
    for (const auto& entry : patch) {
      if (indent<0) indent=entry.first.Mark().column;
      if (!previous.empty() && entry.first.Scalar()==previous) {
        from=line_start(static_cast<size_t>(entry.first.Mark().pos)); found=true;
      } else if (!previous.empty() && found) {
        to=line_start(static_cast<size_t>(entry.first.Mark().pos)); break;
      }
    }
    if (found && indent>0 && from<=to && to<=original.size()) {
      std::string fragment;
      const auto replacement=Member(Member(changed,"patch"),destination);
      if (replacement.IsDefined()) {
        YAML::Node one(YAML::NodeType::Map);
        auto inline_list=YAML::Clone(replacement);
        inline_list.SetStyle(YAML::EmitterStyle::Flow);
        one[destination]=inline_list;
        fragment=std::string(static_cast<size_t>(indent),' ')+YAML::Dump(one)+"\n";
      }
      if (from!=to) {
        std::istringstream lines(original.substr(from,to-from));
        std::string line;
        while (std::getline(lines,line)) {
          const auto first=line.find_first_not_of(" \t\r");
          if (first!=std::string::npos && line[first]=='#') fragment+=line+"\n";
        }
      }
      if (from && original[from-1]!='\n') fragment.insert(fragment.begin(),'\n');
      const auto candidate=original.substr(0,from)+fragment+original.substr(to);
      if (acceptable(candidate)) return candidate;
    }
  }
  if (!patch.IsDefined() && Member(changed,"patch").IsDefined()) {
    YAML::Node one(YAML::NodeType::Map);
    one["patch"]=Member(changed,"patch");
    const auto candidate=original+"\n"+YAML::Dump(one)+"\n";
    if (acceptable(candidate)) return candidate;
  }
  // Empty/flow patch maps and removal of the final managed field can
  // require replacing the patch entry itself. Preserve unrelated root keys.
  if (patch.IsDefined() && root.Style()!=YAML::EmitterStyle::Flow) {
    size_t from=original.size(),to=original.size();
    bool found=false;
    for (const auto& entry : root) {
      if (entry.first.Scalar()=="patch") {
        from=line_start(static_cast<size_t>(entry.first.Mark().pos)); found=true;
      } else if (found) {
        to=line_start(static_cast<size_t>(entry.first.Mark().pos)); break;
      }
    }
    if (found && from<=to) {
      std::string fragment;
      const auto replacement=Member(changed,"patch");
      if (replacement.IsDefined()) {
        YAML::Node one(YAML::NodeType::Map);
        one["patch"]=replacement;
        fragment=YAML::Dump(one)+"\n";
      } else if (!changed.size()) {
        fragment="{}\n";
      }
      std::istringstream lines(original.substr(from,to-from));
      std::string line;
      while (std::getline(lines,line)) {
        const auto first=line.find_first_not_of(" \t\r");
        if (first!=std::string::npos && line[first]=='#') fragment+=line+"\n";
      }
      const auto candidate=original.substr(0,from)+fragment+original.substr(to);
      if (acceptable(candidate)) return candidate;
    }
  }
  Require(original.find('#')==std::string::npos,
          "Cannot safely edit this commented YAML layout; reorganize the patch first");
  const auto serialized=YAML::Dump(changed)+"\n";
  Require(acceptable(serialized),"YAML round trip changed configuration");
  return serialized;
}

struct Document {
  Scheme scheme;
  fs::path source_path;
  YAML::Node source,effective;
  std::string custom;
};
std::map<std::string,fs::path> Sources(const fs::path& root,const fs::path& shared) {
  std::map<std::string,fs::path> result;
  for (const auto& dir : {shared,root})
    for (const auto& entry : fs::directory_iterator(dir)) {
      const auto filename=entry.path().filename().u8string();
      if (!Ends(filename,".schema.yaml") || !SafeName(filename)) continue;
      if (!File(Child(dir,filename))) continue;
      auto id=filename.substr(0,filename.size()-12);
      Require(SafeName(id),"Invalid scheme filename");
      for (const auto& prior : result)
        Require(prior.first==id || !CaseEqual(prior.first,id),"Case-aliased schema filenames");
      result[id]=entry.path();
    }
  return result;
}
bool Fresh(const fs::path& root,const std::string& id,const fs::path& source) {
  const auto compiled=Child(root,"build/"+id+".schema.yaml");
  const auto custom=Child(root,id+".custom.yaml");
  return File(compiled) && fs::last_write_time(compiled)>=fs::last_write_time(source) &&
         (!File(custom) || fs::last_write_time(compiled)>=fs::last_write_time(custom));
}
std::vector<Document> Documents(const fs::path& root,const fs::path& shared,bool strict) {
  std::vector<Document> result;
  for (const auto& item : Sources(root,shared)) {
    const auto& id=item.first;
    Document doc;
    doc.scheme.id=doc.scheme.name=id;
    doc.source_path=item.second;
    try {
      Require(Fresh(root,id,item.second),"Scheme has no current compiled declaration; refresh resources");
      doc.effective=ParseYaml(ReadText(Child(root,"build/"+id+".schema.yaml")),false);
      Require(Scalar(Member(Member(doc.effective,"schema"),"schema_id"))==id,
              "Compiled scheme ID mismatch");
      auto display=Scalar(Member(Member(doc.effective,"schema"),"name"));
      if (!display.empty()) doc.scheme.name=display;
      if (strict) {
        doc.source=ParseYaml(ReadText(item.second),false);
        auto path=Child(root,id+".custom.yaml");
        if (File(path)) doc.custom=ReadText(path);
        ParseYaml(doc.custom,true);
      }
      const auto build=Member(doc.effective,"build");
      if (build.IsDefined()) Require(build.IsMap(),"Invalid compiled build mapping");
      if (build.IsMap()) for (const auto& entry : build) {
        auto symbol=entry.first.Scalar();
        auto type=Scalar(Member(entry.second,"type"));
        Require(!Starts(symbol,"__") &&
                !(type.empty() && (Member(entry.second,"__include").IsDefined() ||
                                    Member(entry.second,"__patch").IsDefined())),
                "Unresolved build resource declaration");
        if (!ValidSymbol(symbol) ||
            (type!="dictionary" && type!="rewrite" && type!="auxiliary")) continue;
        Resource res;
        res.symbol=symbol;
        res.kind=ParseKind(type);
        res.label=Scalar(Member(entry.second,"label"));
        if (res.label.empty()) res.label=symbol;
        if (res.kind==Kind::Rewrite && (Member(entry.second,"preset").IsDefined() ||
                                       !Member(entry.second,"files").IsSequence())) {
          res.importable=false;
          res.reason="Rewrite requires an explicit files list";
        }
        if (res.kind==Kind::Auxiliary) try { AuxPath(symbol); }
          catch (const std::exception& e) { res.importable=false; res.reason=e.what(); }
        doc.scheme.resources.push_back(std::move(res));
      }
    } catch (const std::exception& e) {
      if (strict) throw std::runtime_error(id+": "+e.what());
      doc.scheme.error=e.what();
      doc.scheme.resources.clear();
    }
    result.push_back(std::move(doc));
  }
  return result;
}
const Resource* FindResource(const Document& doc,Kind kind,const std::string& symbol) {
  for (const auto& resource : doc.scheme.resources)
    if (resource.kind==kind && resource.symbol==symbol) return &resource;
  return nullptr;
}
bool SameGroup(const Binding& binding,Kind kind,const std::string& symbol) {
  return binding.kind==kind && binding.symbol==symbol;
}
std::vector<const Document*> Owners(const std::vector<Document>& docs,Kind kind,
                                    const std::string& symbol) {
  std::vector<const Document*> result;
  for (const auto& doc : docs) {
    for (const auto& resource : doc.scheme.resources)
      Require(resource.kind!=kind || resource.symbol==symbol ||
              !CaseEqual(resource.symbol,symbol),"Case-aliased shared resource declarations");
    if (FindResource(doc,kind,symbol)) result.push_back(&doc);
  }
  return result;
}
std::string AssetName(Kind kind,const std::string& file,const fs::path& input) {
  const auto fallback=file.substr(0,file.size()-std::string(Suffix(kind)).size());
  if (kind!=Kind::Dictionary) return fallback;
  std::ifstream in(input,std::ios::binary);
  std::string buffer(65536,'\0');
  in.read(buffer.data(),static_cast<std::streamsize>(buffer.size()));
  buffer.resize(static_cast<size_t>(in.gcount()));
  if (Starts(buffer,"\xef\xbb\xbf")) buffer.erase(0,3);
  std::istringstream lines(buffer);
  std::string line,header;
  bool started=false;
  while (std::getline(lines,line)) {
    if (!line.empty() && line.back()=='\r') line.pop_back();
    if (line=="---" || Starts(line,"name:")) started=true;
    if (line=="..." && started) {
      try {
        auto name=Scalar(Member(ParseYaml(header,true),"name"));
        if (!name.empty() && name.size()<=240 &&
            std::none_of(name.begin(),name.end(),[](unsigned char c){return c<32;}))
          return name;
      } catch (...) {}
      break;
    }
    if (started) header+=line+"\n";
  }
  return fallback;
}

// Durable, same-volume resource transaction. Backups remain intact until
// both the new native compilation and reference verification have succeeded.
bool ManagedPath(const std::string& path) {
  if (path == kManifest) return true;
  for (Kind kind : {Kind::Dictionary,Kind::Rewrite,Kind::Auxiliary}) {
    const auto prefix = "resource_imports/" + Type(kind) + "/";
    if (Starts(path,prefix)) return ValidFile(kind,path.substr(prefix.size()));
  }
  if (Starts(path,"dicts/")) {
    static const std::regex pattern("dicts/[a-z0-9][a-z0-9_-]{0,63}\\.dict\\.yaml");
    return std::regex_match(path,pattern);
  }
  if (Starts(path,"resource_imports/patch_backups/")) {
    const auto name=path.substr(std::string("resource_imports/patch_backups/").size());
    return SafeName(name) && Ends(name,".custom.yaml");
  }
  const std::string original="resource_imports/original/";
  const auto name=Starts(path,original) ? path.substr(original.size()) : path;
  if (!SafeName(name)) return false;
  if (!Starts(path,original) && Ends(name,".custom.yaml")) return true;
  if (!Ends(name,".yaml")) return false;
  try { return AuxPath("$"+name.substr(0,name.size()-5))==name; }
  catch (...) { return false; }
}
fs::path TransactionPath(const fs::path& root,const std::string& relative) {
  return Child(root,std::string(kTxn)+"/"+relative);
}
void CleanTransaction(const fs::path& root) {
  const auto dir=Child(root,kTxn);
  if (!fs::exists(dir)) return;
  Require(fs::is_directory(dir),"Invalid resource transaction directory");
  auto owner=TransactionPath(root,"owner");
  Require((File(owner) && ReadText(owner,128)==kOwner) || fs::is_empty(dir),
          "Unknown resource transaction directory");
  for (const auto& entry : fs::recursive_directory_iterator(dir))
    Require(!(Attributes(entry.path()) & FILE_ATTRIBUTE_REPARSE_POINT),
            "Unsafe resource transaction directory");
  // Cleanup is entered only before publication or after commit/rollback.
  // Drop the completed journal first; leftover staging files are harmless.
  Remove(TransactionPath(root,"journal.json"));
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (entry.path()==owner) continue;
    fs::remove_all(entry.path());
  }
  Remove(owner);
  Require(fs::remove(dir),"Cannot remove completed resource transaction");
}
struct JournalEntry { std::string path; bool existed; };
struct Journal {
  bool committed=false;
  std::vector<JournalEntry> entries;
  std::set<std::string> schemas;
};
std::string JournalText(const Journal& journal) {
  json::array entries,schemas;
  for (const auto& entry : journal.entries)
    entries.emplace_back(json::object{{"path",entry.path},{"existed",entry.existed}});
  for (const auto& id : journal.schemas) schemas.emplace_back(id);
  return json::serialize(json::object{{"version",1},{"committed",journal.committed},
      {"entries",std::move(entries)},{"schemas",std::move(schemas)}});
}
Journal ReadJournal(const fs::path& root) {
  const auto owner=TransactionPath(root,"owner");
  Require(File(owner) && ReadText(owner,128)==kOwner,"Unknown resource transaction owner");
  const auto value=json::parse(ReadText(TransactionPath(root,"journal.json")));
  const auto& obj=value.as_object();
  Require(obj.at("version").as_int64()==1,"Unsupported resource transaction journal");
  Journal journal;
  journal.committed=obj.at("committed").as_bool();
  const auto& entries=obj.at("entries").as_array();
  Require(entries.size()<=12000,"Resource transaction contains too many files");
  std::vector<std::string> names;
  for (const auto& value : entries) {
    const auto& item=value.as_object();
    auto path=Str(item,"path");
    Require(ManagedPath(path),"Unsafe journal entry");
    for (const auto& prior : names)
      Require(!CaseEqual(prior,path),"Duplicate journal entry");
    names.push_back(path);
    journal.entries.push_back({path,item.at("existed").as_bool()});
  }
  for (const auto& value : obj.at("schemas").as_array()) {
    const auto& item=value.as_string();
    std::string id(item.data(),item.size());
    Require(SafeName(id),"Invalid journal schema ID");
    journal.schemas.insert(id);
  }
  return journal;
}
void WriteJournal(const fs::path& root,const Journal& journal) {
  const auto temp=TransactionPath(root,"journal.next");
  Remove(temp);
  WriteText(temp,JournalText(journal));
  Replace(temp,TransactionPath(root,"journal.json"));
}
std::set<std::string> ActiveSchemas(const fs::path& root) {
  const auto config=ParseYaml(ReadText(Child(root,"build/default.yaml")),false);
  std::set<std::string> ids;
  const auto list=Member(config,"schema_list");
  Require(list.IsSequence(),"Compiled default schema list is unavailable");
  for (const auto& item : list) {
    auto id=Scalar(Member(item,"schema"));
    if (!id.empty()) ids.insert(id);
  }
  Require(!ids.empty(),"No enabled input scheme");
  return ids;
}
void DeployAffected(Configurator& configurator,const fs::path& root,
                    const fs::path& shared,const std::set<std::string>& schemas) {
  if (schemas.empty()) return;
  const auto sources=Sources(root,shared);
  const auto active=ActiveSchemas(root);
  // Compile the declarations for inactive owners too. Only the normal
  // workspace deployment builds the active binary resources; compiling
  // inactive dictionaries separately could overwrite shared artifacts.
  for (const auto& id : schemas) {
    Require(sources.count(id)!=0,"Resource owner disappeared: "+id);
    Remove(Child(root,"build/"+id+".schema.yaml"));
    if (!active.count(id))
      Require(rime_get_api()->deploy_config_file((id+".schema.yaml").c_str(),"schema/version")!=0,
              "Cannot compile inactive resource owner: "+id);
  }
  Require(configurator.DeployWorkspaceInMaintenance()==0,"Resource deployment failed");
}
void RestoreJournal(Configurator& configurator,const fs::path& root,
                    const fs::path& shared,Journal journal) {
  if (journal.committed) { CleanTransaction(root); return; }
  for (size_t i=0;i<journal.entries.size();++i) {
    const auto& entry=journal.entries[i];
    auto target=Child(root,entry.path);
    if (entry.existed) {
      auto backup=TransactionPath(root,"backup/"+std::to_string(i));
      auto temporary=TransactionPath(root,"restore/"+std::to_string(i));
      Remove(temporary);
      Copy(backup,temporary);
      Replace(temporary,target);
    } else {
      Remove(target);
    }
  }
  DeployAffected(configurator,root,shared,journal.schemas);
  // Recording the finished rollback before cleanup makes recovery idempotent.
  journal.committed=true;
  WriteJournal(root,journal);
  CleanTransaction(root);
}
class Transaction {
 public:
  explicit Transaction(fs::path root):root_(std::move(root)) {
    const auto dir=Child(root_,kTxn);
    Require(!fs::exists(dir),"Recover the pending resource transaction first");
    fs::create_directories(dir);
    WriteText(TransactionPath(root_,"owner"),kOwner);
  }
  ~Transaction() {
    if (!published_) try { CleanTransaction(root_); } catch (...) {}
  }
  void StageText(const std::string& path,const std::string& text) {
    auto file=NewStage(path);
    WriteText(file,text);
    changes_[path]=file;
  }
  void StageFile(const std::string& path,const fs::path& source) {
    auto file=NewStage(path);
    Copy(source,file);
    changes_[path]=file;
  }
  void Delete(const std::string& path) {
    Require(ManagedPath(path),"Unmanaged resource file");
    Child(root_,path);
    changes_[path]=fs::path{};
  }
  void Publish(const std::set<std::string>& schemas) {
    journal_.schemas=schemas;
    for (const auto& change : changes_) {
      auto target=Child(root_,change.first);
      const bool existed=File(target);
      if (existed) Copy(target,TransactionPath(root_,"backup/"+
                                   std::to_string(journal_.entries.size())));
      journal_.entries.push_back({change.first,existed});
    }
    WriteJournal(root_,journal_);
    published_=true;
    // All originals have been saved before the first live file is changed.
    for (const auto& change : changes_) {
      auto target=Child(root_,change.first);
      if (change.second.empty()) Remove(target);
      else Replace(change.second,target);
    }
  }
  void Commit() {
    journal_.committed=true;
    WriteJournal(root_,journal_);
    // Once committed, cleanup failure must not trigger rollback.
    try { CleanTransaction(root_); } catch (...) {}
  }
  bool published() const { return published_; }
 private:
  fs::path NewStage(const std::string& path) {
    Require(ManagedPath(path),"Unmanaged resource file");
    Child(root_,path);
    return TransactionPath(root_,"staged/"+std::to_string(next_++));
  }
  fs::path root_;
  std::map<std::string,fs::path> changes_;
  Journal journal_;
  size_t next_=0;
  bool published_=false;
};

bool Recover(const fs::path& root,const fs::path& shared,Configurator& configurator) {
  const auto dir=Child(root,kTxn);
  if (!fs::exists(dir)) return true;
  if (File(TransactionPath(root,"journal.json")))
    RestoreJournal(configurator,root,shared,ReadJournal(root));
  else
    CleanTransaction(root);
  return true;
}
void Refresh(const fs::path& root,const fs::path& shared,Configurator& configurator) {
  auto sources=Sources(root,shared);
  auto active=ActiveSchemas(root);
  bool active_stale=false;
  for (const auto& item : sources)
    if (active.count(item.first) && !Fresh(root,item.first,item.second)) active_stale=true;
  if (active_stale)
    Require(configurator.DeployWorkspaceInMaintenance()==0,"Cannot refresh enabled input schemes");
  // The user explicitly requested a refresh. Compile missing declarations
  // for installed but inactive schemes without changing the selected list.
  sources=Sources(root,shared);
  for (const auto& item : sources) {
    if (!Fresh(root,item.first,item.second)) {
      Require(!active.count(item.first),"An enabled scheme still needs deployment: "+item.first);
      Remove(Child(root,"build/"+item.first+".schema.yaml"));
      Require(rime_get_api()->deploy_config_file((item.first+".schema.yaml").c_str(),"schema/version")!=0,
              "Cannot refresh scheme declaration: "+item.first);
    }
  }
  Documents(root,shared,true);
}
std::string ExistingWarning(const fs::path& root,const fs::path& shared,
    const Manifest& m,const Document& doc,const Resource& resource) {
  for (const auto& binding : m.bindings) {
    if (!SameGroup(binding,resource.kind,resource.symbol)) continue;
    const auto& asset=GetAsset(m,binding.kind,binding.file);
    if (!File(Child(root,AssetPath(asset)))) return "Imported file is missing; reimport it";
    if (binding.kind==Kind::Auxiliary) {
      if (binding.enabled) {
        if (!File(Child(root,AuxPath(binding.symbol))))
          return "Auxiliary override is missing; reimport it";
        if (binding.original_local ? !File(Child(root,AuxBackup(binding.symbol))) :
                                     !File(Child(shared,AuxPath(binding.symbol))))
          return "Original auxiliary source is missing";
      }
    } else {
      const auto refs=Refs(doc.effective,resource);
      const auto count=std::count(refs.begin(),refs.end(),Reference(asset));
      if (count!=(binding.enabled?1:0)) return "Compiled attachment differs from manifest; re-enable to repair";
    }
  }
  return {};
}
using Group=std::pair<Kind,std::string>;
void IncludeOwners(const std::vector<Document>& docs,const Group& group,
                   std::set<std::string>& affected) {
  auto owners=Owners(docs,group.first,group.second);
  Require(!owners.empty(),"Resource no longer has an installed owner");
  for (auto* owner : owners) affected.insert(owner->scheme.id);
}
bool SameFileBytes(const fs::path& a,const fs::path& b) {
  if (!File(a) || !File(b) || fs::file_size(a)!=fs::file_size(b)) return false;
  std::ifstream left(a,std::ios::binary),right(b,std::ios::binary);
  if (!left || !right) return false;
  std::array<char,65536> x{},y{};
  do {
    left.read(x.data(),x.size());
    right.read(y.data(),y.size());
    const auto n=left.gcount();
    if (n!=right.gcount() || !std::equal(x.begin(),x.begin()+n,y.begin())) return false;
  } while (!left.eof() && !right.eof());
  return left.eof() && right.eof() && !left.bad() && !right.bad();
}
void CheckOriginal(const fs::path& root,const fs::path& shared,const Binding& b) {
  Require(b.original_local ? File(Child(root,AuxBackup(b.symbol))) :
                             File(Child(shared,AuxPath(b.symbol))),
          "Cannot restore original auxiliary file: "+b.symbol);
}
void Verify(const fs::path& root,const fs::path& shared,const Manifest& before,
            const Manifest& after,const std::set<Group>& groups) {
  const auto docs=Documents(root,shared,true);
  for (const auto& group : groups) {
    const auto owners=Owners(docs,group.first,group.second);
    Require(!owners.empty(),"Resource declaration disappeared after deployment");
    if (group.first==Kind::Auxiliary) {
      for (const auto& b : after.bindings)
        if (SameGroup(b,group.first,group.second) && b.enabled) {
          CheckOriginal(root,shared,b);
          Require(SameFileBytes(Child(root,AuxPath(b.symbol)),
                       Child(root,AssetPath(GetAsset(after,b.kind,b.file)))),
                  "Auxiliary override differs from imported file after deployment");
        }
      continue;
    }
    std::map<std::string,int> expected;
    for (const auto& b : before.bindings)
      if (SameGroup(b,group.first,group.second))
        expected[Reference(GetAsset(before,b.kind,b.file))]=0;
    for (const auto& b : after.bindings)
      if (SameGroup(b,group.first,group.second))
        expected[Reference(GetAsset(after,b.kind,b.file))]=b.enabled?1:0;
    for (const auto* owner : owners) {
      const auto resource=FindResource(*owner,group.first,group.second);
      const auto refs=Refs(owner->effective,*resource);
      for (const auto& item : expected)
        Require(std::count(refs.begin(),refs.end(),item.first)==item.second,
                "Native attachment verification failed for "+owner->scheme.id+": "+item.first);
    }
  }
}
}  // namespace

// Like Android, compile declarations only for schemes the workspace did
// not already process. Never build their dictionaries or change selection.
void PrepareInactiveDeclarations(const std::set<std::string>& deployed) {
  try {
    const auto root=fs::canonical(WeaselUserDataPath());
    const auto shared=fs::canonical(WeaselSharedDataPath());
    for (const auto& item : Sources(root,shared)) {
      if (deployed.count(item.first)) continue;
      const auto filename=item.first+".schema.yaml";
      if (!rime_get_api()->deploy_config_file(filename.c_str(),"schema/version"))
        LOG(WARNING) << "Cannot compile inactive schema declaration: " << filename;
    }
  } catch (const std::exception& e) {
    // ReadCatalog reports incomplete metadata. Do not disable working input
    // because an unrelated inactive schema could not be read.
    LOG(WARNING) << "Cannot prepare inactive schema declarations: " << e.what();
  }
}

Catalog ReadCatalog() {
  Catalog catalog;
  try {
    const auto root=fs::canonical(WeaselUserDataPath());
    const auto shared=fs::canonical(WeaselSharedDataPath());
    if (File(TransactionPath(root,"journal.json"))) {
      catalog.incomplete=true;
      catalog.error="An interrupted resource transaction needs recovery. Refresh resources or redeploy.";
      return catalog;
    }
    const auto manifest=ReadManifest(root);
    catalog.assets=manifest.assets;
    catalog.bindings=manifest.bindings;
    for (auto& a : catalog.assets) a.missing=!File(Child(root,AssetPath(a)));
    auto docs=Documents(root,shared,false);
    for (auto& doc : docs) {
      if (!doc.scheme.error.empty()) catalog.incomplete=true;
      for (auto& res : doc.scheme.resources) {
        res.warning=ExistingWarning(root,shared,manifest,doc,res);
        const auto owners=Owners(docs,res.kind,res.symbol);
        for (const auto* owner : owners) {
          auto* other=FindResource(*owner,res.kind,res.symbol);
          if (!other->importable) {
            res.importable=false;
            res.reason=other->reason;
          }
        }
      }
      catalog.schemes.push_back(doc.scheme);
    }
  } catch (const std::exception& e) {
    catalog.incomplete=true;
    catalog.error=e.what();
  }
  return catalog;
}
bool RecoverPending(Configurator& configurator) {
  try {
    return Recover(fs::canonical(WeaselUserDataPath()),
                   fs::canonical(WeaselSharedDataPath()),configurator);
  } catch (const std::exception& e) {
    LOG(ERROR) << "Resource recovery failed: " << e.what();
    return false;
  }
}
int RefreshDeclarations(Configurator& configurator,std::string& error) {
  return configurator.WithMaintenance([&] {
    try {
      const auto root=fs::canonical(WeaselUserDataPath());
      const auto shared=fs::canonical(WeaselSharedDataPath());
      Recover(root,shared,configurator);
      const auto partial = weasel::ReadPartialDeployment(root / L"build");
      Require(partial && !partial->degraded(),
              "Complete deployment before refreshing resources.");
      Refresh(root,shared,configurator);
      return 0;
    } catch (const std::exception& e) { error=e.what(); return 1; }
  });
}
int Apply(Configurator& configurator,const Request& request,std::string& error) {
  return configurator.WithMaintenance([&] {
    try {
      const auto root=fs::canonical(WeaselUserDataPath());
      const auto shared=fs::canonical(WeaselSharedDataPath());
      Recover(root,shared,configurator);
      // A resource transaction must be able to restore a fully usable
      // baseline on failure. An already degraded workspace cannot guarantee it.
      const auto partial = weasel::ReadPartialDeployment(root / L"build");
      Require(partial && !partial->degraded(),
              "Complete deployment before changing resource attachments.");
      const auto catalog=Documents(root,shared,false);
      if (std::any_of(catalog.begin(),catalog.end(),[](const Document& doc) {
            return !doc.scheme.error.empty();
          }))
        Refresh(root,shared,configurator);
      const auto docs=Documents(root,shared,true);
      const auto old=ReadManifest(root);
      auto next=old;
      Require(ValidFile(request.kind,request.file),"Invalid resource filename or suffix");
      const auto* existing=FindAsset(old,request.kind,request.file);
      auto imports=request.imports;
      Require(imports.empty() || request.action==Action::Import,
              "Only imports can contain multiple files");
      if (request.action==Action::Import && imports.empty())
        imports.push_back({request.file,request.input});
      if (!imports.empty()) {
        Require(imports.size()<=kMaxImportFiles && imports.front().file==request.file &&
                (request.kind!=Kind::Auxiliary || imports.size()==1),
                "Invalid import batch (auxiliary resources accept one file)");
        for (size_t i=0;i<imports.size();++i) {
          const auto& item=imports[i];
          Require(ValidFile(request.kind,item.file),"Invalid resource filename or suffix: "+item.file);
          for (size_t j=0;j<i;++j)
            Require(!CaseEqual(item.file,imports[j].file),"Duplicate import filename: "+item.file);
          for (const auto& asset : old.assets)
            Require(asset.kind!=request.kind || asset.file==item.file || !CaseEqual(asset.file,item.file),
                    "A resource with a case-aliased filename already exists: "+item.file);
          Require(File(item.input) && fs::file_size(item.input)>0 &&
                  fs::file_size(item.input)<=kMaxAsset,"Import file is empty or exceeds 512 MiB: "+item.file);
        }
      }
      Transaction txn(root);
      std::set<Group> groups;
      std::set<std::string> affected;
      const Group target{request.kind,request.symbol};
      const bool importing=request.action==Action::Import;
      const bool attaching=importing || request.action==Action::Attach || request.action==Action::Enable;
      auto asset_matches=[&](const Asset& a) { return a.kind==request.kind && a.file==request.file; };
      auto binding_matches=[&](const Binding& b) { return SameGroup(b,target.first,target.second) &&
          (target.first==Kind::Auxiliary || b.file==request.file); };
      auto erase_asset=[&] { next.assets.erase(std::remove_if(next.assets.begin(),next.assets.end(),
                                             asset_matches),next.assets.end()); };
      if (request.action==Action::DeleteAsset) {
        Require(existing!=nullptr,"Resource is no longer in the library");
        Require(std::none_of(old.bindings.begin(),old.bindings.end(),[&](const Binding& b) {
          return b.kind==request.kind && b.file==request.file; }),"Remove all attachments before deleting this file");
        auto ref=Reference(*existing);
        for (const auto& doc : docs)
          Require(!ContainsReference(doc.source,ref) && !ContainsReference(doc.effective,ref) &&
                  !ContainsReference(ParseYaml(doc.custom,true),ref),
                  "Resource is still referenced by a scheme");
        txn.Delete(AssetPath(*existing));
        erase_asset();
      } else {
        Require(ValidSymbol(request.symbol),"Invalid resource name");
        const auto owner=std::find_if(docs.begin(),docs.end(),[&](const Document& d) {
          return d.scheme.id==request.scheme; });
        Require(owner!=docs.end(),"Input scheme is no longer installed");
        const auto* resource=FindResource(*owner,target.first,target.second);
        Require(resource!=nullptr,"Build resource no longer exists");
        const auto owners=Owners(docs,target.first,target.second);
        if (attaching) for (const auto* doc : owners)
          Require(FindResource(*doc,target.first,target.second)->importable,
                  "A shared resource declaration cannot be imported");
        groups.insert(target);
        IncludeOwners(docs,target,affected);
        if (importing) {
          // Stage all selected files under the same transaction before editing
          // any live patch or deploying. A bad later file cannot publish a prefix.
          for (const auto& item : imports) {
            const auto* prior=FindAsset(old,request.kind,item.file);
            Asset asset{request.kind,item.file,AssetName(request.kind,item.file,item.input),
                        prior && prior->downloaded};
            auto relative=AssetPath(asset);
            Require(prior || !File(Child(root,relative)),
                    "An unmanaged file with this name already exists: "+item.file);
            txn.StageFile(relative,item.input);
            next.assets.erase(std::remove_if(next.assets.begin(),next.assets.end(),
                [&](const Asset& a){return a.kind==request.kind && a.file==item.file;}),next.assets.end());
            next.assets.push_back(asset);
            // Updating one library file updates every enabled attachment.
            for (const auto& b : old.bindings)
              if (b.kind==request.kind && b.file==item.file && b.enabled) {
                Group group{b.kind,b.symbol};
                groups.insert(group);
                IncludeOwners(docs,group,affected);
              }
          }
        } else if (attaching) {
          Require(existing && File(Child(root,AssetPath(*existing))),
                  "Resource file is missing; reimport it");
        }
        const auto found=std::find_if(next.bindings.begin(),next.bindings.end(),binding_matches);
        const bool has=found!=next.bindings.end();
        Binding current;
        if (has) current=*found;

        if (request.kind==Kind::Auxiliary) {
          const auto live=AuxPath(request.symbol);
          const auto backup=AuxBackup(request.symbol);
          if (has && current.enabled) CheckOriginal(root,shared,current);
          if (attaching) {
            if (request.action==Action::Enable)
              Require(has && current.file==request.file,"Auxiliary attachment changed");
            bool original=has && current.enabled ? current.original_local : File(Child(root,live));
            if (!(has && current.enabled)) {
              Require(!File(Child(root,backup)),"Untracked auxiliary backup exists; recover it first");
              if (original) txn.StageFile(backup,Child(root,live));
              else Require(File(Child(shared,live)),"Original shared auxiliary source is missing");
            }
            if (has) next.bindings.erase(found);
            next.bindings.push_back({target.first,target.second,request.file,true,original});
          } else {
            Require(has && current.file==request.file,"Auxiliary attachment changed");
            if (current.enabled) {
              if (current.original_local) txn.StageFile(live,Child(root,backup));
              else txn.Delete(live);
              txn.Delete(backup);
            }
            next.bindings.erase(found);
            if (request.action==Action::Disable) {
              current.enabled=false;
              current.original_local=false;
              next.bindings.push_back(current);
            }
          }
          for (const auto& b : next.bindings)
            if (b.kind==Kind::Auxiliary && b.enabled &&
                ((b.symbol==target.second && attaching) || (importing && b.file==request.file))) {
              const auto previous=std::find_if(old.bindings.begin(),old.bindings.end(),
                  [&](const Binding& x){return SameGroup(x,b.kind,b.symbol) && x.enabled;});
              if (previous!=old.bindings.end()) CheckOriginal(root,shared,*previous);
              const auto input=importing && b.file==request.file ? imports.front().input :
                  Child(root,AssetPath(GetAsset(next,b.kind,b.file)));
              txn.StageFile(AuxPath(b.symbol),input);
            }
        } else {
          if (importing) {
            for (const auto& item : imports) {
              const auto binding=std::find_if(next.bindings.begin(),next.bindings.end(),
                  [&](const Binding& b){return SameGroup(b,target.first,target.second) && b.file==item.file;});
              if (binding!=next.bindings.end()) binding->enabled=true;
              else next.bindings.push_back({target.first,target.second,item.file,true,false});
            }
          } else if (attaching) {
            if (request.action==Action::Enable) Require(has,"Resource attachment changed");
            if (has) found->enabled=true;
            else next.bindings.push_back({target.first,target.second,request.file,true,false});
          } else {
            Require(has,"Resource attachment changed");
            if (request.action==Action::Disable) found->enabled=false;
            else next.bindings.erase(found);
          }
          std::set<std::string> before;
          std::vector<std::string> after;
          for (const auto& b : old.bindings)
            if (SameGroup(b,target.first,target.second))
              before.insert(Reference(GetAsset(old,b.kind,b.file)));
          for (const auto& b : next.bindings)
            if (SameGroup(b,target.first,target.second) && b.enabled)
              after.push_back(Reference(GetAsset(next,b.kind,b.file)));
          for (const auto* doc : owners) {
            for (const auto& ref : Refs(doc->source,*resource))
              Require(!before.count(ref) && std::find(after.begin(),after.end(),ref)==after.end(),
                      "Resource is directly referenced by source scheme: "+doc->scheme.id);
            const auto patched=EditPatch(doc->custom,*resource,before,after);
            if (patched!=doc->custom) {
              const auto name=doc->scheme.id+".custom.yaml";
              // Keep the first original patch even after successful import;
              // exotic YAML formatting can be restored from this backup.
              const auto backup="resource_imports/patch_backups/"+name;
              if (File(Child(root,name)) && !File(Child(root,backup)))
                txn.StageFile(backup,Child(root,name));
              txn.StageText(name,patched);
            }
          }
        }
        // Removing an attachment deliberately leaves the file in the library.
        // Deleting the file is a separate action, checked against all owners.
      }
      txn.StageText(kManifest,ManifestText(next));
      try {
        txn.Publish(affected);
        DeployAffected(configurator,root,shared,affected);
        Verify(root,shared,old,next,groups);
        txn.Commit();
      } catch (const std::exception& failure) {
        const std::string reason=failure.what();
        if (txn.published()) {
          try { RestoreJournal(configurator,root,shared,ReadJournal(root)); }
          catch (const std::exception& rollback) {
            throw std::runtime_error(reason+"; rollback pending: "+rollback.what());
          }
        }
        throw std::runtime_error(reason+"; original files retained or restored");
      }
      return 0;
    } catch (const std::exception& e) {
      error=e.what();
      LOG(ERROR) << "Resource operation failed: " << error;
      return 1;
    }
  });
}
// Command-line operations share the same transaction used by the GUI.
// This also permits native CI to test actual mounting and deployment.
int RunCli(Configurator& configurator,const std::vector<std::wstring>& args) {
  std::string error;
  try {
    Require(!args.empty(),"Expected resource action");
    const auto command=wtou8(args[0]);
    if (command=="refresh" && args.size()==1) {
      const int result=RefreshDeclarations(configurator,error);
      if (result) std::cerr << error << '\n';
      return result;
    }
    if (command=="delete" && args.size()==3) {
      const int result=Apply(configurator,{Action::DeleteAsset,ParseKind(wtou8(args[1])),
                                          {},{},wtou8(args[2]),{}},error);
      if (result) std::cerr << error << '\n';
      return result;
    }
    Require(args.size()>=5 && (command=="import" || args.size()==5),
            "Usage: /resource <import|attach|enable|disable|remove> <scheme> <kind> <symbol> <file> [more import files]");
    Action action;
    if (command=="import") action=Action::Import;
    else if (command=="attach") action=Action::Attach;
    else if (command=="enable") action=Action::Enable;
    else if (command=="disable") action=Action::Disable;
    else if (command=="remove") action=Action::RemoveBinding;
    else throw std::runtime_error("Unknown resource action");
    const fs::path input=action==Action::Import?fs::path(args[4]):fs::path{};
    const auto file=action==Action::Import?input.filename().u8string():wtou8(args[4]);
    Request request{action,ParseKind(wtou8(args[2])),wtou8(args[1]),wtou8(args[3]),file,input};
    if (action==Action::Import && args.size()>5)
      for (size_t i=4;i<args.size();++i) {
        fs::path path(args[i]);
        request.imports.push_back({path.filename().u8string(),path});
      }
    const int result=Apply(configurator,request,error);
    if (result) std::cerr << error << '\n';
    return result;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
  }
}
}  // namespace resource_imports

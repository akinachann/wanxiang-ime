// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <yaml-cpp/yaml.h>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// Shared with the Linux and macOS resource managers. Keep this header
// independent of Win32 and the Windows application's precompiled header.
namespace wanxiang::patch {
inline constexpr size_t kMaxMetadata = 2 * 1024 * 1024;
inline void Check(bool ok, const std::string& reason) {
  if (!ok) throw std::runtime_error(reason);
}
inline bool HasPrefix(const std::string& text,const std::string& prefix) {
  return text.compare(0, prefix.size(), prefix)==0;
}
inline YAML::Node Missing() { return YAML::Node(YAML::NodeType::Undefined); }
inline YAML::Node Member(const YAML::Node& map, const std::string& key) {
  YAML::Node result = Missing();
  if (map.IsMap())
    for (const auto& pair : map)
      if (pair.first.IsScalar() && pair.first.Scalar() == key)
        result.reset(pair.second);  // Rime's read-only maps use the last key.
  return result;
}
inline std::string Scalar(const YAML::Node& node) {
  return node.IsScalar() ? node.Scalar() : "";
}
inline void ValidateYaml(const YAML::Node& node,bool strict,int depth,size_t& count,
                  std::set<int>& collection_marks) {
  Check(depth <= 40 && ++count <= 500000, "YAML nesting or alias expansion exceeds limit");
  if (strict && (node.IsMap() || node.IsSequence()) && node.Mark().pos >= 0)
    Check(collection_marks.insert(node.Mark().pos).second,
            "Shared YAML aliases cannot be safely edited");
  if (node.IsMap()) {
    std::set<std::string> keys;
    for (const auto& item : node) {
      Check(item.first.IsScalar(), "YAML mapping keys must be scalars");
      if (strict)
        Check(keys.insert(item.first.Scalar()).second, "Duplicate key in custom YAML");
      ValidateYaml(item.second,strict,depth+1,count,collection_marks);
    }
  } else if (node.IsSequence()) {
    for (const auto& item : node) ValidateYaml(item,strict,depth+1,count,collection_marks);
  }
  if (strict) {
    const auto tag = node.Tag();
    Check(tag.empty() || tag == "?" || tag == "!" ||
            HasPrefix(tag,"tag:yaml.org,2002:"), "Unsupported custom YAML tag");
  }
}
inline YAML::Node ParseYaml(const std::string& text,bool strict) {
  Check(text.size() <= kMaxMetadata && text.find('\0') == std::string::npos,
          "Invalid configuration size or embedded NUL");
  const auto docs = YAML::LoadAll(text);
  Check(docs.size() <= 1,"Multiple YAML documents cannot be edited");
  auto node = docs.empty() || docs.front().IsNull() ?
      YAML::Node(YAML::NodeType::Map) : docs.front();
  Check(node.IsMap(),"Configuration root must be a mapping");
  size_t count = 0;
  std::set<int> collection_marks;
  ValidateYaml(node,strict,0,count,collection_marks);
  return node;
}
inline bool Equivalent(const YAML::Node& a,const YAML::Node& b) {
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
inline bool ContainsReference(const YAML::Node& node,const std::string& ref) {
  if (node.IsScalar()) return node.Scalar() == ref;
  if (node.IsSequence())
    for (const auto& child : node) if (ContainsReference(child,ref)) return true;
  if (node.IsMap())
    for (const auto& child : node) if (ContainsReference(child.second,ref)) return true;
  return false;
}
inline std::vector<std::string> Refs(const YAML::Node& root,const std::string& symbol,const std::string& attribute) {
  std::vector<std::string> result;
  if (attribute.empty()) return result;
  const auto node = Member(Member(Member(root,"build"),symbol),attribute);
  if (node.IsScalar()) result.push_back(node.Scalar());
  if (node.IsSequence())
    for (const auto& item : node)
      if (item.IsScalar()) result.push_back(item.Scalar());
  return result;
}

// Keep the user's literal append/replacement semantics. Never flatten
// compiled base packs into a replacement that would freeze future updates.
inline std::string EditPatch(const std::string& original,const std::string& symbol,const std::string& attribute,
                      const std::set<std::string>& before,
                      const std::vector<std::string>& after) {
  auto root = ParseYaml(original,true);
  auto patch = Member(root,"patch");
  Check(!patch.IsDefined() || patch.IsMap(),"Existing patch is not a mapping");
  auto changed = YAML::Clone(root);
  if (!patch.IsDefined()) changed["patch"] = YAML::Node(YAML::NodeType::Map);
  auto next = changed["patch"];
  const auto field = "build/" + symbol + "/" + attribute;
  const auto append = field + "/+", replace = field + "/=";
  const bool single = attribute == "source";
  std::string destination = single ? field : append, previous;
  static const std::regex operator_suffix("/(?:[+=]|[0-9]+\\+)$");
  if (patch.IsMap()) for (const auto& entry : patch) {
    const auto key = entry.first.Scalar();
    const auto normalized = std::regex_replace(key,operator_suffix,"");
    Check(!HasPrefix(key,"__") &&
            !(HasPrefix(key,field+"/") && key != append && key != replace) &&
            !(normalized != field && HasPrefix(field,normalized+"/")),
            "Overlapping or external patch; resolve it before importing");
    if (key == field || key == append || key == replace) {
      Check(previous.empty(),"Conflicting resource list patches");
      previous = destination = key;
      if (single) {
        Check(key == field && entry.second.IsScalar() && before.count(entry.second.Scalar()),
              "Auxiliary source has a manual override; remove it first");
        continue;
      }
      Check(entry.second.IsSequence(),"Existing resource patch is not a literal list");
    }
  }
  if (single) {
    Check(after.size() <= 1, "Only one auxiliary source can be active");
    if (after.empty()) next.remove(field);
    else next[field] = after.front();
  } else {
    std::set<std::string> remove = before;
    remove.insert(after.begin(),after.end());
    YAML::Node list(YAML::NodeType::Sequence);
    if (!previous.empty()) for (const auto& item : Member(patch,previous)) {
      Check(item.IsScalar(),"Resource patch contains non-scalar entries");
      if (!remove.count(item.Scalar())) list.push_back(YAML::Clone(item));
    }
    std::set<std::string> seen;
    for (const auto& ref : after)
      if (seen.insert(ref).second) list.push_back(ref);
    if (list.size() || (destination != append && !previous.empty())) next[destination] = list;
    else next.remove(destination);
  }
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
  Check(original.find('#')==std::string::npos,
          "Cannot safely edit this commented YAML layout; reorganize the patch first");
  const auto serialized=YAML::Dump(changed)+"\n";
  Check(acceptable(serialized),"YAML round trip changed configuration");
  return serialized;
}

} // namespace wanxiang::patch

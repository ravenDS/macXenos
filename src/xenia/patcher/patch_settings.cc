/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/patcher/patch_settings.h"

#include <cctype>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string.h"

namespace xe {
namespace patcher {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kSettingsFile = "patch_settings.toml";

// The dashboard (UI thread) and module loads (a guest thread) both rewrite
// the file.
std::mutex settings_mutex;

struct Settings {
  std::map<uint32_t, bool> apply;
  std::map<uint32_t, std::map<std::string, uint64_t>> modules;
};

bool ParseHex(std::string_view text, size_t max_digits, uint64_t& value) {
  if (text.empty() || text.size() > max_digits) {
    return false;
  }
  uint64_t result = 0;
  for (char c : text) {
    int digit;
    if (c >= '0' && c <= '9') {
      digit = c - '0';
    } else if (c >= 'a' && c <= 'f') {
      digit = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
      digit = c - 'A' + 10;
    } else {
      return false;
    }
    result = (result << 4) | uint64_t(digit);
  }
  value = result;
  return true;
}

bool ParseTitleId(std::string_view text, uint32_t& title_id) {
  uint64_t value = 0;
  if (text.size() != 8 || !ParseHex(text, 8, value)) {
    return false;
  }
  title_id = uint32_t(value);
  return true;
}

Settings Load(const fs::path& path) {
  Settings settings;
  std::error_code ec;
  if (!fs::exists(path, ec)) {
    return settings;
  }
  std::ifstream stream(path, std::ios::binary);
  toml::table table;
  try {
    table = toml::parse(stream, xe::path_to_utf8(path));
  } catch (const toml::parse_error& error) {
    XELOGW("Patch settings: cannot read {}: {}", xe::path_to_utf8(path),
           error.what());
    // Kept aside rather than lost to the next write.
    fs::path backup = path;
    backup += ".bak";
    fs::copy_file(path, backup, fs::copy_options::overwrite_existing, ec);
    return settings;
  }
  if (const toml::table* apply = table["apply"].as_table()) {
    for (const auto& [key, node] : *apply) {
      uint32_t title_id = 0;
      if (ParseTitleId(key.str(), title_id) && node.is_boolean()) {
        settings.apply[title_id] = node.as_boolean()->get();
      }
    }
  }
  if (const toml::table* modules = table["modules"].as_table()) {
    for (const auto& [key, node] : *modules) {
      uint32_t title_id = 0;
      const toml::table* names = node.as_table();
      if (!ParseTitleId(key.str(), title_id) || !names) {
        continue;
      }
      for (const auto& [name, hash_node] : *names) {
        uint64_t hash = 0;
        const auto* text = hash_node.as_string();
        if (text && ParseHex(text->get(), 16, hash)) {
          settings.modules[title_id][std::string(name.str())] = hash;
        }
      }
    }
  }
  return settings;
}

// A TOML basic string.
std::string Quote(std::string_view text) {
  std::string out = "\"";
  for (char c : text) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      out.push_back('\\');
      out.push_back(c);
    } else if (u < 0x20 || u == 0x7F) {
      out += fmt::format("\\u{:04X}", u);
    } else {
      out.push_back(c);
    }
  }
  out.push_back('"');
  return out;
}

bool Save(const fs::path& path, const Settings& settings) {
  std::ostringstream text;
  text << "# Game patches, per game: written by macXenos (Home > a recent "
          "game).\n"
          "#\n"
          "# [apply]: \"TITLEID\" = true or false applies that game's patches "
          "or not,\n"
          "# whatever \"Apply game patches\" (CPU > Patches and plugins, "
          "apply_patches)\n"
          "# says. A game not listed follows that setting.\n"
          "#\n"
          "# [modules.\"TITLEID\"]: the module hash of each executable the "
          "game last ran,\n"
          "# as a patch file's `hash` names it.\n";
  text << "\n[apply]\n";
  for (const auto& [title_id, on] : settings.apply) {
    text << fmt::format("\"{:08X}\" = {}\n", title_id, on ? "true" : "false");
  }
  for (const auto& [title_id, names] : settings.modules) {
    if (names.empty()) {
      continue;
    }
    text << fmt::format("\n[modules.\"{:08X}\"]\n", title_id);
    for (const auto& [name, hash] : names) {
      text << fmt::format("{} = \"{:016X}\"\n", Quote(name), hash);
    }
  }

  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  fs::path temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    const std::string data = text.str();
    out.write(data.data(), std::streamsize(data.size()));
    if (!out) {
      XELOGE("Patch settings: cannot write {}", xe::path_to_utf8(temp));
      return false;
    }
  }
  fs::rename(temp, path, ec);
  if (ec) {
    XELOGE("Patch settings: cannot replace {}: {}", xe::path_to_utf8(path),
           ec.message());
    fs::remove(temp, ec);
    return false;
  }
  return true;
}

}  // namespace

fs::path UserPatchesFolder(const fs::path& storage_root) {
  return storage_root / "patches";
}

fs::path BuiltInPatchesFolder() {
  const fs::path exe_folder = xe::filesystem::GetExecutableFolder();
  for (const fs::path& folder :
       {exe_folder / "game_patches",
        exe_folder / ".." / "Resources" / "game_patches"}) {
    std::error_code ec;
    if (fs::is_directory(folder, ec)) {
      return folder;
    }
  }
  return {};
}

TitlePatches GetTitlePatches(const fs::path& storage_root, uint32_t title_id) {
  std::lock_guard<std::mutex> lock(settings_mutex);
  const Settings settings = Load(storage_root / kSettingsFile);
  auto found = settings.apply.find(title_id);
  if (found == settings.apply.end()) {
    return TitlePatches::kDefault;
  }
  return found->second ? TitlePatches::kOn : TitlePatches::kOff;
}

bool SetTitlePatches(const fs::path& storage_root, uint32_t title_id,
                     TitlePatches setting) {
  std::lock_guard<std::mutex> lock(settings_mutex);
  const fs::path path = storage_root / kSettingsFile;
  Settings settings = Load(path);
  if (setting == TitlePatches::kDefault) {
    settings.apply.erase(title_id);
  } else {
    settings.apply[title_id] = setting == TitlePatches::kOn;
  }
  return Save(path, settings);
}

bool TitlePatchesApply(const fs::path& storage_root, uint32_t title_id,
                       bool apply_patches) {
  switch (GetTitlePatches(storage_root, title_id)) {
    case TitlePatches::kOn:
      return true;
    case TitlePatches::kOff:
      return false;
    case TitlePatches::kDefault:
    default:
      return apply_patches;
  }
}

std::vector<TitleModule> GetTitleModules(const fs::path& storage_root,
                                         uint32_t title_id) {
  std::lock_guard<std::mutex> lock(settings_mutex);
  const Settings settings = Load(storage_root / kSettingsFile);
  std::vector<TitleModule> modules;
  auto found = settings.modules.find(title_id);
  if (found != settings.modules.end()) {
    for (const auto& [name, hash] : found->second) {
      modules.push_back({name, hash});
    }
  }
  return modules;
}

void RecordTitleModule(const fs::path& storage_root, uint32_t title_id,
                       const std::string& name, uint64_t hash) {
  if (!title_id || name.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(settings_mutex);
  const fs::path path = storage_root / kSettingsFile;
  Settings settings = Load(path);
  auto& names = settings.modules[title_id];
  auto found = names.find(name);
  if (found != names.end() && found->second == hash) {
    return;
  }
  names[name] = hash;
  if (Save(path, settings)) {
    XELOGI("Patch settings: {:08X} {} has module hash {:016X}", title_id, name,
           hash);
  }
}

}  // namespace patcher
}  // namespace xe

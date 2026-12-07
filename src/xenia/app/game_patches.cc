/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/app/game_patches.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string.h"

namespace xe {
namespace app {

namespace {

namespace fs = std::filesystem;

// The names PatchDB loads: a title ID, then anything, then .patch.toml.
const std::regex kPatchFileName("^[A-Fa-f0-9]{8}.*\\.patch\\.toml$");

bool IsTitleFile(const std::string& name, uint32_t title_id) {
  // The prefix first: a patches folder may hold every game's files.
  const std::string prefix = fmt::format("{:08X}", title_id);
  if (name.size() < prefix.size()) {
    return false;
  }
  for (size_t i = 0; i < prefix.size(); ++i) {
    if (std::toupper(static_cast<unsigned char>(name[i])) != prefix[i]) {
      return false;
    }
  }
  return std::regex_match(name, kPatchFileName);
}

// The title's files in `folder`, by name.
std::vector<std::string> TitleFiles(const fs::path& folder, uint32_t title_id) {
  std::vector<std::string> names;
  std::error_code ec;
  if (folder.empty() || !fs::is_directory(folder, ec)) {
    return names;
  }
  for (const auto& entry : fs::directory_iterator(folder, ec)) {
    std::error_code entry_ec;
    if (!entry.is_regular_file(entry_ec)) {
      continue;
    }
    std::string name = xe::path_to_utf8(entry.path().filename());
    if (IsTitleFile(name, title_id)) {
      names.push_back(std::move(name));
    }
  }
  std::sort(names.begin(), names.end());
  return names;
}

bool ReadText(const fs::path& path, std::string& text) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return false;
  }
  std::ostringstream stream;
  stream << file.rdbuf();
  text = stream.str();
  return true;
}

bool WriteText(const fs::path& link, const std::string& text,
               std::string* error) {
  // Through a symlink to the file it names (a game-patches checkout), not
  // over the link.
  std::error_code canonical_ec;
  fs::path path = fs::weakly_canonical(link, canonical_ec);
  if (canonical_ec) {
    path = link;
  }
  fs::path temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(text.data(), std::streamsize(text.size()));
    if (!out) {
      if (error) {
        *error = "cannot write " + xe::path_to_utf8(temp);
      }
      return false;
    }
  }
  std::error_code ec;
  fs::rename(temp, path, ec);
  if (ec) {
    if (error) {
      *error = ec.message();
    }
    fs::remove(temp, ec);
    return false;
  }
  return true;
}

std::string ParseErrorText(const toml::parse_error& error) {
  const auto& where = error.source().begin;
  return where.line
             ? fmt::format("line {}: {}", where.line, error.description())
             : std::string(error.description());
}

// A string, or each string of an array.
std::vector<std::string> Strings(const toml::node* node) {
  std::vector<std::string> out;
  if (!node) {
    return out;
  }
  if (const auto* text = node->as_string()) {
    if (!text->get().empty()) {
      out.push_back(text->get());
    }
  } else if (const auto* array = node->as_array()) {
    for (const auto& item : *array) {
      if (const auto* text = item.as_string(); text && !text->get().empty()) {
        out.push_back(text->get());
      }
    }
  }
  return out;
}

std::string StringOf(const toml::table& table, std::string_view key) {
  const auto* text = table.get_as<std::string>(key);
  return text ? text->get() : std::string();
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

// The text's lines: where each starts and ends, its line break left out.
struct Line {
  size_t begin, end;
};
std::vector<Line> SplitLines(const std::string& text) {
  std::vector<Line> lines;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    const size_t next = end == std::string::npos ? text.size() + 1 : end + 1;
    if (end == std::string::npos) {
      end = text.size();
    }
    size_t stop = end;
    if (stop > start && text[stop - 1] == '\r') {
      --stop;
    }
    lines.push_back({start, stop});
    start = next;
  }
  return lines;
}

// Byte offset of 1-based `column` in the line, counting UTF-8 code points.
size_t ColumnOffset(std::string_view line, size_t column) {
  size_t offset = 0;
  for (size_t counted = 1; counted < column && offset < line.size();) {
    ++offset;
    while (offset < line.size() &&
           (static_cast<unsigned char>(line[offset]) & 0xC0) == 0x80) {
      ++offset;
    }
    ++counted;
  }
  return offset;
}

const toml::table* PatchTable(const toml::table& root, size_t index,
                              size_t* count) {
  const toml::array* patches = root.get_as<toml::array>("patch");
  *count = patches ? patches->size() : 0;
  if (!patches || index >= patches->size()) {
    return nullptr;
  }
  return (*patches)[index].as_table();
}

}  // namespace

GamePatchFile ReadGamePatchFile(const fs::path& path, bool built_in) {
  GamePatchFile file;
  file.path = path;
  file.file_name = xe::path_to_utf8(path.filename());
  file.built_in = built_in;
  std::string text;
  if (!ReadText(path, text)) {
    file.error = "cannot open the file";
    return file;
  }
  toml::table root;
  try {
    root = toml::parse(text, xe::path_to_utf8(path));
  } catch (const toml::parse_error& error) {
    file.error = ParseErrorText(error);
    return file;
  }
  file.title_name = StringOf(root, "title_name");
  const std::string title_id = StringOf(root, "title_id");
  file.title_id = uint32_t(std::strtoul(title_id.c_str(), nullptr, 16));
  for (std::string hash : Strings(root.get("hash"))) {
    if (hash.starts_with("0x") || hash.starts_with("0X")) {
      hash.erase(0, 2);
    }
    file.hashes.push_back(std::strtoull(hash.c_str(), nullptr, 16));
  }
  file.media_ids = Strings(root.get("media_id"));
  if (const toml::array* patches = root.get_as<toml::array>("patch")) {
    for (const auto& node : *patches) {
      const toml::table* table = node.as_table();
      if (!table) {
        continue;
      }
      GamePatch patch;
      patch.name = StringOf(*table, "name");
      patch.description = StringOf(*table, "desc");
      patch.author = StringOf(*table, "author");
      const auto* enabled = table->get_as<bool>("is_enabled");
      patch.enabled = enabled && enabled->get();
      file.patches.push_back(std::move(patch));
    }
  }
  return file;
}

std::vector<GamePatchFile> ListGamePatchFiles(const fs::path& user_folder,
                                              const fs::path& built_in_folder,
                                              uint32_t title_id) {
  std::vector<GamePatchFile> files;
  const std::vector<std::string> user = TitleFiles(user_folder, title_id);
  const std::set<std::string> user_names(user.begin(), user.end());
  for (const std::string& name : user) {
    files.push_back(ReadGamePatchFile(user_folder / xe::to_path(name), false));
  }
  for (const std::string& name : TitleFiles(built_in_folder, title_id)) {
    if (!user_names.count(name)) {
      files.push_back(
          ReadGamePatchFile(built_in_folder / xe::to_path(name), true));
    }
  }
  std::sort(files.begin(), files.end(),
            [](const GamePatchFile& a, const GamePatchFile& b) {
              return a.file_name < b.file_name;
            });
  return files;
}

std::string GamePatchFilesStamp(const fs::path& user_folder,
                                const fs::path& built_in_folder,
                                uint32_t title_id) {
  std::string stamp;
  for (const fs::path& folder : {user_folder, built_in_folder}) {
    for (const std::string& name : TitleFiles(folder, title_id)) {
      std::error_code ec;
      const fs::path path = folder / xe::to_path(name);
      const auto size = fs::file_size(path, ec);
      const auto time = fs::last_write_time(path, ec);
      stamp += fmt::format("{}|{}|{}\n", name, ec ? 0 : size,
                           time.time_since_epoch().count());
    }
    stamp += "--\n";
  }
  return stamp;
}

std::optional<std::string> SetPatchEnabledInText(const std::string& text,
                                                 size_t index, bool enabled,
                                                 std::string* error) {
  auto fail = [&](std::string why) -> std::optional<std::string> {
    if (error) {
      *error = std::move(why);
    }
    return std::nullopt;
  };
  toml::table root;
  try {
    root = toml::parse(text);
  } catch (const toml::parse_error& parse_error) {
    return fail(ParseErrorText(parse_error));
  }
  size_t count = 0;
  const toml::table* patch = PatchTable(root, index, &count);
  if (!patch) {
    return fail(fmt::format("there is no patch {} (the file has {})", index + 1,
                            count));
  }

  const std::vector<Line> lines = SplitLines(text);
  auto line_text = [&](size_t line) {
    const Line& l = lines[line - 1];
    return std::string_view(text).substr(l.begin, l.end - l.begin);
  };
  const std::string value = enabled ? "true" : "false";
  std::string out;

  if (const toml::node* current = patch->get("is_enabled")) {
    // Replace the value where it stands.
    const auto& at = current->source().begin;
    if (!at.line || at.line > lines.size()) {
      return fail("cannot find is_enabled in the file");
    }
    const std::string_view line = line_text(at.line);
    static const std::regex kAssignment(
        R"(^(\s*(?:is_enabled|"is_enabled"|'is_enabled')\s*=\s*)([^\s#,}]+))");
    std::cmatch match;
    size_t start = std::string::npos, length = 0;
    if (std::regex_search(line.data(), line.data() + line.size(), match,
                          kAssignment)) {
      start = size_t(match.position(2));
      length = size_t(match.length(2));
    } else if (current->is_boolean()) {
      // On a line of its own kind (an inline table): the value's column.
      start = ColumnOffset(line, at.column);
      const std::string_view rest = line.substr(start);
      length = rest.starts_with("true") ? 4 : rest.starts_with("false") ? 5 : 0;
      if (!length) {
        start = std::string::npos;
      }
    }
    if (start == std::string::npos) {
      return fail("cannot find is_enabled's value in the file");
    }
    const size_t offset = lines[at.line - 1].begin + start;
    out = text.substr(0, offset) + value + text.substr(offset + length);
  } else {
    // A line of its own after the patch's last plain value (name, desc,
    // author), indented as that is; else after its [[patch]] line.
    size_t after = 0, indent_line = 0;
    for (const auto& [key, node] : *patch) {
      if (node.is_table() || node.is_array()) {
        continue;
      }
      const auto& region = node.source();
      if (region.end.line > after) {
        after = region.end.line;
      }
      if (!indent_line || region.begin.line < indent_line) {
        indent_line = region.begin.line;
      }
    }
    std::string indent;
    if (after) {
      const std::string_view line = line_text(indent_line);
      indent = std::string(line.substr(0, line.find_first_not_of(" \t")));
    } else {
      after = patch->source().begin.line;
      if (!after || after > lines.size()) {
        return fail("cannot find the patch in the file");
      }
      const std::string_view line = line_text(after);
      indent =
          std::string(line.substr(0, line.find_first_not_of(" \t"))) + "    ";
    }
    if (after > lines.size()) {
      return fail("cannot find the patch in the file");
    }
    const bool crlf = text.find("\r\n") != std::string::npos;
    const std::string newline = crlf ? "\r\n" : "\n";
    const Line& last = lines[after - 1];
    const bool has_break = last.end < text.size();
    // After the line and its break (a last line without one gets one).
    size_t offset = last.end;
    if (has_break) {
      offset = text.find('\n', last.end) + 1;
    }
    const std::string added = (has_break ? "" : newline) + indent +
                              "is_enabled = " + value +
                              (has_break ? newline : "");
    out = text.substr(0, offset) + added + text.substr(offset);
  }

  // What PatchDB will read.
  try {
    const toml::table check = toml::parse(out);
    size_t check_count = 0;
    const toml::table* changed = PatchTable(check, index, &check_count);
    const auto* flag = changed ? changed->get_as<bool>("is_enabled") : nullptr;
    if (check_count != count || !flag || flag->get() != enabled) {
      return fail("the change did not read back as expected");
    }
  } catch (const toml::parse_error& parse_error) {
    return fail("the change broke the file: " + ParseErrorText(parse_error));
  }
  return out;
}

bool SetGamePatchEnabled(const fs::path& user_folder, const GamePatchFile& file,
                         size_t index, bool enabled, fs::path* written,
                         std::string* error) {
  std::string text;
  if (!ReadText(file.path, text)) {
    if (error) {
      *error = "cannot open " + xe::path_to_utf8(file.path);
    }
    return false;
  }
  const std::optional<std::string> changed =
      SetPatchEnabledInText(text, index, enabled, error);
  if (!changed) {
    return false;
  }
  fs::path target = file.path;
  if (file.built_in) {
    std::error_code ec;
    fs::create_directories(user_folder, ec);
    target = user_folder / file.path.filename();
  }
  if (!WriteText(target, *changed, error)) {
    return false;
  }
  if (written) {
    *written = target;
  }
  XELOGI("Game patches: {} patch {} ({}) turned {}{}", xe::path_to_utf8(target),
         index + 1, index < file.patches.size() ? file.patches[index].name : "",
         enabled ? "on" : "off",
         file.built_in ? ", copied from the built-in file" : "");
  return true;
}

std::string PatchFileTitle(std::string_view title_name) {
  std::string out;
  for (char c : title_name) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 ||
        std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos) {
      continue;
    }
    out.push_back(c);
  }
  // No doubled or edge spaces left where a character went.
  std::string tidy;
  for (char c : out) {
    if (c == ' ' && (tidy.empty() || tidy.back() == ' ')) {
      continue;
    }
    tidy.push_back(c);
  }
  while (!tidy.empty() && (tidy.back() == ' ' || tidy.back() == '.')) {
    tidy.pop_back();
  }
  return tidy;
}

std::optional<fs::path> CreateGamePatchFile(
    const fs::path& user_folder, uint32_t title_id,
    const std::string& title_name,
    const std::vector<patcher::TitleModule>& modules, std::string* error) {
  const std::string title = PatchFileTitle(title_name);
  const std::string name =
      title.empty() ? fmt::format("{:08X}.patch.toml", title_id)
                    : fmt::format("{:08X} - {}.patch.toml", title_id, title);
  std::error_code ec;
  fs::create_directories(user_folder, ec);
  const fs::path path = user_folder / xe::to_path(name);
  if (fs::exists(path, ec)) {
    if (error) {
      *error = name + " already exists";
    }
    return std::nullopt;
  }

  std::string text = fmt::format(
      "# Game patches for {} ({:08X}), made by macXenos for you to fill in.\n"
      "# Format: https://github.com/xenia-canary/game-patches\n"
      "#\n"
      "# hash: the module hash of each executable the patches are for. A "
      "patch\n"
      "# applies only to a module whose hash is listed. macXenos fills in "
      "the ones\n"
      "# it saw the game run; xenia.log shows them as \"Module Hash\" when "
      "the game\n"
      "# starts. Several: hash = [\"...\", \"...\"]\n",
      title_name.empty() ? std::string("this game") : title_name, title_id);
  text += "title_name = " + Quote(title_name) + "\n";
  text += fmt::format("title_id = \"{:08X}\"\n", title_id);
  if (modules.empty()) {
    text +=
        "hash = \"\" # Play the game once and reopen Game patches to see its "
        "hash, or copy it from xenia.log.\n";
  } else if (modules.size() == 1) {
    text += fmt::format("hash = \"{:016X}\" # {}\n", modules[0].hash,
                        modules[0].name);
  } else {
    text += "hash = [\n";
    for (const patcher::TitleModule& module : modules) {
      text += fmt::format("    \"{:016X}\", # {}\n", module.hash, module.name);
    }
    text += "]\n";
  }
  text +=
      "\n"
      "# Each patch is a [[patch]] table, then the values it writes:\n"
      "#\n"
      "# [[patch]]\n"
      "#     name = \"60 FPS\"\n"
      "#     desc = \"What the patch does.\"\n"
      "#     author = \"Your name\"\n"
      "#     is_enabled = false\n"
      "#\n"
      "#     [[patch.be32]]\n"
      "#         address = 0x82000000\n"
      "#         value = 0x60000000\n"
      "#\n"
      "# Value types: be8, be16, be32, be64, f32, f64, string, u16string, "
      "array.\n";

  if (!WriteText(path, text, error)) {
    return std::nullopt;
  }
  XELOGI("Game patches: created {}", xe::path_to_utf8(path));
  return path;
}

}  // namespace app
}  // namespace xe

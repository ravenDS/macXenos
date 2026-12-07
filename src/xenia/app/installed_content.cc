/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/app/installed_content.h"

#include <array>
#include <cctype>
#include <cstring>
#include <fstream>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string.h"

namespace xe {
namespace app {

namespace {

namespace fs = std::filesystem;

// Content types listed elsewhere, and the dashboard's own title.
constexpr uint32_t kSavedGame = 0x00000001;
constexpr uint32_t kProfile = 0x00010000;
constexpr uint32_t kDashboardTitleId = 0xFFFE07D1;

// A header file (ContentManager::WriteContentHeaderFile, VirtualFileSystem::
// ExtractContentHeader) is an XCONTENT_AGGREGATE_DATA, big-endian: the
// display name is 128 UTF-16 characters at 0x8. A package Install Content
// extracted has its license mask after it, as the host wrote it
// (ContentPackage::LoadPackageLicenseMask reads it back the same way).
constexpr size_t kHeaderSize = 0x148;
constexpr size_t kDisplayNameOffset = 0x8;
constexpr size_t kDisplayNameLength = 128;

// `name` is `digits` hexadecimal digits; its value in `value`.
template <typename T>
bool ParseHex(const std::string& name, size_t digits, T& value) {
  if (name.size() != digits) {
    return false;
  }
  T result = 0;
  for (char c : name) {
    const int digit =
        std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
        : std::isxdigit(static_cast<unsigned char>(c))
            ? std::toupper(static_cast<unsigned char>(c)) - 'A' + 10
            : -1;
    if (digit < 0) {
      return false;
    }
    result = T(result << 4) | T(digit);
  }
  value = result;
  return true;
}

bool IsListed(uint32_t title_id, uint32_t content_type) {
  return title_id != kDashboardTitleId && content_type != kSavedGame &&
         content_type != kProfile;
}

// The name and license mask a header gives `content`.
void ReadHeader(const fs::path& header_path, InstalledContent& content) {
  std::ifstream file(header_path, std::ios::binary);
  std::array<uint8_t, kHeaderSize> data{};
  if (!file.read(reinterpret_cast<char*>(data.data()), data.size())) {
    return;
  }
  std::u16string name;
  for (size_t i = 0; i < kDisplayNameLength; ++i) {
    const size_t at = kDisplayNameOffset + i * 2;
    const char16_t c = char16_t((data[at] << 8) | data[at + 1]);
    if (!c) {
      break;
    }
    name.push_back(c);
  }
  content.display_name = xe::to_utf8(name);

  uint32_t license_mask = 0;
  if (file.read(reinterpret_cast<char*>(&license_mask), sizeof(license_mask))) {
    content.license_mask = license_mask;
  }
}

// The package folders of one type folder.
void ListType(const fs::path& title_folder, const fs::path& info_root,
              uint64_t xuid, uint32_t title_id, const std::string& type_name,
              uint32_t content_type, std::vector<InstalledContent>& out) {
  std::error_code ec;
  for (const auto& entry :
       fs::directory_iterator(title_folder / type_name, ec)) {
    std::error_code entry_ec;
    if (!entry.is_directory(entry_ec)) {
      continue;
    }
    InstalledContent content;
    content.xuid = xuid;
    content.title_id = title_id;
    content.content_type = content_type;
    content.file_name = xe::path_to_utf8(entry.path().filename());
    content.path = entry.path();

    const fs::path headers = title_folder / "Headers" / type_name;
    ReadHeader(headers / (content.file_name + ".header"), content);

    for (const auto& file : fs::recursive_directory_iterator(
             entry.path(), fs::directory_options::skip_permission_denied,
             entry_ec)) {
      std::error_code file_ec;
      if (file.is_regular_file(file_ec)) {
        const uint64_t size = file.file_size(file_ec);
        if (!file_ec) {
          content.size += size;
        }
        ++content.file_count;
      }
    }

    // What the package said of itself, when macXenos installed it.
    const fs::path info = info_root / fmt::format("{:016X}", xuid) /
                          fmt::format("{:08X}", title_id) / type_name /
                          content.file_name;
    fs::path info_file = info;
    info_file += ".toml";
    std::ifstream info_stream(info_file);
    if (info_stream.is_open()) {
      try {
        const toml::table table = toml::parse(info_stream);
        content.title_name = table["title_name"].value_or(std::string());
        content.description = table["description"].value_or(std::string());
        content.publisher = table["publisher"].value_or(std::string());
      } catch (const toml::parse_error& error) {
        XELOGW("Installed content: cannot read {}: {}",
               xe::path_to_utf8(info_file), error.what());
      }
    }
    fs::path thumbnail = info;
    thumbnail += ".png";
    if (!fs::exists(thumbnail, entry_ec)) {
      // The picture a game gave content it made (ContentManager).
      thumbnail = headers / (content.file_name + ".thumbnail.png");
      if (!fs::exists(thumbnail, entry_ec)) {
        thumbnail.clear();
      }
    }
    content.thumbnail = thumbnail;
    out.push_back(std::move(content));
  }
}

// What the parts of a key name: "XUID/TITLE/TYPE/package".
struct KeyParts {
  uint64_t xuid = 0;
  uint32_t title_id = 0;
  uint32_t content_type = 0;
  std::string xuid_name, title_name, type_name, file_name;
};

std::optional<KeyParts> ParseKey(std::string_view key) {
  KeyParts parts;
  std::string* fields[] = {&parts.xuid_name, &parts.title_name,
                           &parts.type_name, &parts.file_name};
  size_t start = 0;
  for (size_t i = 0; i < 4; ++i) {
    const size_t end = i < 3 ? key.find('/', start) : key.size();
    if (end == std::string_view::npos) {
      return std::nullopt;
    }
    *fields[i] = std::string(key.substr(start, end - start));
    start = end + 1;
  }
  // A package folder of its own, nothing above or beside it.
  const std::string& file = parts.file_name;
  if (file.empty() || file == "." || file == ".." ||
      file.find('/') != std::string::npos ||
      file.find('\\') != std::string::npos ||
      file.find('\0') != std::string::npos) {
    return std::nullopt;
  }
  if (!ParseHex(parts.xuid_name, 16, parts.xuid) ||
      !ParseHex(parts.title_name, 8, parts.title_id) ||
      !ParseHex(parts.type_name, 8, parts.content_type) ||
      !IsListed(parts.title_id, parts.content_type)) {
    return std::nullopt;
  }
  return parts;
}

}  // namespace

uint32_t CountInstalledContent(const fs::path& content_root,
                               uint32_t title_id) {
  uint32_t count = 0;
  const std::string title_name = fmt::format("{:08X}", title_id);
  std::error_code ec;
  for (const auto& xuid_entry : fs::directory_iterator(content_root, ec)) {
    uint64_t xuid = 0;
    std::error_code entry_ec;
    if (!xuid_entry.is_directory(entry_ec) ||
        !ParseHex(xe::path_to_utf8(xuid_entry.path().filename()), 16, xuid)) {
      continue;
    }
    const fs::path title_folder = xuid_entry.path() / title_name;
    for (const auto& type_entry :
         fs::directory_iterator(title_folder, entry_ec)) {
      uint32_t content_type = 0;
      std::error_code type_ec;
      if (!type_entry.is_directory(type_ec) ||
          !ParseHex(xe::path_to_utf8(type_entry.path().filename()), 8,
                    content_type) ||
          !IsListed(title_id, content_type)) {
        continue;
      }
      for (const auto& package :
           fs::directory_iterator(type_entry.path(), type_ec)) {
        std::error_code package_ec;
        if (package.is_directory(package_ec)) {
          ++count;
        }
      }
    }
  }
  return count;
}

fs::path FindTitleUpdate(const fs::path& content_root, uint32_t title_id) {
  const fs::path folder = content_root / "0000000000000000" /
                          fmt::format("{:08X}", title_id) / "000B0000";
  std::error_code ec;
  // In the directory's own order, as xe::filesystem::ListFiles reads it.
  for (const auto& entry : fs::directory_iterator(folder, ec)) {
    std::error_code entry_ec;
    if (entry.is_directory(entry_ec)) {
      return entry.path();
    }
  }
  return {};
}

std::string InstalledContent::key() const {
  return fmt::format("{:016X}/{:08X}/{:08X}/{}", xuid, title_id, content_type,
                     file_name);
}

std::vector<InstalledContent> ListInstalledContent(const fs::path& content_root,
                                                   const fs::path& info_root) {
  std::vector<InstalledContent> out;
  std::error_code ec;
  for (const auto& xuid_entry : fs::directory_iterator(content_root, ec)) {
    uint64_t xuid = 0;
    std::error_code entry_ec;
    if (!xuid_entry.is_directory(entry_ec) ||
        !ParseHex(xe::path_to_utf8(xuid_entry.path().filename()), 16, xuid)) {
      continue;
    }
    for (const auto& title_entry :
         fs::directory_iterator(xuid_entry.path(), entry_ec)) {
      uint32_t title_id = 0;
      std::error_code title_ec;
      if (!title_entry.is_directory(title_ec) ||
          !ParseHex(xe::path_to_utf8(title_entry.path().filename()), 8,
                    title_id) ||
          title_id == kDashboardTitleId) {
        continue;
      }
      for (const auto& type_entry :
           fs::directory_iterator(title_entry.path(), title_ec)) {
        uint32_t content_type = 0;
        const std::string type_name =
            xe::path_to_utf8(type_entry.path().filename());
        std::error_code type_ec;
        if (!type_entry.is_directory(type_ec) ||
            !ParseHex(type_name, 8, content_type) ||
            !IsListed(title_id, content_type)) {
          continue;
        }
        ListType(title_entry.path(), info_root, xuid, title_id, type_name,
                 content_type, out);
      }
    }
  }
  return out;
}

std::optional<InstalledContent> FindInstalledContent(
    const fs::path& content_root, const fs::path& info_root,
    std::string_view key) {
  const auto parts = ParseKey(key);
  if (!parts) {
    return std::nullopt;
  }
  const fs::path title_folder =
      content_root / parts->xuid_name / parts->title_name;
  std::vector<InstalledContent> found;
  ListType(title_folder, info_root, parts->xuid, parts->title_id,
           parts->type_name, parts->content_type, found);
  for (auto& content : found) {
    if (content.file_name == parts->file_name) {
      return std::move(content);
    }
  }
  return std::nullopt;
}

bool DeleteInstalledContent(const fs::path& content_root,
                            const fs::path& info_root,
                            const InstalledContent& content) {
  // Only what ListInstalledContent lists, inside the content folder.
  const auto parts = ParseKey(content.key());
  if (!parts) {
    return false;
  }
  const fs::path title_folder =
      content_root / parts->xuid_name / parts->title_name;
  const fs::path package = title_folder / parts->type_name / parts->file_name;
  std::error_code ec;
  if (!fs::is_directory(package, ec)) {
    return false;
  }
  fs::remove_all(package, ec);
  if (ec) {
    XELOGE("Installed content: cannot delete {}: {}", xe::path_to_utf8(package),
           ec.message());
    return false;
  }
  // Its header and picture, and what macXenos kept about it.
  const fs::path headers = title_folder / "Headers" / parts->type_name;
  fs::remove(headers / (parts->file_name + ".header"), ec);
  fs::remove(headers / (parts->file_name + ".thumbnail.png"), ec);
  const fs::path info = info_root / parts->xuid_name / parts->title_name /
                        parts->type_name / parts->file_name;
  for (const char* extension : {".toml", ".png"}) {
    fs::path file = info;
    file += extension;
    fs::remove(file, ec);
  }
  XELOGI("Installed content: deleted {}", content.key());
  return true;
}

}  // namespace app
}  // namespace xe

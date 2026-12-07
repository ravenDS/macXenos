/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/app/game_info.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>

#include "xenia/base/byte_order.h"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string.h"
#include "xenia/kernel/util/xex2_info.h"
#include "xenia/vfs/devices/disc_image_device.h"
#include "xenia/vfs/devices/disc_zarchive_device.h"
#include "xenia/vfs/devices/stfs_xbox.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"

namespace xe {
namespace app {

namespace {

namespace fs = std::filesystem;

// Enough for every header seen; a header that says it's longer is read up to
// this much.
constexpr size_t kMaxHeader = 0x100000;

std::string Lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return text;
}

// The header part of an XEX2 file, `read` reading `size` bytes at `offset`.
template <typename Read>
std::vector<uint8_t> ReadXexHeaderBytes(uint64_t file_size, Read read) {
  std::vector<uint8_t> data(size_t(std::min<uint64_t>(file_size, 0x10000)));
  data.resize(read(data.data(), data.size(), 0));
  if (data.size() < 0x18 || std::memcmp(data.data(), "XEX2", 4) != 0) {
    return data;
  }
  const uint32_t header_size = xe::load_and_swap<uint32_t>(data.data() + 0x8);
  const size_t wanted = size_t(std::min<uint64_t>(
      std::min<uint64_t>(header_size, kMaxHeader), file_size));
  if (wanted > data.size()) {
    const size_t have = data.size();
    data.resize(wanted);
    data.resize(have + read(data.data() + have, wanted - have, have));
  }
  return data;
}

std::optional<XexHeaderInfo> ReadXexFile(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  std::error_code ec;
  const uint64_t size = fs::file_size(path, ec);
  if (ec) {
    return std::nullopt;
  }
  return ParseXexHeader(ReadXexHeaderBytes(
      size, [&](uint8_t* out, size_t length, uint64_t offset) -> size_t {
        file.clear();
        file.seekg(std::streamoff(offset));
        file.read(reinterpret_cast<char*>(out), std::streamsize(length));
        return size_t(file.gcount());
      }));
}

// default.xex on a mounted device: a disc image or a package.
std::optional<XexHeaderInfo> ReadXexOnDevice(vfs::Device& device) {
  vfs::Entry* entry = device.ResolvePath("default.xex");
  if (!entry) {
    return std::nullopt;
  }
  vfs::File* file = nullptr;
  if (entry->Open(xe::filesystem::FileAccess::kGenericRead, &file) != 0 ||
      !file) {
    return std::nullopt;
  }
  auto info = ParseXexHeader(ReadXexHeaderBytes(
      entry->size(), [&](uint8_t* out, size_t length, uint64_t offset) {
        size_t read = 0;
        file->ReadSync(std::span<uint8_t>(out, length), size_t(offset), &read);
        return read;
      }));
  file->Destroy();
  return info;
}

uint64_t FolderSize(const fs::path& folder) {
  uint64_t size = 0;
  std::error_code ec;
  for (const auto& entry : fs::recursive_directory_iterator(
           folder, fs::directory_options::skip_permission_denied, ec)) {
    std::error_code entry_ec;
    if (entry.is_regular_file(entry_ec)) {
      const uint64_t file_size = entry.file_size(entry_ec);
      if (!entry_ec) {
        size += file_size;
      }
    }
  }
  return size;
}

}  // namespace

std::optional<XexHeaderInfo> ParseXexHeader(const std::vector<uint8_t>& data) {
  auto be32 = [&](size_t offset) -> std::optional<uint32_t> {
    if (offset + 4 > data.size()) {
      return std::nullopt;
    }
    return xe::load_and_swap<uint32_t>(data.data() + offset);
  };
  if (data.size() < 0x18 || std::memcmp(data.data(), "XEX2", 4) != 0) {
    return std::nullopt;
  }
  XexHeaderInfo info;
  bool found = false;
  const uint32_t count = std::min<uint32_t>(be32(0x14).value_or(0), 0x100);
  // A patch's descriptor: the version it makes the game.
  for (uint32_t i = 0; i < count; ++i) {
    const size_t entry = 0x18 + size_t(i) * 8;
    if (be32(entry) !=
        uint32_t(xex2_header_keys::XEX_HEADER_DELTA_PATCH_DESCRIPTOR)) {
      continue;
    }
    const size_t at = be32(entry + 4).value_or(0);
    if (const auto target = be32(at + offsetof(xex2_opt_delta_patch_descriptor,
                                               target_version_value));
        at && target) {
      info.patch_target_version = *target;
      found = true;
    }
    break;
  }
  for (uint32_t i = 0; i < count; ++i) {
    const size_t entry = 0x18 + size_t(i) * 8;
    if (be32(entry) != uint32_t(xex2_header_keys::XEX_HEADER_EXECUTION_INFO)) {
      continue;
    }
    const size_t at = be32(entry + 4).value_or(0);
    if (!at || at + sizeof(xex2_opt_execution_info) > data.size()) {
      break;
    }
    xex2_opt_execution_info execution;
    std::memcpy(&execution, data.data() + at, sizeof(execution));
    info.title_id = execution.title_id;
    info.media_id = execution.media_id;
    info.version = execution.version_value;
    info.base_version = execution.base_version_value;
    info.disc_number = execution.disc_number;
    info.disc_count = execution.disc_count;
    found = true;
    break;
  }
  const uint32_t security = be32(0x10).value_or(0);
  if (security) {
    const auto region = be32(security + offsetof(xex2_security_info, region));
    const auto flags =
        be32(security + offsetof(xex2_security_info, image_flags));
    if (region) {
      info.region =
          flags && (*flags & XEX_IMAGE_REGION_FREE) ? 0xFFFFFFFFu : *region;
      found = true;
    }
  }
  if (!found) {
    return std::nullopt;
  }
  return info;
}

std::optional<uint32_t> ReadTitleUpdateVersion(const fs::path& package_folder) {
  std::error_code ec;
  fs::path patch;
  std::vector<fs::path> others;
  for (const auto& entry : fs::directory_iterator(package_folder, ec)) {
    std::error_code entry_ec;
    if (!entry.is_regular_file(entry_ec)) {
      continue;
    }
    const std::string name = Lower(xe::path_to_utf8(entry.path().filename()));
    if (name == "default.xexp") {
      patch = entry.path();
      break;
    }
    if (name.size() > 5 && name.ends_with(".xexp")) {
      others.push_back(entry.path());
    }
  }
  if (patch.empty() && !others.empty()) {
    std::sort(others.begin(), others.end());
    patch = others.front();
  }
  if (patch.empty()) {
    return std::nullopt;
  }
  const auto xex = ReadXexFile(patch);
  if (!xex) {
    return std::nullopt;
  }
  if (xex->patch_target_version) {
    return xex->patch_target_version;
  }
  return xex->version ? std::optional<uint32_t>(xex->version) : std::nullopt;
}

GameInfo ReadGameInfo(const fs::path& given) {
  GameInfo info;
  std::error_code ec;
  // A game folder: its default.xex.
  fs::path path = given;
  if (fs::is_directory(path, ec)) {
    path /= "default.xex";
  }
  if (!fs::is_regular_file(path, ec)) {
    return info;
  }
  const std::string ext = Lower(xe::path_to_utf8(path.extension()));
  const uint64_t file_size = fs::file_size(path, ec);

  if (ext == ".xex") {
    info.format = GameInfo::Format::kExecutable;
    if (auto xex = ReadXexFile(path)) {
      info.xex = *xex;
      info.read = true;
    }
    return info;
  }

  if (ext == ".iso" || ext == ".zar") {
    info.format = ext == ".iso" ? GameInfo::Format::kDiscImage
                                : GameInfo::Format::kZarchive;
    info.size = ec ? 0 : file_size;
    std::unique_ptr<vfs::Device> device;
    if (ext == ".iso") {
      device =
          std::make_unique<vfs::DiscImageDevice>("\\Device\\GameInfo", path);
    } else {
      device =
          std::make_unique<vfs::DiscZarchiveDevice>("\\Device\\GameInfo", path);
    }
    if (device->Initialize()) {
      if (auto xex = ReadXexOnDevice(*device)) {
        info.xex = *xex;
        info.read = true;
      }
    }
    return info;
  }

  // A package (Arcade, Games on Demand...): its header has the execution
  // info; the region is in its default.xex.
  auto header = std::make_unique<vfs::XContentContainerHeader>();
  {
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(header.get()), sizeof(*header))) {
      return info;
    }
  }
  const vfs::XContentPackageType magic = header->content_header.magic;
  if (magic != vfs::XContentPackageType::kCon &&
      magic != vfs::XContentPackageType::kLive &&
      magic != vfs::XContentPackageType::kPirs) {
    return info;
  }
  const auto& meta = header->content_metadata;
  info.format = GameInfo::Format::kPackage;
  info.content_type = static_cast<uint32_t>(meta.content_type.get());
  info.read = true;
  info.xex.title_id = meta.execution_info.title_id;
  info.xex.media_id = meta.execution_info.media_id;
  info.xex.version = meta.execution_info.version_value;
  info.xex.base_version = meta.execution_info.base_version_value;
  info.xex.disc_number = meta.execution_info.disc_number;
  info.xex.disc_count = meta.execution_info.disc_count;
  info.size = ec ? 0 : file_size;
  fs::path data = path;
  data += ".data";
  if (fs::is_directory(data, ec)) {
    info.size += FolderSize(data);
  }
  if (auto device = vfs::XContentContainerDevice::CreateContentDevice(
          "\\Device\\GameInfo", path)) {
    if (device->Initialize()) {
      if (auto xex = ReadXexOnDevice(*device)) {
        info.xex.region = xex->region;
        if (!info.xex.title_id) {
          info.xex.title_id = xex->title_id;
        }
      }
    }
  }
  return info;
}

}  // namespace app
}  // namespace xe

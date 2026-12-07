/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "third_party/catch/include/catch.hpp"
#include "xenia/app/game_info.h"

namespace xe {
namespace app {
namespace test {

namespace fs = std::filesystem;

namespace {

void Put32(std::vector<uint8_t>& data, size_t at, uint32_t value) {
  data[at] = uint8_t(value >> 24);
  data[at + 1] = uint8_t(value >> 16);
  data[at + 2] = uint8_t(value >> 8);
  data[at + 3] = uint8_t(value);
}

// An XEX2 header: execution info at 0x100, security info at 0x200.
std::vector<uint8_t> XexHeader(uint32_t region, uint32_t image_flags) {
  std::vector<uint8_t> data(0x400, 0);
  data[0] = 'X';
  data[1] = 'E';
  data[2] = 'X';
  data[3] = '2';
  Put32(data, 0x8, 0x400);        // header size
  Put32(data, 0x10, 0x200);       // security info
  Put32(data, 0x14, 2);           // optional headers
  Put32(data, 0x18, 0x00010100);  // some other header first
  Put32(data, 0x1C, 0x12345678);
  Put32(data, 0x20, 0x00040006);  // execution info
  Put32(data, 0x24, 0x100);
  Put32(data, 0x100, 0x2E8C1B6A);  // media ID
  Put32(data, 0x104, 0x20005100);  // version 2.0.5.0... as stored
  Put32(data, 0x108, 0x20000000);
  Put32(data, 0x10C, 0x415608C3);  // title ID
  data[0x112] = 1;                 // disc 1
  data[0x113] = 2;                 // of 2
  Put32(data, 0x200 + 0x10C, image_flags);
  Put32(data, 0x200 + 0x178, region);
  return data;
}

// A title update's patch: a delta patch descriptor at 0x300.
std::vector<uint8_t> XexPatchHeader(uint32_t target_version) {
  std::vector<uint8_t> data = XexHeader(0xFFFFFFFF, 0);
  Put32(data, 0x14, 3);
  Put32(data, 0x28, 0x000005FF);  // delta patch descriptor
  Put32(data, 0x2C, 0x300);
  Put32(data, 0x300, 0x70);            // its size
  Put32(data, 0x304, target_version);  // target version
  Put32(data, 0x308, 0x20005100);      // source version
  return data;
}

}  // namespace

TEST_CASE("a title update's patch gives the version it makes the game",
          "[app][game_info]") {
  auto info = ParseXexHeader(XexPatchHeader(0x20005112));
  REQUIRE(info);
  REQUIRE(info->patch_target_version);
  CHECK(*info->patch_target_version == 0x20005112);
  CHECK_FALSE(ParseXexHeader(XexHeader(0xFF, 0))->patch_target_version);

  const fs::path folder = fs::temp_directory_path() /
                          ("xe_title_update_test_" + std::to_string(getpid()));
  fs::create_directories(folder);
  CHECK_FALSE(ReadTitleUpdateVersion(folder));
  const std::vector<uint8_t> header = XexPatchHeader(0x20005112);
  {
    std::ofstream out(folder / "default.xexp", std::ios::binary);
    out.write(reinterpret_cast<const char*>(header.data()),
              std::streamsize(header.size()));
  }
  const auto version = ReadTitleUpdateVersion(folder);
  REQUIRE(version);
  CHECK(*version == 0x20005112);
  std::error_code ec;
  fs::remove_all(folder, ec);
}

TEST_CASE("an XEX header gives the game's IDs, version, disc and region",
          "[app][game_info]") {
  auto info = ParseXexHeader(XexHeader(0x00FF00FF, 0));
  REQUIRE(info);
  CHECK(info->title_id == 0x415608C3);
  CHECK(info->media_id == 0x2E8C1B6A);
  CHECK(info->version == 0x20005100);
  CHECK(info->base_version == 0x20000000);
  CHECK(info->disc_number == 1);
  CHECK(info->disc_count == 2);
  REQUIRE(info->region);
  CHECK(*info->region == 0x00FF00FF);

  // The region-free image flag wins over the mask.
  info = ParseXexHeader(XexHeader(0x000000FF, 0x20000000));
  REQUIRE(info);
  CHECK(*info->region == 0xFFFFFFFF);

  // Not an XEX2, or cut short.
  CHECK_FALSE(ParseXexHeader(std::vector<uint8_t>(0x400, 0)));
  std::vector<uint8_t> short_header = XexHeader(0xFF, 0);
  short_header.resize(0x110);
  info = ParseXexHeader(short_header);
  CHECK_FALSE(info);
}

TEST_CASE("a game's executable is read from its file", "[app][game_info]") {
  const fs::path folder = fs::temp_directory_path() /
                          ("xe_game_info_test_" + std::to_string(getpid()));
  fs::create_directories(folder);
  const std::vector<uint8_t> header = XexHeader(0x00FF0000, 0);
  {
    std::ofstream out(folder / "default.xex", std::ios::binary);
    out.write(reinterpret_cast<const char*>(header.data()),
              std::streamsize(header.size()));
    out << std::string(0x1000, '\0');
  }
  const GameInfo info = ReadGameInfo(folder / "default.xex");
  CHECK(info.read);
  CHECK(info.format == GameInfo::Format::kExecutable);
  CHECK(info.xex.title_id == 0x415608C3);
  REQUIRE(info.xex.region);
  CHECK(*info.xex.region == 0x00FF0000);
  CHECK_FALSE(ReadGameInfo(folder / "missing.iso").read);
  std::error_code ec;
  fs::remove_all(folder, ec);
}

}  // namespace test
}  // namespace app
}  // namespace xe

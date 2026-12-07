/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <unistd.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "third_party/catch/include/catch.hpp"
#include "xenia/app/installed_content.h"

namespace xe {
namespace app {
namespace test {

namespace fs = std::filesystem;

namespace {

// A fresh content folder and info folder per test case, removed afterwards.
struct Scratch {
  fs::path root;
  fs::path content;
  fs::path info;
  Scratch() {
    static int counter = 0;
    root = fs::temp_directory_path() /
           ("xe_installed_content_test_" + std::to_string(getpid()) + "_" +
            std::to_string(counter++));
    fs::remove_all(root);
    content = root / "content";
    info = root / "info";
    fs::create_directories(content);
  }
  ~Scratch() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

void WriteFile(const fs::path& path, size_t size) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << std::string(size, 'x');
}

// A package folder with one file, and its header naming it `name`, with
// `license` after it as Install Content writes it (host order), or without
// one as a game's header is.
void AddPackage(const fs::path& content, const std::string& xuid,
                const std::string& title, const std::string& type,
                const std::string& file, const std::u16string& name,
                size_t size, std::optional<uint32_t> license = 0) {
  WriteFile(content / xuid / title / type / file / "data.bin", size);
  std::vector<uint8_t> header(0x148, 0);
  for (size_t i = 0; i < name.size(); ++i) {
    header[0x8 + i * 2] = uint8_t(name[i] >> 8);
    header[0x8 + i * 2 + 1] = uint8_t(name[i]);
  }
  if (license) {
    const uint32_t mask = *license;
    const auto* bytes = reinterpret_cast<const uint8_t*>(&mask);
    header.insert(header.end(), bytes, bytes + sizeof(mask));
  }
  const fs::path header_path =
      content / xuid / title / "Headers" / type / (file + ".header");
  fs::create_directories(header_path.parent_path());
  std::ofstream out(header_path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(header.data()), header.size());
}

}  // namespace

TEST_CASE("installed packages are listed with their header's name",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "0D8F96E8C6B3D7E4", u"Revolution Map Pack", 1000);
  AddPackage(scratch.content, "0000000000000000", "415608C3", "000B0000",
             "TU_16L61V6_0000014000000.00000.00", u"Title Update", 50);
  auto list = ListInstalledContent(scratch.content, scratch.info);
  REQUIRE(list.size() == 2);
  std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
    return a.content_type < b.content_type;
  });
  CHECK(list[0].display_name == "Revolution Map Pack");
  CHECK(list[0].title_id == 0x415608C3);
  CHECK(list[0].content_type == 0x2);
  CHECK(list[0].size == 1000);
  CHECK(list[0].file_count == 1);
  CHECK(list[0].key() == "0000000000000000/415608C3/00000002/0D8F96E8C6B3D7E4");
  CHECK(list[1].content_type == 0xB0000);
  CHECK(list[1].thumbnail.empty());
}

TEST_CASE("a package's license mask is read from its header",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "FULL", u"Full", 10, 0x508);
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002", "ALL",
             u"All", 10, 0xFFFFFFFF);
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "NONE", u"None", 10, std::nullopt);
  auto list = ListInstalledContent(scratch.content, scratch.info);
  REQUIRE(list.size() == 3);
  std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
    return a.file_name < b.file_name;
  });
  REQUIRE(list[0].file_name == "ALL");
  CHECK(list[0].license_mask == 0xFFFFFFFFu);
  REQUIRE(list[1].file_name == "FULL");
  CHECK(list[1].license_mask == 0x508u);
  CHECK(list[1].display_name == "Full");
  REQUIRE(list[2].file_name == "NONE");
  CHECK_FALSE(list[2].license_mask.has_value());
  CHECK(list[2].display_name == "None");
}

TEST_CASE("a game's packages are counted, and its title update found",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "MAPS", u"Maps", 10);
  AddPackage(scratch.content, "E030000012345678", "415608C3", "00000002",
             "MINE", u"Mine", 10);
  AddPackage(scratch.content, "0000000000000000", "415608C3", "000B0000",
             "TU_18", u"Title Update 18", 10);
  AddPackage(scratch.content, "E030000012345678", "415608C3", "00000001",
             "save", u"Save", 10);
  AddPackage(scratch.content, "0000000000000000", "4D5307E6", "00000002",
             "OTHER", u"Other game", 10);
  CHECK(CountInstalledContent(scratch.content, 0x415608C3) == 3);
  CHECK(CountInstalledContent(scratch.content, 0x4D5307E6) == 1);
  CHECK(CountInstalledContent(scratch.content, 0x12345678) == 0);
  CHECK(FindTitleUpdate(scratch.content, 0x415608C3) ==
        scratch.content / "0000000000000000" / "415608C3" / "000B0000" /
            "TU_18");
  CHECK(FindTitleUpdate(scratch.content, 0x4D5307E6).empty());
}

TEST_CASE("saves, profiles and the dashboard's content are left out",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "E030000012345678", "415608C3", "00000001",
             "save", u"Save", 10);
  AddPackage(scratch.content, "E030000012345678", "FFFE07D1", "00010000",
             "E030000012345678", u"Profile", 10);
  AddPackage(scratch.content, "0000000000000000", "FFFE07D1", "00020000",
             "pictures", u"Pictures", 10);
  // Not content folders at all.
  WriteFile(scratch.content / "notes" / "x.txt", 1);
  WriteFile(scratch.content / "0000000000000000" / "415608C3" / "Headers" /
                "00000002" / "stray.header",
            1);
  CHECK(ListInstalledContent(scratch.content, scratch.info).empty());
}

TEST_CASE("what macXenos kept about a package it installed is read",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "PACK", u"Pack", 10);
  const fs::path info =
      scratch.info / "0000000000000000" / "415608C3" / "00000002" / "PACK";
  fs::create_directories(info.parent_path());
  {
    std::ofstream out(fs::path(info.string() + ".toml"));
    out << "title_name = \"Example Game\"\n"
           "description = \"Four maps.\\nAnd more.\"\n"
           "publisher = \"Activision\"\n";
  }
  WriteFile(fs::path(info.string() + ".png"), 4);
  const auto list = ListInstalledContent(scratch.content, scratch.info);
  REQUIRE(list.size() == 1);
  CHECK(list[0].title_name == "Example Game");
  CHECK(list[0].description == "Four maps.\nAnd more.");
  CHECK(list[0].publisher == "Activision");
  CHECK(list[0].thumbnail == fs::path(info.string() + ".png"));
}

TEST_CASE("a package is found by its key and deleted with its header",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "PACK", u"Pack", 10);
  AddPackage(scratch.content, "0000000000000000", "415608C3", "00000002",
             "OTHER", u"Other", 10);
  const std::string key = "0000000000000000/415608C3/00000002/PACK";
  const auto found = FindInstalledContent(scratch.content, scratch.info, key);
  REQUIRE(found);
  CHECK(found->display_name == "Pack");
  REQUIRE(DeleteInstalledContent(scratch.content, scratch.info, *found));
  const fs::path title = scratch.content / "0000000000000000" / "415608C3";
  CHECK_FALSE(fs::exists(title / "00000002" / "PACK"));
  CHECK_FALSE(fs::exists(title / "Headers" / "00000002" / "PACK.header"));
  CHECK(fs::exists(title / "00000002" / "OTHER"));
  CHECK_FALSE(FindInstalledContent(scratch.content, scratch.info, key));
}

TEST_CASE("keys outside the listed content are refused",
          "[app][installed_content]") {
  Scratch scratch;
  AddPackage(scratch.content, "E030000012345678", "415608C3", "00000001",
             "save", u"Save", 10);
  for (const char* key :
       {"E030000012345678/415608C3/00000001/save",
        "0000000000000000/415608C3/00000002/..",
        "0000000000000000/415608C3/00000002/../../x",
        "../415608C3/00000002/PACK", "0000000000000000/FFFE07D1/00020000/x",
        "0000000000000000/415608C3/00000002",
        "0000000000000000/415608C3/Headers/PACK"}) {
    CHECK_FALSE(FindInstalledContent(scratch.content, scratch.info, key));
  }
  InstalledContent save;
  save.xuid = 0xE030000012345678;
  save.title_id = 0x415608C3;
  save.content_type = 1;
  save.file_name = "save";
  CHECK_FALSE(DeleteInstalledContent(scratch.content, scratch.info, save));
  CHECK(fs::exists(scratch.content / "E030000012345678" / "415608C3" /
                   "00000001" / "save"));
}

}  // namespace test
}  // namespace app
}  // namespace xe

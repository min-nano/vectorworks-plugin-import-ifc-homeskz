//
//	CoreFilePathTests.cpp
//
//	UTF-8 のパス文字列の変換（src/core/FilePath.h）の単体テスト。
//
//	**このテストは Linux の CI でしか走らない**（test.yml）。Linux は元から UTF-8 なので、
//	Windows で ANSI コードページに解釈される不具合そのものはここでは再現しない。確かめるのは
//	「変換で文字が変わらないこと」と「非 ASCII の名前のフィクスチャを、この変換を通して
//	開けること」で、Windows での実際の挙動は実機（CLI の `ifc_summary`）で確かめる。
//

#include "Fixtures.h"
#include "TestFramework.h"
#include "core/FilePath.h"
#include "parse/Loader.h"

#include <fstream>
#include <string>

using HomeskzIfcImport::core::utf8Path;

TEST(utf8_path_keeps_non_ascii_characters)
{
	const std::string name = "伏図次郎【2階】.ifc";
	const std::u8string back = utf8Path(name).u8string();
	CHECK_EQ(std::string(back.begin(), back.end()), name);
}

TEST(utf8_path_opens_fixture_with_japanese_name)
{
	const std::string path = HomeskzIfcTests::fixturePath("伏図次郎【2階】.ifc");
	const std::ifstream in(utf8Path(path), std::ios::binary);
	CHECK(static_cast<bool>(in));

	bool loaded = false;
	HomeskzIfcImport::parse::loadIfc(path, &loaded);
	CHECK(loaded);
}

TEST_MAIN();

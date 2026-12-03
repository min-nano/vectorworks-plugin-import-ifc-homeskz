//
//	CoreImportSettingsTests.cpp
//
//	JSON で渡された取り込み設定の当て方（src/core/ImportSettings の applyImportSettings）の
//	単体テスト。VectorWorks SDK を一切 include せず、無 SDK のテストハーネスで実行する
//	（CLAUDE.md「テスト方針」）。
//
//	検証項目: settings の各項目が当たること・書かれていない項目は既定のままであること・
//	読めない settings を理由付きで断ること。
//

#include "TestFramework.h"

#include "core/ImportOptions.h"
#include "core/ImportSettings.h"
#include "core/Json.h"

#include <cmath>
#include <cstddef>
#include <string>

using HomeskzIfcImport::core::applyImportSettings;
using HomeskzIfcImport::core::ImportOptions;
using HomeskzIfcImport::core::Json;
using HomeskzIfcImport::core::PlanLevelKey;
using HomeskzIfcImport::core::SymbolRole;

namespace
{
	Json settingsFrom(const std::string& text)
	{
		Json value;
		std::string error;
		if (!Json::parse(text, value, error))
			return Json::null();
		return value;
	}
} // namespace

// ---------------------------------------------------------------------------
// 既定（図面から組んだもの）に、書かれた項目だけを上書きする。

TEST(import_settings_absent_leaves_the_defaults)
{
	ImportOptions options;
	options.setTitleBlockStyle("図面枠 A3");
	std::string error;
	CHECK(applyImportSettings(Json::null(), options, error));
	CHECK_EQ(options.titleBlockStyle(), std::string("図面枠 A3"));
	CHECK(applyImportSettings(Json::object(), options, error));
	CHECK_EQ(options.titleBlockStyle(), std::string("図面枠 A3"));
}

TEST(import_settings_override_every_item_of_the_dialog)
{
	ImportOptions options;
	options.setTitleBlockStyle("図面枠 A3");
	std::string error;
	CHECK(applyImportSettings(settingsFrom(R"js({"symbols":{"床束":"床束（特注）","火打":false,)js"
										   R"js("仕口":true,"継手":""},)js"
										   R"js("title_block":"","dimension":"構造図 寸法",)js"
										   R"js("merge_levels":["1:3531","2:6374"],)js"
										   R"js("skip_sections":["X1","1(2)"],)js"
										   R"js("rafter":{"width":60.5,"height":105}})js"),
							  options, error));
	CHECK_EQ(error, std::string());
	// 文字列はそのシンボルで取り込む・false と空文字列は取り込まない・true は既定のまま取り込む。
	CHECK_EQ(options.symbol(SymbolRole::FloorPost), std::string("床束（特注）"));
	CHECK(options.isEnabled(SymbolRole::FloorPost));
	CHECK(!options.isEnabled(SymbolRole::FireBrace));
	CHECK(options.isEnabled(SymbolRole::Joint));
	CHECK_EQ(options.symbol(SymbolRole::Joint), std::string("仕口"));
	CHECK(!options.isEnabled(SymbolRole::Splice));
	// 空文字列は「置かない／入れない」。
	CHECK(!options.hasTitleBlock());
	CHECK_EQ(options.dimensionStandard(), std::string("構造図 寸法"));
	CHECK(options.mergesWithPrevious(PlanLevelKey{1, 3531}));
	CHECK(options.mergesWithPrevious(PlanLevelKey{2, 6374}));
	CHECK_EQ(options.mergedPlanLevels.size(), std::size_t(2));
	CHECK(options.isSectionSkipped("X1"));
	CHECK(options.isSectionSkipped("1(2)"));
	CHECK(std::abs(options.rafterWidth - 60.5) < 1e-9);
	CHECK(std::abs(options.rafterHeight - 105.0) < 1e-9);
}

TEST(import_settings_rafter_keeps_the_side_that_is_not_given)
{
	ImportOptions options;
	std::string error;
	CHECK(applyImportSettings(settingsFrom(R"js({"rafter":{"height":90}})js"), options, error));
	CHECK(std::abs(options.rafterWidth - 45.0) < 1e-9);
	CHECK(std::abs(options.rafterHeight - 90.0) < 1e-9);
}

TEST(import_settings_refuse_what_they_cannot_read)
{
	// **頼んだ条件と違う条件で黙って走らせない**——知らない項目・型の違う値・範囲外の値は
	// 理由を付けて断る。
	for (const char* text : {
			 R"js([])js",
			 R"js({"symbol":{}})js",
			 R"js({"symbols":{"存在しない役割":"x"}})js",
			 R"js({"symbols":{"床束":1}})js",
			 R"js({"symbols":[]})js",
			 R"js({"title_block":false})js",
			 R"js({"dimension":null})js",
			 R"js({"merge_levels":["1"]})js",
			 R"js({"merge_levels":["x:1"]})js",
			 R"js({"merge_levels":"1:3531"})js",
			 R"js({"skip_sections":[1]})js",
			 R"js({"rafter":{"width":0}})js",
			 R"js({"rafter":{"width":"45"}})js",
			 R"js({"rafter":{"depth":45}})js",
		 })
	{
		const Json settings = settingsFrom(text);
		CHECK(!settings.isNull()); // テキスト自体は JSON として読める
		ImportOptions options;
		std::string error;
		CHECK(!applyImportSettings(settings, options, error));
		CHECK(!error.empty());
	}
}

TEST_MAIN();

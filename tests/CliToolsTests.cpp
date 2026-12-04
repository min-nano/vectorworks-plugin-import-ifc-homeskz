//
//	CliToolsTests.cpp
//
//	CLI（vw2026）へ公開するツール（src/CliRoutines.h・src/parse/CliTools）の単体テスト。
//	無 SDK のテストハーネスで走る。
//
//	  * **殻が登録する表と `resources/cli-tools.json` の記述が一致すること。** cli は呼ぶたびに
//	    登録されたシグネチャと記述を照合し、一致しなければ呼ばない（ツールが常に
//	    `provider_mismatch` で失敗する）。食い違いを実機で初めて知ることにならないよう、ここで
//	    確かめる（docs/dev-notes/design/cli-provider.md）。
//	  * 成否の JSON が規約の形であること・`ifc_summary` の結果・`import_ifc` の引数の検証と結果。
//

#include "Fixtures.h"
#include "TestFramework.h"

#include "CliRoutines.h"
#include "core/Document.h"
#include "core/Json.h"
#include "parse/BuildDocument.h"
#include "parse/CliTools.h"
#include "parse/Summary.h"

#include <cstddef>
#include <fstream>
#include <sstream>
#include <string>

using HomeskzIfcImport::core::Document;
using HomeskzIfcImport::core::DrawCounts;
using HomeskzIfcImport::core::Json;
namespace cli = HomeskzIfcImport::cli;
namespace parse = HomeskzIfcImport::parse;

namespace
{
	Json readJson(const std::string& text)
	{
		Json value;
		std::string error;
		if (!Json::parse(text, value, error))
			return Json::null();
		return value;
	}

	Json readToolsFile()
	{
		std::ifstream in(HOMESKZ_CLI_TOOLS_JSON, std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return readJson(text.str());
	}

	// 成否の JSON の code と reason（成功なら code は空）。
	struct Status
	{
		bool ok = false;
		std::string code;
		std::string error;
		std::string reason;
	};

	Status readStatus(const std::string& text)
	{
		const Json status = readJson(text);
		return Status{status.at("ok").asBool(), status.at("code").asString(),
					  status.at("error").asString(), status.at("detail").at("reason").asString()};
	}

	// cli の規約のルーチンの名前（`[A-Za-z][A-Za-z0-9]*_[A-Za-z0-9_]+`）。
	bool validRoutineName(const std::string& name)
	{
		const std::size_t separator = name.find('_');
		if (separator == std::string::npos || separator == 0 || separator + 1 >= name.size())
			return false;
		auto alpha = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
		auto alnum = [&](char c) { return alpha(c) || (c >= '0' && c <= '9'); };
		if (!alpha(name[0]))
			return false;
		for (std::size_t i = 1; i < separator; ++i)
			if (!alnum(name[i]))
				return false;
		for (std::size_t i = separator + 1; i < name.size(); ++i)
			if (!alnum(name[i]) && name[i] != '_')
				return false;
		return true;
	}

	// 型の値と定数名の対応（殻は値を SDK の定数と static_assert で照合し、記述は定数名で書く）。
	std::string typeNameOf(short type)
	{
		switch (type)
		{
		case cli::kArgLongVar:
			return "kLongVarArgType";
		case cli::kArgString:
			return "kStringArgType";
		case cli::kArgStringVar:
			return "kStringVarArgType";
		default:
			return "";
		}
	}
} // namespace

// ---------------------------------------------------------------------------
// 登録の表と cli-tools.json
// ---------------------------------------------------------------------------

TEST(cli_tools_json_matches_the_registered_routines)
{
	const Json file = readToolsFile();
	CHECK(file.isObject());
	CHECK_EQ(file.at("format").asNumber(), 1.0);
	const Json& tools = file.at("tools");
	CHECK_EQ(tools.items().size(), static_cast<std::size_t>(cli::kRoutineCount));
	if (tools.items().size() != cli::kRoutineCount)
		return;

	for (std::size_t i = 0; i < cli::kRoutineCount; ++i)
	{
		const cli::Routine& routine = cli::kRoutines[i];
		const Json& tool = tools.items()[i];
		CHECK_EQ(tool.at("name").asString(), std::string(routine.tool));
		CHECK_EQ(tool.at("routine").asString(), std::string(routine.routine));
		CHECK(validRoutineName(routine.routine));
		// 戻り値は持たない（成否は出力の status で返す）。殻も fHasReturnValue を false で登録する。
		CHECK(!tool.has("return"));

		const Json& params = tool.at("params");
		const std::size_t count = cli::paramCount(routine);
		CHECK_EQ(params.items().size(), count);
		if (params.items().size() != count)
			continue;
		for (std::size_t p = 0; p < count; ++p)
		{
			const cli::Param& param = routine.params[p];
			const Json& described = params.items()[p];
			CHECK_EQ(described.at("name").asString(), std::string(param.name));
			CHECK_EQ(described.at("type").asString(), std::string(param.typeName));
			CHECK_EQ(typeNameOf(param.type), std::string(param.typeName));
			// 成否はどのツールも最後の出力（殻が本体を確保できないときにも書く欄）。
			const bool isStatus = p == cli::statusIndex(routine);
			CHECK_EQ(described.at("role").asString(), std::string(isStatus ? "status" : ""));
			if (isStatus)
				CHECK_EQ(param.type, cli::kArgStringVar);
		}
	}
	// 種類: 図面に触れないものは read、図面を変えるものは write（cli の規約「提供者の義務」）。
	CHECK_EQ(tools.items()[cli::kIfcSummary].at("kind").asString(), std::string("read"));
	CHECK_EQ(tools.items()[cli::kImportIfc].at("kind").asString(), std::string("write"));
}

// ---------------------------------------------------------------------------
// 成否の JSON
// ---------------------------------------------------------------------------

TEST(cli_status_is_the_json_of_the_convention)
{
	CHECK_EQ(cli::statusOk(), std::string(R"({"ok":true})"));
	CHECK(readStatus(cli::statusOk()).ok);

	// 引用符・逆斜線・改行・制御文字・多バイト文字を含んでも JSON として読める。
	const std::string message = "読めません: \"C:\\a\\b.ifc\"\r\n\t\x01";
	const Status status = readStatus(cli::statusError("invalid_args", message, "ifc_missing"));
	CHECK(!status.ok);
	CHECK_EQ(status.code, std::string("invalid_args"));
	CHECK_EQ(status.error, message);
	CHECK_EQ(status.reason, std::string("ifc_missing"));
}

// ---------------------------------------------------------------------------
// ifc_summary
// ---------------------------------------------------------------------------

TEST(ifc_summary_counts_the_commands_of_each_element)
{
	for (const std::string& name : HomeskzIfcTests::allFixtures())
	{
		const std::string path = HomeskzIfcTests::fixturePath(name);
		const parse::CliSummary result = parse::cliIfcSummary(path);
		CHECK(readStatus(result.status).ok);

		const Json summary = readJson(result.summary);
		const Document document = parse::buildDocument(path);
		CHECK_EQ(static_cast<std::size_t>(summary.at("commands").asNumber()),
				 parse::documentCommandCount(document));
		CHECK(summary.at("entities").asNumber() > 0.0);

		const auto rows = parse::elementRows(document, DrawCounts{});
		const Json& elements = summary.at("elements");
		CHECK_EQ(elements.items().size(), rows.size());
		if (elements.items().size() != rows.size())
			continue;
		for (std::size_t i = 0; i < rows.size(); ++i)
		{
			CHECK_EQ(elements.items()[i].at("label").asString(), rows[i].label);
			CHECK_EQ(elements.items()[i].at("unit").asString(), rows[i].unit);
			CHECK_EQ(static_cast<std::size_t>(elements.items()[i].at("commands").asNumber()),
					 rows[i].commands);
		}
	}
}

TEST(ifc_summary_refuses_what_it_cannot_read)
{
	const Status empty = readStatus(parse::cliIfcSummary("").status);
	CHECK_EQ(empty.code, std::string("invalid_args"));
	CHECK_EQ(empty.reason, std::string("ifc_missing"));

	const parse::CliSummary missing =
		parse::cliIfcSummary(HomeskzIfcTests::fixturePath("存在しない.ifc"));
	CHECK_EQ(readStatus(missing.status).reason, std::string("ifc_missing"));
	CHECK(missing.summary.empty());

	// IFC でないファイル（フィクスチャの説明）は読めない IFC として断る。
	const parse::CliSummary notIfc =
		parse::cliIfcSummary(HomeskzIfcTests::fixturePath("README.md"));
	CHECK_EQ(readStatus(notIfc.status).code, std::string("invalid_args"));
	CHECK_EQ(readStatus(notIfc.status).reason, std::string("ifc_unreadable"));
	CHECK(notIfc.summary.empty());
}

// ---------------------------------------------------------------------------
// import_ifc（図面に触れない部分）
// ---------------------------------------------------------------------------

TEST(import_args_are_checked_before_touching_the_drawing)
{
	const std::string ifc = HomeskzIfcTests::fixturePath("minimal_grid.ifc");
	Json settings;
	std::string status;

	// settings の省略（空文字列）と {} は既定のまま。
	CHECK(parse::cliReadImportArgs(ifc, "", settings, status));
	CHECK(settings.isObject());
	CHECK(parse::cliReadImportArgs(ifc, "{}", settings, status));
	CHECK(parse::cliReadImportArgs(ifc, R"({"title_block":""})", settings, status));
	CHECK_EQ(settings.at("title_block").asString("x"), std::string(""));

	CHECK(!parse::cliReadImportArgs(HomeskzIfcTests::fixturePath("存在しない.ifc"), "{}", settings,
									status));
	CHECK_EQ(readStatus(status).reason, std::string("ifc_missing"));

	CHECK(!parse::cliReadImportArgs(ifc, "{", settings, status));
	CHECK_EQ(readStatus(status).code, std::string("invalid_args"));
	CHECK_EQ(readStatus(status).reason, std::string("settings_unreadable"));

	// 読めても当てられない設定（知らない項目・オブジェクトでない）も断る。
	for (const char* text : {R"({"symbol":{}})", "[]", "1"})
	{
		CHECK(!parse::cliReadImportArgs(ifc, text, settings, status));
		CHECK_EQ(readStatus(status).reason, std::string("settings_invalid"));
	}
}

TEST(import_outcome_reports_what_was_drawn)
{
	const std::string path = HomeskzIfcTests::fixturePath(HomeskzIfcTests::allFixtures().front());
	const Document document = parse::buildDocument(path);

	// 例外で中断した。
	const parse::CliImportOutcome failed =
		parse::cliImportOutcome(document, DrawCounts{}, true, "壊れた");
	CHECK_EQ(readStatus(failed.status).code, std::string("internal"));
	CHECK_EQ(readStatus(failed.status).reason, std::string("import_failed"));
	CHECK_EQ(readStatus(failed.status).error, std::string("壊れた"));

	// 命令セットの検証で不合格（valid=false）。何も描画していない。
	const parse::CliImportOutcome invalid =
		parse::cliImportOutcome(document, DrawCounts{}, false, "");
	CHECK_EQ(readStatus(invalid.status).reason, std::string("invalid_document"));
	CHECK_EQ(invalid.drawn, 0);

	// 描画しきれなくても成功とし、描画できた数を返す（内訳は診断ログ）。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;
	const parse::CliImportOutcome drawn = parse::cliImportOutcome(document, counts, false, "");
	CHECK(readStatus(drawn.status).ok);
	CHECK_EQ(drawn.drawn, static_cast<int>(parse::importOutcome(document, counts).placed));
	CHECK(drawn.drawn >= 5);
}

TEST_MAIN();

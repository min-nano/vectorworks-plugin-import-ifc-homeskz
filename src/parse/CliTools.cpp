//
//	parse/CliTools.cpp
//
//	CLI へ公開するツールの、SDK に依存しない部分の実装（意図は parse/CliTools.h 参照）。
//

#include "parse/CliTools.h"

#include "CliRoutines.h"
#include "core/ImportOptions.h"
#include "core/ImportSettings.h"
#include "parse/BuildDocument.h"
#include "parse/Summary.h"

#include <cstddef>
#include <exception>
#include <fstream>
#include <limits>
#include <string>
#include <utility>

namespace HomeskzIfcImport::parse
{
	namespace
	{
		// ifc の引数を確かめる。**開いて読めるか**で判定する（存在の確認だけでは、読めない
		// ファイルを後段の解析が「空の IFC」として扱ってしまう）。
		bool checkIfcPath(const std::string& ifcPath, std::string& status)
		{
			if (ifcPath.empty())
			{
				status = cli::statusError("invalid_args",
										  "ifc に IFC ファイルの絶対パスを指定してください",
										  "ifc_missing");
				return false;
			}
			const std::ifstream in(ifcPath, std::ios::binary);
			if (!in)
			{
				status = cli::statusError("invalid_args", "IFC ファイルを開けません: " + ifcPath,
										  "ifc_missing");
				return false;
			}
			return true;
		}

		long long toLong(std::size_t n)
		{
			return static_cast<long long>(n);
		}
	} // namespace

	CliSummary cliIfcSummary(const std::string& ifcPath)
	{
		CliSummary result;
		try
		{
			if (!checkIfcPath(ifcPath, result.status))
				return result;

			// 読めたか（とエンティティの総数）は生の Model から判定する。buildDocument は
			// 読めないファイルも空の命令セットとして返すので、そちらからは区別できない。
			const IfcSummary model = summarizeIfc(ifcPath);
			if (!model.loaded || model.entityCount == 0)
			{
				result.status = cli::statusError("invalid_args", "IFC として読めません: " + ifcPath,
												 "ifc_unreadable");
				return result;
			}

			// 解析は取り込みと同じ既定の設定で行う（命令数は設定で変わりうる。図面に触れない
			// ツールなので、図面から組む既定は使えない）。
			const core::Document document = buildDocument(ifcPath);
			std::size_t total = 0;
			core::Json elements = core::Json::array();
			for (const ElementRow& row : elementRows(document, core::DrawCounts{}))
			{
				core::Json element = core::Json::object();
				element.set("label", core::Json::string(row.label));
				element.set("unit", core::Json::string(row.unit));
				element.set("commands", core::Json::integer(toLong(row.commands)));
				elements.push(std::move(element));
				total += row.commands;
			}
			core::Json summary = core::Json::object();
			summary.set("entities", core::Json::integer(toLong(model.entityCount)));
			summary.set("commands", core::Json::integer(toLong(total)));
			summary.set("elements", std::move(elements));
			result.summary = summary.dump();
			result.status = cli::statusOk();
		}
		catch (const std::exception& error)
		{
			result.summary.clear();
			result.status = cli::statusError(
				"internal", std::string("IFC の解析が例外で中断しました: ") + error.what(),
				"exception");
		}
		catch (...)
		{
			result.summary.clear();
			result.status =
				cli::statusError("internal", "IFC の解析が例外で中断しました", "exception");
		}
		return result;
	}

	bool cliReadImportArgs(const std::string& ifcPath, const std::string& settingsText,
						   core::Json& settings, std::string& status)
	{
		if (!checkIfcPath(ifcPath, status))
			return false;

		core::Json parsed = core::Json::object();
		if (!settingsText.empty())
		{
			std::string error;
			if (!core::Json::parse(settingsText, parsed, error))
			{
				status = cli::statusError("invalid_args",
										  "settings を JSON として読めません（" + error + "）",
										  "settings_unreadable");
				return false;
			}
		}

		// **図面に触れる前に、空の設定へ当てて読めるかを確かめる**（core/ImportSettings.h。
		// 失敗したときは options が途中まで書き換わっているので、この options は捨てる）。
		core::ImportOptions probe;
		std::string error;
		if (!core::applyImportSettings(parsed, probe, error))
		{
			status = cli::statusError("invalid_args", error, "settings_invalid");
			return false;
		}
		settings = std::move(parsed);
		return true;
	}

	CliImportOutcome cliImportOutcome(const core::Document& document,
									  const core::DrawCounts& counts, bool failed,
									  const std::string& failure)
	{
		CliImportOutcome result;
		if (failed)
		{
			result.status = cli::statusError(
				"internal", failure.empty() ? std::string("取り込みが例外で中断しました") : failure,
				"import_failed");
			return result;
		}

		const ImportOutcome outcome = importOutcome(document, counts);
		// 出力の欄は 32 ビットの整数（kLongVarArgType）なので、超える数は上限に留める。
		constexpr auto kMaxDrawn = static_cast<std::size_t>(std::numeric_limits<int>::max());
		result.drawn = static_cast<int>(outcome.placed < kMaxDrawn ? outcome.placed : kMaxDrawn);
		if (outcome.status == ImportStatus::Invalid)
		{
			result.status = cli::statusError(
				"internal",
				"命令セットの検証で不合格になったため、何も描画していません（理由は診断ログ）",
				"invalid_document");
			return result;
		}
		result.status = cli::statusOk();
		return result;
	}
} // namespace HomeskzIfcImport::parse

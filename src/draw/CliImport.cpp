//
//	draw/CliImport.cpp
//
//	CLI（vw2026）の `import_ifc` の実装（意図は draw/CliImport.h 参照）。
//

#include "PluginPrefix.h"
#include "BuildConfig.h"
#include "draw/CliImport.h"

#include "CliRoutines.h"
#include "core/ImportOptions.h"
#include "core/ImportSettings.h"
#include "core/Json.h"
#include "core/Progress.h"
#include "core/Trace.h"
#include "parse/CliTools.h"
#include "draw/ImportRun.h"
#include "draw/SettingsDialog.h"

#include <exception>
#include <string>

namespace HomeskzIfcImport::draw
{
	namespace
	{
		// 図面が 1 つでも開いているか。**`GetOpenFilesList` の件数で判定する**（閉じた図面が
		// VW の中に残っていると `GetActiveDocument` は真を返し続けることがある。SDK リファレンス
		// [Findings「Documents」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Documents.md)）。
		bool HasOpenDocument()
		{
			VectorWorks::TVWArray_OpenFileInformation list;
			gSDK->GetOpenFilesList(list);
			return list.GetSize() > 0;
		}

		CliImportResult Run(const std::string& ifc, const std::string& settingsText)
		{
			CliImportResult result;

			// 1. 図面に触れる前に引数を確かめる（parse/CliTools。読めなければ invalid_args）。
			core::Json settings;
			if (!parse::cliReadImportArgs(ifc, settingsText, settings, result.status))
				return result;

			// 2. 取り込む先の図面。CLI は前面の図面へ取り込む（図面を開く・作るのは呼び出し元の
			//    責任で、cli の予約ツールで行える）。
			if (!HasOpenDocument())
			{
				result.status = cli::statusError(
					"internal", "図面が開いていません（取り込む先の図面を開いてください）",
					"no_document");
				return result;
			}

			// 3. 設定。既定は前面の図面から組み（ダイアログが初めて開くときの初期値と同じ）、
			//    その上に settings を当てる。図面から集められなければ ImportOptions の既定で
			//    続ける（本番のコマンドが設定ダイアログを出せなかったときと同じ扱い）。
			core::ImportOptions options;
			std::string presetNote;
			const bool preset = presetImportSettings(options, &presetNote);
			std::string error;
			if (!core::applyImportSettings(settings, options, error))
			{
				result.status = cli::statusError("invalid_args", error, "settings_invalid");
				return result;
			}
			std::string settingsNote =
				"CLI の import_ifc（ダイアログなし。前面の図面から組んだ既定に "
				"settings を当てた）";
			if (!preset)
				settingsNote += " / " + presetNote + "。既定の対応で取り込みます";

			// 4. 取り込む。進捗ダイアログも開かない（draw/ImportRun.h）。例外は runImportRound の
			//    中で受け止められ、failed で返る。
			core::NullProgressReporter progress;
			const ImportRound round =
				runImportRound(ifc, options, /*settingsShown*/ true, settingsNote,
							   "入口: CLI（vw2026）の import_ifc（settings: " +
								   (settingsText.empty() ? std::string("{}") : settingsText) + "）",
							   progress);

			const parse::CliImportOutcome outcome =
				parse::cliImportOutcome(round.document, round.counts, round.failed, round.body);
			result.drawn = outcome.drawn;
			result.status = outcome.status;
			result.log = core::trace::path();
			return result;
		}
	} // namespace

	CliImportResult runCliImport(const std::string& ifc, const std::string& settings)
	{
		try
		{
			return Run(ifc, settings);
		}
		catch (const std::exception& error)
		{
			CliImportResult failed;
			failed.status = cli::statusError(
				"internal", std::string("取り込みが例外で中断しました: ") + error.what(),
				"exception");
			return failed;
		}
		catch (...)
		{
			CliImportResult failed;
			failed.status =
				cli::statusError("internal", "取り込みが例外で中断しました", "exception");
			return failed;
		}
	}
} // namespace HomeskzIfcImport::draw

//
//	parse/CliTools.h
//
//	**CLI（vw2026）へ公開するツールの、SDK に依存しない部分。** `ifc_summary` の実装の全体と、
//	`import_ifc` の引数の検証・結果の組み立てを持つ（図面への取り込みそのものは
//	draw/CliImport）。設計は docs/dev-notes/design/cli-provider.md、ツールの表と成否の JSON は
//	src/CliRoutines.h。
//
//	【SDK 非依存】parse/ は VectorWorks SDK を include しない。無 SDK で単体テストできる
//	（tests/CliToolsTests.cpp）。
//
//	【読めない入力は値で返す】ファイルが無い・IFC として読めない・settings が読めない場合は
//	成否の JSON で返す。想定外の例外（メモリ不足など）は投げうる。成否の JSON への変換は
//	本体の境界（payload/PayloadMain.cpp）が行う（境界で 1 度だけ捕捉する）。
//

#pragma once

#include "core/Document.h"
#include "core/Json.h"

#include <string>

namespace HomeskzIfcImport::parse
{
	// `ifc_summary` の結果。summary は解析の結果の JSON（失敗したときは空）、status は成否の
	// JSON（CliRoutines.h の statusOk / statusError）。
	struct CliSummary
	{
		std::string summary;
		std::string status;
	};

	// IFC を解析して要素ごとの命令数を返す（図面に触れない）。summary の形は
	//   {"entities":<エンティティの総数>,"commands":<命令の総数>,
	//    "elements":[{"label":"横架材","unit":"本","commands":<数>},…]}
	// で、elements は parse/Summary の kElements の順（命令が 0 の要素も並べる。形を入力に
	// よって変えない）。ファイルが無い・IFC として読めない場合は `invalid_args`。
	CliSummary cliIfcSummary(const std::string& ifcPath);

	// `import_ifc` の引数のうち、**図面に触れる前に**確かめられるものを確かめる。ifc が
	// 読めるファイルであること、settings（空文字列は `{}`）が JSON のオブジェクトで、空の
	// 取り込み設定へ当てて読めること（core::applyImportSettings）。読めたら settings に値を入れて
	// true、読めなければ status に `invalid_args` を入れて false。
	bool cliReadImportArgs(const std::string& ifcPath, const std::string& settingsText,
						   core::Json& settings, std::string& status);

	// `import_ifc` の結果。drawn は描画できた数（要素ごとの合計。32 ビットの整数に収める）。
	struct CliImportOutcome
	{
		int drawn = 0;
		std::string status;
	};

	// 取り込み 1 周の結果から成否を決める。failed（例外で中断した）と、命令セットの検証で
	// 不合格になった（何も描画していない）場合は `internal`。描画しきれなかった要素がある場合は
	// 成功とする（内訳と理由は診断ログにあり、呼び出し元は log の出力から読める）。
	CliImportOutcome cliImportOutcome(const core::Document& document,
									  const core::DrawCounts& counts, bool failed,
									  const std::string& failure);
} // namespace HomeskzIfcImport::parse

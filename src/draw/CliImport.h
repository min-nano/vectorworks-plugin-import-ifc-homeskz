//
//	draw/CliImport.h
//
//	**CLI（vw2026）の `import_ifc` の入口。** 前面の図面へ、ダイアログを 1 枚も出さずに IFC を
//	取り込む。設計は docs/dev-notes/design/cli-provider.md。
//
//	本番の取り込みコマンド（draw/ImportCommand）とは別の入口で、両者が共有するのは
//	draw/ImportRun の runImportRound だけ（CLAUDE.md「本番の取り込みコマンドにほかの入口の
//	都合を書かない」）。この入口の都合——ダイアログを出さない・条件を引数の JSON で受け取る・
//	結果を値で返す——はここに閉じる。
//
//	  * 設定の既定は前面の図面から組む（draw::presetImportSettings。ダイアログが初めて開く
//	    ときの初期値と同じで、この起動中に人が選んだ値は使わない）。settings はその上に当てる。
//	  * 進捗ダイアログも開かない（core::NullProgressReporter。draw/ImportRun.h）。
//	  * undo は描画（draw::executeDocument）が draw::ImportUndoScope で 1 つにまとめて閉じる。
//
//	【SDK 依存】図面の有無を SDK で確かめ、描画は SDK で行う。引数の検証と結果の組み立ては
//	SDK に依存しない parse/CliTools に置き、無 SDK でテストする。
//

#pragma once

#include <string>

namespace HomeskzIfcImport::draw
{
	struct CliImportResult
	{
		int drawn = 0;		// 描画できた数（要素ごとの合計）
		std::string log;	// 診断ログのパス（書けなかったときは空）
		std::string status; // 成否の JSON（src/CliRoutines.h）
	};

	// ifc を前面の図面へ取り込む。settings は取り込み設定の上書きの JSON（空文字列は `{}`）。
	// **例外を投げない**（読めない引数・図面が無い・取り込みの失敗はすべて status で返す）。
	CliImportResult runCliImport(const std::string& ifc, const std::string& settings);
} // namespace HomeskzIfcImport::draw

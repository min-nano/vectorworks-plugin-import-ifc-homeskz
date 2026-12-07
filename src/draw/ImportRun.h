//
//	draw/ImportRun.h
//
//	**取り込み 1 周ぶんの部品**（ファイル選択・ビルドの素性・解析＋描画＋集計）。
//	**取り込みの入口どうしが、ここだけを共有する。** いまの入口は本番の取り込みコマンドと
//	CLI の `import_ifc`（docs/dev-notes/design/cli-provider.md）の 2 つ:
//
//	    draw/ImportCommand … 本番。ファイル選択 → 設定 → runImportRound → 結果ダイアログ
//	    draw/CliImport     … 渡された条件 → runImportRound → 結果を値で返す（ダイアログなし）
//
//	**どの入口も同じ runImportRound を通る**ので、入口ごとの都合は入口の側に閉じ、本番の
//	経路にほかの入口の分岐を入れない（M25〜M44 は MCP の実機テストがもう 1 つの入口だった。
//	M45 で廃止）。
//
//	【注意: 表示するダイアログ】`runImportRound` は**進捗ダイアログだけ**を出す（数百回の
//	SDK 呼び出しで固まって見えないため。draw/ProgressDialog.h）。ファイル選択
//	（`chooseIfcFile`）と設定・結果のダイアログは呼び出し側が持つ——**ダイアログを 1 枚も
//	出さずに実行できる**ことが、この分け方の要件である。
//
//	【なぜ分けたか】M23〜M24 では往復（実機フィードバック）の都合が本番の取り込み
//	コマンドの中へ入り込んでいた——記憶を読んでファイル選択を省く分岐、「次は更新を
//	尋ねずに入れてよいか」を意味する戻り値、投稿できたら結果ダイアログを出さない分岐。
//	`#ifdef VW_DEV_BUILD` の外にあるので**安定版にもそのまま入っており**、本番の経路に
//	バグを混ぜる余地になっていた。そこで**描画結果を作るところだけ**をここへ分離した
//	（M25。docs/DEV-NOTES.md）。
//
#pragma once

#include "core/Document.h"
#include "core/ImportOptions.h"
#include "core/Progress.h"
#include "parse/Summary.h"

#include <string>

namespace HomeskzIfcImport::draw
{
	// 取り込み 1 周ぶんの結果。**完了ダイアログの本文だけでは足りない**——ダイアログを
	// 出さない入口は命令セットと描画結果そのものを参照して内訳を組み立てるので、それらを
	// ここで返す。
	struct ImportRound
	{
		std::string body;			  // 完了ダイアログの短い本文
		core::Document document;	  // 命令セット
		core::DrawCounts counts;	  // 描画結果
		unsigned long long bytes = 0; // 対象ファイルの大きさ
		double seconds = 0.0;		  // 所要
		std::string startedAt;		  // 壁時計（ログの見出しと同じもの）
		bool failed = false;		  // 例外で中断した（body はその説明）
	};

	// ネイティブの「開く」ダイアログで IFC ファイルを 1 つ選ばせる。選ばれたらその絶対
	// パス（UTF-8）を outPath に入れて true。キャンセルや取得失敗は false（呼び出し側は
	// 何も描画せずに終える）。
	bool chooseIfcFile(std::string& outPath);

	// **取り込みの診断ログの在り処**（どの入口でも同じ 1 つ）。
	// HOMESKZ_IFC_TRACE があればそれ、無ければ一時ディレクトリの既定の名前。**決め方は
	// ここ 1 か所**。
	std::string importLogPath();

	// 実行中のビルドの素性（診断ログの見出しに使う）。
	// **ここで組み立てるのは、BuildConfig.h のマクロを参照できるのが SDK 側だけ**だから
	// ——parse/Summary は受け取った文字列を並べるだけで、ビルド種別を知らない。
	parse::BuildInfo currentBuildInfo();

	// **取り込み本体。** 診断ログを開き、解析（Phase 1）→ 描画（Phase 2）を通して結果
	// 一式を返す。例外はここで受け止め、`failed=true` と説明つきの `body` で返る
	// ——**SDK コールバックの外へ例外を漏らさない**（CLAUDE.md「エラーハンドリング」）。
	//
	// prologue は**取り込みの前に何をしたか**を診断ログの見出しの次へ 1 行だけ書き添える
	// もの（空なら何も書かない）。ダイアログを出さない入口が「図面をどう用意したか」を残す
	// ための引数で、本番のコマンドは空を渡す。
	ImportRound runImportRound(const std::string& ifcPath, const core::ImportOptions& options,
							   bool settingsShown, const std::string& settingsNote,
							   const std::string& prologue);

	// 進捗の報告先を呼び出し側が渡す形。上の形は進捗ダイアログ（draw/ProgressDialog）を開いて
	// これを呼ぶ。**ダイアログを 1 枚も出さない入口**（CLI の import_ifc。draw/CliImport）は
	// core::NullProgressReporter を渡す——進捗ダイアログは 1 件ごとにイベントを処理させる
	// （yield）ので、cli の受付処理（OS タイマーの周期処理）の中で開くと、その間に別の要求を
	// 処理しうる。中止も受け付けない（cancelled は常に false）。
	ImportRound runImportRound(const std::string& ifcPath, const core::ImportOptions& options,
							   bool settingsShown, const std::string& settingsNote,
							   const std::string& prologue, core::ProgressReporter& progress);
} // namespace HomeskzIfcImport::draw

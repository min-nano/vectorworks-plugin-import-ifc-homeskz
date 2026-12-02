//
//	core/ImportSettings.h
//
//	**JSON で渡された取り込み設定を、取り込み設定（ImportOptions）へ当てる。** 設定ダイアログを
//	出さずに取り込む入口が、ダイアログで決められるものを外から受け取るための口である。
//
//	【使う側】いまは無い。外部のプラグインから取り込みを呼ぶ入口（CLI の提供者。
//	docs/dev-notes/design/cli-provider.md の `import_ifc` の `settings`）が使う予定で、
//	MCP ブリッジ（M24〜M44）の実機テスト（`vw_run_test` の settings）から引き継いだ。形は
//	当時のまま変えていない（M45）。
//
//	【SDK 非依存】core/ は VectorWorks SDK を include しない。無 SDK で単体テストできる。
//

#pragma once

#include "core/ImportOptions.h"
#include "core/Json.h"

#include <string>

namespace HomeskzIfcImport::core
{
	// -----------------------------------------------------------------------
	// **settings を取り込み設定 options へ当てる。**
	//
	// options には先に既定（開いている図面にあるもので組んだもの。draw::presetImportSettings）を
	// 入れておき、settings に書かれた項目だけを上書きする。書けるのは設定ダイアログで決め
	// られるものすべて:
	//   symbols       … { "<役割の表示名>": "<シンボル名>" | true | false }
	//                   （core::symbolRoleLabel。文字列はそのシンボルで取り込む・空文字列と
	//                   false は取り込まない・true は既定のシンボルのまま取り込む）
	//   title_block   … 図面枠のスタイル名（空＝置かない）
	//   dimension     … 寸法規格の名前（空＝入れない）
	//   merge_levels  … 前のレベルと同じ伏図にまとめる高さ（"<階の番号>:<高さ mm>" の配列。
	//                   core::PlanLevelKey）
	//   skip_sections … 軸組図から除外する通りの図番の配列
	//   rafter        … 垂木の断面 { "width": mm, "height": mm }
	//
	// **知らない項目・型の違う値・範囲外の値は通知せずに読み飛ばさず、false と理由を返す**
	// ——頼んだ条件と違う条件で黙って取り込むと、結果を読む側を誤らせる。settings が null
	// （渡されなかった）なら何もせず true。失敗したとき options は途中まで書き換わっている
	// ことがあるので、呼び出し側は取り込みを始めずに理由を返す（先に空の ImportOptions へ
	// 当てて読めるかを確かめてから、図面に触れる）。
	bool applyImportSettings(const Json& settings, ImportOptions& options, std::string& error);
} // namespace HomeskzIfcImport::core

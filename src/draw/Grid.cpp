//
//	draw/Grid.cpp
//
//	通り芯描画の実装。命令セット（GridCommand）を GridAxis オブジェクトとして配置する。
//
//	手順: 開いたポリライン（BeginPoly/MoveTo/LineTo/EndPoly 相当）を**パス**に、空グループ
//	（BeginGroup/EndGroup）を**プロファイル**に渡して CreateCustomObjectPath('GridAxis',
//	path, profile) で生成し、SetClass ・ Label・ShowBubbleAt='Start Point' を設定して
//	ResetObject で反映する。
//
//	【注意: パスは開いたポリラインで渡す】GridAxis PIO の線の向き・端点・基点バブルの位置は、
//	渡した**パスの頂点**から決まる。座標はセンタリング済みの絶対座標をそのまま頂点にする。
//	頂点を持たない Line で渡すと PIO が端点を取得できず、バブルが挿入点に固定され向きも
//	定まらない。
//
//	【SDK 依存】PluginPrefix.h（VectorWorks SDK）を include するため、この翻訳単位はプラグイン
//	ビルド（SDK あり）でのみコンパイルされ、無 SDK の core/parse ライブラリには入れない
//	（CLAUDE.md「依存の向きは厳守する」）。
//
//	使用する SDK API はすべて ISDK（gSDK）／VWFC の実在シグネチャに合わせている
//	（Vectorworks 2026 SDK の Interfaces/VectorWorks/ISDK.h・VWFC/VWObjects）:
//	  * draw/DrawUtil の PrepareLayer                      … レイヤの取得・作成・アクティブ化
//	  * VWPolygon2DObj({p0,p1}) + SetClosed(false)         … パスとなる開いた 2D ポリライン
//	  * VWGroupObj()                                       … 空のプロファイルグループ
//	  * gSDK->CreateCustomObjectPath(name,path,prof,regen) … パス＋プロファイルから PIO を生成
//	    （draw/DrawUtil の CreatePathCustomObject 経由。版による引数の違いをそこで吸収する）
//	  * gSDK->AddClass(name)->InternalIndex / SetObjectClass … クラス分け
//	  * VWParametricObj(h).SetParamString(name,value)      … PIO パラメータ（Label / 基点バブル）
//	  * gSDK->ResetObject(h)                               … パラメータ変更の反映
//
//	実描画（クラス分け・軸名ラベル・基点バブルの位置と向き）はローカルの VectorWorks で
//	目視確認する（docs/DEV-NOTES.md M1）。GridAxis PIO のパラメータ名や座標単位は
//	VW 実機でのみ最終確認できる。
//

#include "PluginPrefix.h"
#include "draw/Grid.h"
#include "draw/DrawUtil.h"
#include "core/Document.h"
#include "core/Progress.h"

// GridAxis PIO の生成・設定に使う VWFC ラッパー（PluginPrefix の umbrella が取り込む
// VWFC::VWObjects の一部。明示 include で可用性を確実にする）。
#include "VWFC/VWObjects/VWParametricObj.h"
#include "VWFC/VWObjects/VWPolygon2DObj.h"
#include "VWFC/VWObjects/VWGroupObj.h"

#include <cstddef>

namespace HomeskzIfcImport::draw
{
	namespace
	{
		// 通り芯の PIO（Vectorworks 組み込みのグリッド線）のユニバーサル名。
		const char* const kGridAxisPlugin = "GridAxis";

		// 1 本の通り芯を描画する。開いたポリラインをパスに、空グループをプロファイルにして
		// GridAxis PIO を生成し、クラス・軸名ラベル・基点バブルを設定して再計算する。何か
		// 1 つでも配置できたら true。PIO 生成に失敗したらパスのポリライン（絶対座標の直線）を
		// そのままクラス付けしてフォールバックする。
		bool DrawOne(const core::GridCommand& grid)
		{
			// パス: センタリング済み絶対座標の始点→終点を頂点に持つ「開いた」2D ポリライン。
			// PIO はこの頂点から線の向き・端点・基点バブルの位置を決める（冒頭コメント
			// 「パスは開いたポリラインで渡す」）。
			VWPolygon2DObj path(
				{VWPoint2D(grid.start.x, grid.start.y), VWPoint2D(grid.end.x, grid.end.y)});
			path.SetClosed(false); // ポリゴン（閉）でなくポリライン（開）にする
			const MCObjectHandle pathHandle = path.GetThisObject();
			if (pathHandle == nil)
				return false;

			// プロファイル: 空グループ。
			const VWGroupObj profileGroup;

			// **この 2 つは「自分が追加したもの」として undo イベントへ記録する。**
			// CreateCustomObjectPath は両者を undo 記録つきで削除して PIO へ取り込むので、
			// 記録しておかないと**取り消したときにポリラインだけが図面へ復活する**
			// （実機で確認。draw/DrawUtil.h の RecordCreatedObject に経緯）。
			RecordCreatedObject(pathHandle);
			RecordCreatedObject(profileGroup.GetThisObject());

			// パス＋プロファイルから GridAxis のカスタムオブジェクト（PIO）を生成する。
			// 第 4 引数は生成後に再計算するか（true）。'GridAxis' PIO が無い等で失敗（nil）
			// したらパスのポリラインをフォールバックにする。
			MCObjectHandle object = CreatePathCustomObject(TXString(kGridAxisPlugin), pathHandle,
														   profileGroup.GetThisObject(), true);

			if (object != nil)
			{
				// クラス分け（X 通り／Y 通り）。
				SetClassByName(object, grid.drawClass);
				// 軸名ラベルと基点バブルをパラメータで設定する（PIO のユニバーサルパラメータ
				// 名 'Label' / 'ShowBubbleAt' でアクセスする）。設定後に再計算して反映する。
				VWParametricObj pio(object);
				if (!grid.label.empty())
					pio.SetParamString("Label", TXString(grid.label.c_str()));
				pio.SetParamString("ShowBubbleAt", "Start Point");
				gSDK->ResetObject(object);
			}
			else
			{
				// フォールバック: PIO 生成に失敗したら、パスのポリライン（絶対座標の直線）を
				// そのままクラス付けして残す（バブルは無いので位置問題は起きない）。
				SetClassByName(pathHandle, grid.drawClass);
			}
			return true;
		}
	} // namespace

	std::size_t drawGrids(const core::Document& document, core::ProgressReporter& progress)
	{
		if (document.grids.empty())
			return 0;

		// 通り芯はすべて「共通」レイヤ（全命令で同一）。最初の命令のレイヤ名で用意する。
		// 通り芯は**自分でレイヤを作ってよい**要素（ほかは伏図記号のレイヤだけ。draw/ColumnMark。
		// 他はストーリ由来のレイヤに乗る）。
		PrepareLayer(document.grids.front().layer);
		// 1 本目を生成する前に PIO の定義を用意する（理由は DrawUtil の
		// PrepareCustomObjectDefinition。用意しないと、テンプレートにグリッド線の定義が無い文書では
		// 1 本目で「生成」の設定ダイアログが出て取り込みが止まる）。
		PrepareCustomObjectDefinition(kGridAxisPlugin);

		std::size_t drawn = 0;
		for (const core::GridCommand& grid : document.grids)
		{
			if (!AdvanceProgress(progress))
				break;

			if (DrawOne(grid))
				++drawn;
		}
		return drawn;
	}
} // namespace HomeskzIfcImport::draw

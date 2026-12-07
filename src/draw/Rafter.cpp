//
//	draw/Rafter.cpp
//
//	垂木描画の実装。命令セット（RafterCommand）を**構造材ツール（StructuralMember、構造用途
//	＝垂木）**のオブジェクトとして配置する。【SDK 依存】PluginPrefix.h（VectorWorks SDK）を
//	include するため、この翻訳単位はプラグインビルド（SDK あり）でのみコンパイルされ、無 SDK の
//	core/parse ライブラリには入れない（CLAUDE.md「依存の向きは厳守する」）。
//
//	描画手順（横架材・柱と同じ構成。draw/StructuralMember が唯一の実装）:
//	  1. **パス**＝下面中央線の軒先→棟を通る 2 点の曲線。頂点は命令のセンタリング済み
//	     **平面座標だけ**で、**Z は持たない**（高さも勾配も下記のストーリバウンドが与える。
//	     draw/StructuralMember.h 冒頭「パスは 2D で渡す」）。
//	  2. **プロファイル**＝断面の矩形（幅 × せい）を**下辺中央が原点**になるように置いたもの
//	     （断面基準点＝中下と一致させる。draw/StructuralMember.h「断面基準点」）。
//	  3. **PIO の生成から各フィールドの設定までは横架材・柱と共通**（draw/StructuralMember）。
//	     ここが受け持つのは垂木固有の値——軒先まで伸ばしたパス・中下基準の断面矩形・
//	     構造用途（垂木）・配置先レイヤ——だけ。
//	PIO を生成できない場合は平面投影の直線にフォールバックする（1 本の失敗で全体を止めない）。
//
//	【軸組ツール（FramingMember）から構造材ツールへ移した】M6 の垂木は軸組ツールで描画しており、
//	勾配・軒の出・差し込み・仕様ラベルを PIO のパラメータが持っていた。要件により**他の木部材
//	（横架材・柱・小屋束）と同じ構造材ツール**へ揃える。クラス（小屋組-垂木）と配置先レイヤ
//	（"n-垂木"）は変えない。移行にあたって影響するのは次の 2 点で、どちらも命令セットを変えずに
//	描画側で吸収できる性質のものではないので、命令へ高さ基準（startBound / endBound）を追加した:
//	  * **構造材ツールに軒の出・差し込みのパラメータが無い。** 軸組ツールは「挿入点＝支持点」
//	    から軒側へ 差し込み＋軒の出 だけ材を伸ばしていたが、構造材ツールは**パスがそのまま
//	    材の範囲**になる。したがってパスの始端は支持点ではなく**軒先**（core::rafterEaveEnd が
//	    命令から求める純計算）。
//	  * **高さはストーリバウンドが支配する。** 構造材ツールは両端をストーリレベルへバインド
//	    して高さを決め、offset を「レベル Z − オブジェクト Z」で再計算して上書きすることさえ
//	    ある（draw/Column.cpp 冒頭）。軸組ツール時代の「配置行列の絶対 Z」は使えない
//	    ので、垂木レベル（"n-垂木" レイヤのレベル）からの offset を parse が命令に載せる。
//
//	【パスに高さを持たせない】勾配も高さも **SetObjectStoryBound の offset だけ**で表し、パスは
//	平面（Z=0）に置く。構造材ツールの高さバインドは指定した高さ差をパス由来の部材長へ**加算**
//	するため、パスにも傾斜を持たせると二重に適用される（登り梁で実機確認済み。draw/Member.cpp
//	冒頭）。加えて M27 で、**パスの Z はそもそも PIO に参照されていない**と判明した——3D の
//	パスは PIO がバウンドの解決結果から自身で生成するので、絶対 Z を入れる意味も無い
//	（draw/StructuralMember.h 冒頭）。垂木は登り梁と同じ「傾いた線材」なので扱いも同じ。
//
//	【スタイルは当てない】横架材・柱と同じく、プラグインスタイルを関連付けない。描画属性は
//	クラス（小屋組-垂木）に従わせる（draw/StructuralMember.cpp 冒頭「スタイルを使わない」）。
//

#include "PluginPrefix.h"
#include "draw/Rafter.h"
#include "draw/DrawUtil.h"
#include "draw/StructuralMember.h"
#include "draw/Verify.h"
#include "core/Document.h"
#include "core/Progress.h"

// フォールバックの直線は draw/Grid.cpp・draw/Member.cpp と同じ VWPolygon2DObj で描画する。
#include "VWFC/VWObjects/VWPolygon2DObj.h"

#include <cstddef>
#include <string>

namespace HomeskzIfcImport::draw
{
	namespace
	{
		// 垂木 1 本を構造材ツールで描画する。PIO を生成できなければ平面投影の直線でフォールバック
		// する。何か 1 つでも配置できたら true。
		bool DrawOne(const core::RafterCommand& rafter, StructuralFailures& failures)
		{
			// 実際の材端は支持点ではなく軒先（冒頭「軸組ツールから構造材ツールへ移した」）。
			const core::RafterEaveEnd eave = core::rafterEaveEnd(rafter);

			// 断面の矩形は**下辺中央が原点**（断面基準点＝中下と一致させる。パスが下面中央線を
			// 通る）。生成できなければ PIO を生成しない——断面の無い構造材は生成できても実体が
			// 描画されず、「オブジェクトはあるのに画面に出ない」状態になるだけなので、直線の
			// フォールバックの方が有用（draw/DrawUtil 参照）。
			const MCObjectHandle profile = CreateRectangleProfileGroup(
				-rafter.width / 2.0, 0.0, rafter.width / 2.0, rafter.height);

			// パス＝下面中央線の軒先→棟を通る 2 点の曲線（横架材・柱と共通。
			// draw/StructuralMember の CreatePath）。**平面座標だけを渡す**——高さも勾配も
			// ストーリバウンドの offset が決め、構造材 PIO はその解決結果から 3D のパスを
			// 自身で生成する（冒頭「パスに高さを持たせない」／draw/StructuralMember.h 冒頭
			// 「パスは 2D で渡す」）。以前は両端とも軒先の下面 Z を入れていたが、**その Z は
			// PIO に参照されていなかった**（M27）。
			bool pathAppended = false;
			const MCObjectHandle path =
				profile == nil ? nil : CreatePath(eave.point, rafter.end, pathAppended);
			if (path != nil && !pathAppended)
				++failures.path;

			StructuralMemberSpec spec;
			spec.path = path;
			spec.profile = profile;
			// 構造材 ID は仕様ラベル（"45×45@455"）。軸組ツール時代にラベルとして OIP へ
			// 表示していた文字で、断面と間隔がひと目で分かる。
			spec.memberId = rafter.label;
			spec.drawClass = rafter.drawClass;
			spec.structuralUse = core::kStructuralUseRafter;
			spec.width = rafter.width;
			spec.depth = rafter.height;
			spec.axisAlign = StructuralAxisAlign::BottomCentre; // 中下（断面矩形の置き方と一致）
			// 始端＝軒先（支持点の offset から勾配分下げた値）、終端＝棟側。
			spec.startBound = rafter.startBound;
			spec.startBound.offset = eave.offset;
			spec.endBound = rafter.endBound;
			// 【退化の検出】描画結果の長さ＝パスの水平長。**垂木も両端の Z が等しい**（勾配は
			// ストーリバウンドの offset 差が表す。冒頭「パスに高さを持たせない」）ので、
			// 横架材と同じく**PIO が実際に持っているパスの両端の距離**で測る
			// （draw/StructuralMember.h の StructuralExtentKind）。以前はここが OIP の
			// 「スパン」で、**そのパラメータは実機に無い**ため退化の検出も下の自己修復も
			// 一度も動いていなかった（docs/DEV-NOTES.md「柱が長さ 0 で描かれる（M27）」）。
			spec.expectedLength = core::distance(eave.point, rafter.end);
			spec.extentKind = StructuralExtentKind::Horizontal;
			// 【退化していても修復しない】自己修復は撤去した。理由は横架材と同じ（draw/Member。
			// 水平材は M27 の死角に落ちない／差し替えはバウンドの `fOffset` を書き換えるので
			// 階を動かすと長さが変わる）。
			// 【高さの検算】パスから Z を削除した以上、垂木の高さと勾配を決めるのはバウンドの
			// offset 差だけになった。ずれても本数にもスパンにも出ないので、**描画結果の
			// 両端の絶対 Z を読み戻して命令と照合する**（draw/StructuralMember.h の
			// checkElevation）。始端は軒先の下面 Z（支持点より勾配分下がる）、終端は棟側の
			// 下面 Z（core/Document.h の RafterCommand）。**開発ビルドだけ**（draw/Verify.h）。
#if VW_DRAW_VERIFY
			spec.checkElevation = true;
			spec.expectedStartZ = eave.z;
			spec.expectedEndZ = rafter.endElevation;
#endif

			// スタイルは当てない（冒頭「スタイルは当てない」）。
			const StructuralMemberResult result = DrawStructuralMember(spec);
			if (result.object == nil)
			{
				// フォールバック: 平面投影の直線（クラス付き）を残す。
				VWPolygon2DObj line(
					{VWPoint2D(eave.point.x, eave.point.y), VWPoint2D(rafter.end.x, rafter.end.y)});
				line.SetClosed(false);
				const MCObjectHandle lineHandle = line.GetThisObject();
				if (lineHandle == nil)
					return false;
				SetClassByName(lineHandle, rafter.drawClass);
				return true;
			}

			// 失敗の内訳を数え込む（診断。drawRafters が診断へ載せる）。
			failures.record(result);
			return true;
		}
	} // namespace

	std::size_t drawRafters(const core::Document& document, core::ProgressReporter& progress,
							std::string* outDiagnostics)
	{
		if (document.rafters.empty())
			return 0;
		// 1 本目を生成する前に構造材 PIO の定義を用意する（DrawUtil の
		// PrepareCustomObjectDefinition。CreateCustomObjectPath でも「生成」の設定ダイアログが出る）。
		PrepareCustomObjectDefinition(kStructuralMemberPlugin);

		std::size_t drawn = 0;
		StructuralFailures failures;
		for (const core::RafterCommand& rafter : document.rafters)
		{
			if (!AdvanceProgress(progress))
				break;

			// 配置先レイヤ（"n-垂木"）が無い命令はスキップする（規約は ActivateExistingLayer）。
			if (ActivateExistingLayer(rafter.layer) == nil)
				continue;

			if (DrawOne(rafter, failures))
				++drawn;
		}

		// 診断: 実描画はローカルの VectorWorks でしか確認できないので、失敗の内訳を件数で
		// 記録する（文言は draw/StructuralMember。垂木が 1 本も表示されないときに、原因が命令側
		// （解析）か PIO のパラメータ側かを切り分けられる）。
		const std::string note = DescribeStructuralFailures(failures, "材");
		if (outDiagnostics != nullptr && !note.empty())
			*outDiagnostics = "垂木の診断: " + note;

		return drawn;
	}
} // namespace HomeskzIfcImport::draw

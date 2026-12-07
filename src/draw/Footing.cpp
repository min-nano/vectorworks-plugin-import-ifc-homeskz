//
//	draw/Footing.cpp
//
//	基礎描画の実装。命令セットの立上り（WallCommand）を壁オブジェクトへ、底盤
//	（SlabCommand）をスラブオブジェクトへ配置する。
//	【SDK 依存】PluginPrefix.h（VectorWorks SDK）を include するため、この翻訳単位は
//	プラグインビルド（SDK あり）でのみコンパイルされ、無 SDK の core/parse ライブラリには
//	入れない（CLAUDE.md「依存の向きは厳守する」）。
//
//	【立上りの描画手順】
//	  1. CreateWall(始点, 終点, 壁厚) で壁芯から壁を作る。**VectorScript の
//	     DoubLines(壁厚) → Wall(壁芯) という 2 手順は要らない**——ISDK の CreateWall は
//	     壁厚を引数に取る（ci-debug の sdk-grep で確認）。
//	  2. クラス分けと描画属性の by-class 設定。
//	  3. **この壁へ直接**構成層（コンクリート 1 層＝壁厚）とコア構成要素を組む
//	     （下記「スタイルは作らない」）。
//	  4. SetWallOverallHeights で下端・上端をストーリレベルへバインドする。命令の
//	     bottomBound / topBound の storyOffset（0=自階・1=上階）がそのまま story 引数になる。
//	     **構成より後に置く**のは、構成の変更が壁の属性を再生成しても高さが残るようにするため。
//	     **壁だけは汎用の SetObjectStoryBound では高さ基準が確定せず**、デザインレイヤの
//	     「壁の高さ（レイヤ設定）」に従ってしまう（構造材・スラブでは SetObjectStoryBound が
//	     反映されるが、壁は専用関数が要る。SDK リファレンス Findings「Walls」）。
//	  5. ResetObject で反映。
//	壁を作れない場合は壁芯の直線にフォールバックする（1 本の失敗で全体を止めない）。
//
//	【底盤の描画手順】床板（draw/Floor）と同じ作法で、共通部分は draw/DrawUtil にある
//	（SetComponents / SetSlabDatum）。違うのは構成層（コンクリート／砕石）だけ。
//	SetSlabHeight は厚みではなく**基準面の高さ**（絶対 Z）を設定する関数である点に注意。
//	基礎ストーリは GL=0 なので絶対 Z がそのまま渡せる。
//
//	【スタイルは作らない（立上り・底盤とも）】壁・スラブとも**スタイル無し（unstyled）**で
//	描画し、構成層・基準面は**各オブジェクトへ直接**与える（draw/DrawUtil.h「複合オブジェクトの
//	構成」）。**既存の同名スタイルに触れない**という M9 の要件はこれで自明に満たされ、
//	インポートのたびに名前付きリソースが増えることも無くなる。
//
//	構成層の合計＝壁厚なので、立上りの厚みは命令どおりに保たれる（実データの壁厚は 120 / 150
//	/ 300mm と混在するので、厚みの決まった既製スタイルでは合わない）。
//
//	【マテリアルは設定しない】地中梁の可視ソリッドに**マテリアルを設定しない**。見え方は
//	クラス（基礎スラブ）の by-class 属性で決まる。図面に登録済みのリソースを名前で参照する形に
//	すると、その名前が無い文書では警告なく適用されなくなる（構成をコード側から与えるのと同じ
//	方針。上記「スタイルは作らない」）。
//
//	【端部のキャップ（M10・ローカル確認で判明）】**解析側が端ごとに決めた値**（WallCommand の
//	capStart / capEnd）を SetWallCaps でそのまま設定する。設定は 2 回行う: 壁を作った直後
//	（結合が無くても正しく表示されるように）と、**壁結合をすべて実行した後**（JoinWalls が
//	結合した端のキャップを書き換えるため）。
//	VW の壁は端部を閉じる線（キャップ）を**壁ごとに**持ち、明示しなければドキュメントの壁
//	ツール設定に従う。実機では「T 字でぶつかる側の端線が見える」「自由端に閉じ線が無い」の
//	両方が起きた。
//
//	【壁結合の手順（M10）】立上りを描画するときに**命令インデックス → 壁ハンドル**の対応表
//	（ObjectHandles）を作り、壁結合命令の a / b でその 2 本を参照して JoinWalls へ渡す。SDK
//	ハンドルは Document に載せられないので、この対応表が唯一の受け渡し手段になる
//	（CLAUDE.md「所有権」）。ピック点は解析側が算出済みの「残す側」の点をそのまま渡す
//	（交点そのものを渡すと VW が残す／詰める側を決められない。core/Document.h 参照）。
//	結合失敗のダイアログは抑止する（インポート中に手動操作を求めない）。
//
//	【地中梁の描画（M10）】地中梁は**台形断面**なので単一のスラブでは描画できない。底盤に
//	噛み合う台形プリズム（core::ModifierCommand）を **2 回**作って表す:
//	  1. **削り取りモディファイア** … プリズム群を 1 つのグループにまとめ、
//	     SetCustomObjectProfileGroup で通常スラブ（CreateSlab）へ渡すと底盤を**削り取る**。
//	     地中梁の位置で底盤の構成層（コンクリート・砕石）が消え、断面に表示されなくなる。
//	  2. **可視の 3D ソリッド** … 同じプリズムを独立したソリッドとして同じレイヤ・同じ
//	     基礎スラブクラスで置き、削り取った位置を地中梁のコンクリートで埋める。
//	     こちらだけ天端を底盤へ 10mm 呑み込ませ（core::raiseModifierTop）、天端と底盤底面が
//	     面ちょうど接する（coplanar）ことによる断面の境界線を防ぐ。
//	  3. **床付け（捨てコン・砕石）のソリッド** … 地中梁の下に敷く層（M17。
//	     core::BeddingCommand）。同じ押し出しの向きで断面と区間だけが違うので、同じ手順で
//	     作って素材のクラスを付ける（区間は断面原点を押し出し方向へ移動して表す）。呑み込みは
//	     掛けない（接する相手が別素材なので境界線が出てよい）。
//	スラブへ「追加する」噛み合わせ（ModifySlab）は実機で失敗するため使えない——調査の記録は
//	SDK リファレンス Findings「Slabs and Extrudes」。
//
//	★**C++ SDK でも「追加する」噛み合わせはできない（試して確認済み。もう試さないこと）。**
//	ISDK には `ModifySlab(slab, modifier, isClipObject, componentFlags)`（"Adds to or clips
//	from a slab"）があり、`isClipObject = false` が「追加する」にあたる——が、実機（VW 2026）
//	では**「選択が間違っています」のダイアログを出して false を返す**（底盤は直方体のまま
//	・地中梁は独立したプリズムのまま残り、ダイアログは呼んだ回数ぶん出る）。この文言は VW
//	のコマンドが**ドキュメントの選択**を検証したときの定型なので「全解除 →底盤とプリズムだけを
//	選択 → 呼ぶ」も試したが結果は同じで、**VW 側の不具合の可能性が高い**。SDK に他の手段も無い
//	（スラブのモディファイアを扱う API は ModifySlab だけ）。UI では噛み合わせられるので、
//	その結果を解析して同じ構造を組み立てられないかも調べたが、
//	**判別情報（`type=121` の補助オブジェクトと `OPhI` タグのデータオブジェクト）は SDK から
//	作れない**（作れるのはデータオブジェクト＝`type=76` だけで、タグの定義もヘッダに無い）。
//	詳細は SDK リファレンス Findings「Slabs and Extrudes」を参照（M10）。
//
//	実描画（壁の高さ基準・壁の構成層・底盤の天端と構成層・壁結合の詰まり方・
//	地中梁の向きと削り取り）はローカルの VectorWorks で目視確認する方針
//	（docs/DEV-NOTES.md M9 / M10）。
//

#include "PluginPrefix.h"
#include "draw/Footing.h"
#include "draw/DrawUtil.h"
#include "core/Document.h"
#include "core/Geometry.h"
#include "core/Progress.h"

#include "VWFC/VWObjects/VWExtrudeObj.h"
#include "VWFC/VWObjects/VWGroupObj.h"
#include "VWFC/VWObjects/VWPolygon2DObj.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace HomeskzIfcImport::draw
{
	namespace
	{
		// 地中梁の可視ソリッドを底盤へ呑み込ませる量（mm）。地中梁の天端は底盤の底面とちょう
		// ど接する（実データで確認: 天端 = 底盤天端 − 底盤厚）ため、可視ソリッドだけを少し大
		// きくして底盤本体に重ね、断面ビューポートで境界線が不安定に出るのを防ぐ。
		// **削り取りモディファイアは実形状のまま**（ヘッダ冒頭「地中梁の描画」）。
		constexpr double kGroundBeamSlabBite = 10.0;

		// 地中梁のソリッドに立てるオブジェクト変数（SDK 側の名前付き selector を使う）。
		//   ovPlanarObjIsSrceen（1160）… 「2D スクリーンオブジェクトか」。false を立てて
		//          レイヤ平面のワールド 3D として扱わせる（VW 自身のエクスポートで底盤の
		//          モディファイアに false が立つのに合わせる）。削り取り・可視の両方へ。
		//   ovIsStructural（702）… 「断面ビューポートで構造用図形として扱う」（Mark Object as
		//          Structural）。断面で底盤など他の構造用図形と一体にマージ表示させる。
		//          **可視ソリッドと床付けだけ**（底盤を clip するだけのモディファイアには不要）。

		// JoinWalls の showAlerts。結合に失敗してもダイアログを出さない（インポート中に手動操
		// 作を求めない）。
		constexpr Boolean kJoinShowAlerts = false;

		// 地中梁のプリズムを置き直すかを決める許容（mm。CreateModifierPrism の末尾）。
		// 丸め誤差で毎回動かさない程度に大きく、図面で見える差より十分小さい値。
		constexpr double kPlacementTol = 0.5;

		// 壁の端部キャップ（端を閉じる線）を命令どおりに設定する。
		//
		// **既定値はドキュメントの壁ツール設定に従う**ため、明示的に設定しないと「自由端が
		// 開いたまま」「結合した端が閉じたまま」になる（実機で確認）。命令の capStart /
		// capEnd は解析側が交点から決めた値（core/Document.h「端部を閉じるかは解析側が
		// 決める」）。第 4 引数の round は端部を丸めるかで、基礎の立上りは常に角のまま。
		//
		// ★左右（leftCap / rightCap）が壁芯の始点側／終点側のどちらに当たるかは SDK の
		// ヘッダに明記が無いので、**始点＝left・終点＝right** と解釈している。両端の値が
		// 違う立上り（片方だけ自由端）でだけ差が出るので、ローカル確認の項目にしてある
		// （docs/DEV-NOTES.md M10。取り違えていれば入れ替えるだけ）。
		void SetWallCaps(MCObjectHandle object, const core::WallCommand& wall)
		{
			gSDK->SetWallCaps(object, static_cast<Boolean>(wall.capStart),
							  static_cast<Boolean>(wall.capEnd), false);
		}

		// 地中梁（台形プリズム）1 本を押し出しソリッドとして作る。作れなければ nil。
		// **位置はまだ合わせない**——合わせるのは AlignModifierPrism で、そのソリッドへの
		// 設定（クラス・構造用図形）を**すべて済ませた後**に呼ぶ（AlignModifierPrism の doc）。
		//
		// 基面（ワールド 3D の頂点列）は core::modifierBasePolygon が作る。**頂点の巻きと
		// 始まりに決めごとがある**——VWExtrudeObj は基面の法線方向へ押し出し、局所座標系を
		// 先頭の頂点から決めるので、並びを変えると押し出しの向きや局所座標系が変わる
		// （実機で可視ソリッドが幅方向へ 24.59mm ずれた。詳細は同関数の doc）。
		MCObjectHandle CreateModifierPrism(const core::ModifierCommand& modifier)
		{
			if (modifier.depth <= 0.0)
				return nil;
			const std::vector<core::Vec3> vertices = core::modifierBasePolygon(modifier);
			if (vertices.size() < 3)
				return nil;

			VWPolygon3D base;
			for (const core::Vec3& v : vertices)
				base.AddVertex(v.x, v.y, v.z);
			base.SetClosed(true);

			const VWExtrudeObj prism(base, modifier.depth);
			const MCObjectHandle handle = prism.GetThisObject();
			if (handle == nil)
				return nil;
			SetBooleanVariable(handle, ObjectVariable::PlanarObjectIsScreen, false);
			return handle;
		}

		// **VW が配置した位置を実測し、命令どおりの位置へ移動し直す。** 平面外形の中心が命令
		// どおりの位置に来るよう実測して移動する。プリズムの平面外形は矩形なので、軸に平行でも
		// 斜めでも「バウンディング矩形の中心＝外形の中心」が成り立つ（対称性）。ずれが無ければ
		// 何もしないので、VW 側の挙動が変わってもこのままで正しい。
		//
		// **ソリッドへの設定をすべて済ませてから最後に呼ぶ。** 設定が形状を再生成しても
		// よいよう、測るのは最後にする。
		//
		// ずれる理由: VWExtrudeObj は押し出しを内部で「2D 基面 ＋ 基準高さ（baseElevation）＋
		// 厚み」に持ち替えるため、3D ポリゴンから作ると基面の平面を導出したうえで**配置先
		// レイヤの高さ（ストーリレベル）を法線方向へ加える**。普通の押し出しは鉛直なのでこれは
		// 「レイヤぶん持ち上げる」正しい動作だが、地中梁の押し出しは**水平**なので、そのまま
		// **軸方向の横ずれ**として出る——実機で全ての地中梁が軸方向へ 50mm（＝ F-底盤 レイヤの
		// 高さ＝底盤天端 Z）ずれていた（長さ・断面・向きは命令どおりで、位置だけが平行移動して
		// いた。docs/DEV-NOTES.md M10）。原因の値（レイヤ高さ）を前提に補正せず実測するのは
		// このため。
		//
		// 最後に呼ぶ理由: 可視ソリッドと床付けは作った後にクラスと「構造用図形」
		// （ovIsStructural）を設定する。以前は作った直後に位置を合わせてからそれらを設定して
		// いて、実機では**それらを設定する可視ソリッドだけ**がずれ、同じ手順で作る削り取り
		// モディファイア（どちらも設定しない）は正しい位置にあった。
		void AlignModifierPrism(MCObjectHandle handle, const core::ModifierCommand& modifier)
		{
			if (handle == nil || modifier.profile.empty())
				return;

			const double phi = modifier.azimuth * std::numbers::pi / 180.0;
			const core::Vec2 axis{std::cos(phi), std::sin(phi)};
			const core::Vec2 width{-axis.y, axis.x};

			double uLo = modifier.profile.front().x;
			double uHi = uLo;
			for (const core::Vec2& p : modifier.profile)
			{
				uLo = std::min(uLo, p.x);
				uHi = std::max(uHi, p.x);
			}
			const double uMid = (uLo + uHi) / 2.0;
			const double half = modifier.depth / 2.0;
			const core::Vec2 wanted{modifier.origin.x + (axis.x * half) + (width.x * uMid),
									modifier.origin.y + (axis.y * half) + (width.y * uMid)};

			WorldRect bounds;
			if (gSDK->GetObjectBounds(handle, bounds))
			{
				const double dx = wanted.x - ((bounds.left + bounds.right) / 2.0);
				const double dy = wanted.y - ((bounds.top + bounds.bottom) / 2.0);
				if (std::abs(dx) > kPlacementTol || std::abs(dy) > kPlacementTol)
					gSDK->MoveObject3D(handle, dx, dy, 0.0);
			}
		}

		// 削り取りモディファイア群を 1 つのグループにまとめて返す（SetCustomObjectProfileGroup
		// へ渡すと通常スラブを**削り取る**）。1 本も作れなければ nil（＝削り取りをしない）。
		// **形状は実形状のまま**にする（呑み込みは可視ソリッドだけ。ヘッダ冒頭「地中梁の描画」）。
		MCObjectHandle CreateModifierGroup(const std::vector<core::ModifierCommand>& modifiers)
		{
			VWGroupObj group;
			for (const core::ModifierCommand& modifier : modifiers)
			{
				const MCObjectHandle prism = CreateModifierPrism(modifier);
				if (prism == nil)
					continue;
				AlignModifierPrism(prism, modifier); // 削り取りはクラス等を立てない
				group.AddObject(prism);
			}
			const MCObjectHandle groupHandle = group.GetThisObject();
			if (groupHandle == nil)
				return nil;
			// 空のグループは渡さない（削り取るものが無いのと同じ。draw/DrawUtil の
			// CreateRectangleProfileGroup と同じ確かめ方）。
			if (VWGroupObj(groupHandle).GetFirstMemberObject() == nil)
				return nil;
			return groupHandle;
		}

		// 地中梁を**可視の 3D ソリッド**として置く（削り取りとは別の 2 つ目の実体）。底盤と
		// 同じクラスを付けて一体に見せ、天端を底盤へ呑み込ませる。断面ビューポートで
		// 構造用図形として扱わせる（オブジェクト変数 702）。
		//
		// 続けて**その下の床付け（捨てコン・砕石）**も同じ押し出しのソリッドとして置く（M17）。
		// クラスは命令が持つ素材クラス（z構成要素-捨てコンクリート / z構成要素-砕石）で、
		// **呑み込み（bite）は掛けない**——呑み込みは「同じ素材どうしが面ちょうど接して境界線が
		// 出る」のを防ぐための処置で、床付けの天端が接する相手は**別素材**（地中梁のコンクリート・
		// 捨てコン）なので、そこに線が出るのはむしろ正しい。
		void DrawBeamSolids(const std::vector<core::ModifierCommand>& modifiers,
							const std::string& className)
		{
			for (const core::ModifierCommand& modifier : modifiers)
			{
				const core::ModifierCommand raised =
					core::raiseModifierTop(modifier, kGroundBeamSlabBite);
				const MCObjectHandle solid = CreateModifierPrism(raised);
				if (solid != nil)
				{
					SetClassWithAttributes(solid, className);
					SetBooleanVariable(solid, ObjectVariable::IsStructural, true);
					AlignModifierPrism(solid, raised); // 設定をすべて済ませてから（doc）
				}

				// 床付けは地中梁と押し出しの向き（azimuth）と断面の座標系を共有し、断面と
				// 押し出し方向の区間だけが違う（core::BeddingCommand）。プリズムの作り方は
				// 同じなので、断面を差し替え、断面原点を区間の始まりへ送った命令を渡す。
				const double phi = modifier.azimuth * std::numbers::pi / 180.0;
				const core::Vec2 axis{std::cos(phi), std::sin(phi)};
				for (const core::BeddingCommand& bedding : modifier.beddings)
				{
					core::ModifierCommand prism = modifier;
					prism.profile = bedding.profile;
					prism.beddings.clear();
					prism.origin.x += axis.x * bedding.start;
					prism.origin.y += axis.y * bedding.start;
					prism.depth = bedding.depth;
					const MCObjectHandle bed = CreateModifierPrism(prism);
					if (bed == nil)
						continue;
					SetClassWithAttributes(bed, bedding.drawClass);
					SetBooleanVariable(bed, ObjectVariable::IsStructural, true);
					AlignModifierPrism(bed, prism);
				}
			}
		}

		// 立上り 1 本を壁として描画する。壁を作れなければ壁芯の直線にフォールバックする。
		// 配置できた壁のハンドル（フォールバックしたときは nil）を返す。
		MCObjectHandle DrawOneWall(const core::WallCommand& wall, bool& outPlaced)
		{
			const WorldPt start(wall.start.x, wall.start.y);
			const WorldPt end(wall.end.x, wall.end.y);

			outPlaced = false;
			MCObjectHandle object = gSDK->CreateWall(start, end, wall.thickness);
			if (object == nil)
			{
				// フォールバック: 壁芯の直線（クラス付き）を残す（命令の位置は図面に残る）。
				// 2D ポリラインで作るのは他の要素のフォールバックと同じ作法（draw/Grid・
				// draw/Member）。**壁ハンドルは記録しない**ので、この立上りに繋がる壁結合は
				// 参照できずスキップされる（drawWallJoins）。
				VWPolygon2DObj line(
					{VWPoint2D(wall.start.x, wall.start.y), VWPoint2D(wall.end.x, wall.end.y)});
				line.SetClosed(false);
				const MCObjectHandle lineHandle = line.GetThisObject();
				if (lineHandle == nil)
					return nil;
				SetClassWithAttributes(lineHandle, wall.drawClass);
				outPlaced = true;
				return nil;
			}

			SetClassWithAttributes(object, wall.drawClass);

			// 構成（コンクリート 1 層）は**この壁へ直接**与える。壁スタイルは作らない・
			// 当てない（draw/DrawUtil.h「複合オブジェクトの構成」）。CreateWall は文書の
			// 既定スタイルを引き継ぐことがあるので、明示的にスタイル無しへ変換してから
			// 構成を組む。構成層の合計＝命令の壁厚なので、組んでも壁厚は変わらない。
			//
			// 構成は高さバインドより**先に**設定する。構成の変更が壁の属性を再生成しても、
			// 後から設定する高さが残るようにするため。
			gSDK->ConvertToUnstyledWall(object);
			SetWallComponents(object, wall.components);

			// 高さは壁専用の SetWallOverallHeights でストーリレベルへバインドする
			// （ヘッダ冒頭「立上りの描画手順」4）。
			gSDK->SetWallOverallHeights(object, StoryBoundData(wall.bottomBound),
										StoryBoundData(wall.topBound));

			// 端部を閉じるかは命令どおりに設定する（ヘッダ冒頭「端部のキャップ」）。
			SetWallCaps(object, wall);

			gSDK->ResetObject(object);
			outPlaced = true;
			return object;
		}

		// 底盤 1 枚をスラブとして描画する。スラブを作れなければ外形ポリゴンにフォールバックする。
		// 配置できたら true。手順は draw/Floor の DrawOne と同じ（共通部分は draw/DrawUtil）。
		// 地中梁を持つ底盤は、削り取りモディファイア＋可視ソリッド＋床付けを併せて置く。
		bool DrawOneSlab(const core::SlabCommand& slab)
		{
			const MCObjectHandle profile = CreateClosedPolygon(slab.boundary);
			if (profile == nil)
				return false;

			MCObjectHandle object = nil;
			{
				VW_DRAW_TIME("スラブ:生成");
				object = gSDK->CreateSlab(profile);
			}
			if (object == nil)
			{
				// フォールバック: 外形ポリゴンをクラス付きで残す。**スラブを作れなくても
				// 地中梁自体は描画する**（削り取る相手が無いだけで、可視ソリッドと床付けは
				// 意味を持つ）。
				SetClassWithAttributes(profile, slab.drawClass);
				DrawBeamSolids(slab.modifiers, slab.drawClass);
				return true;
			}

			// **ここを区間で包まない。** 中の SetClassByName / SetAllAttributesByClass が
			// 自分で呼び出しごとに区間を開く（draw/DrawUtil の【計測】）ので、包むと
			// 入れ子になる（core/DrawTiming.h「使う側の作法」）。
			SetClassWithAttributes(object, slab.drawClass);

			// 地中梁（台形プリズム）を持つ底盤は、プリズム群を**削り取りモディファイア**として
			// 渡して底盤を clip する（底盤の構成層が地中梁の位置から消える）。可視の
			// ソリッドは下で別に置く（ヘッダ冒頭「地中梁の描画」）。
			if (!slab.modifiers.empty())
			{
				const MCObjectHandle group = CreateModifierGroup(slab.modifiers);
				if (group != nil)
					gSDK->SetCustomObjectProfileGroup(object, group);
			}

			// 構成（コンクリート／砕石）と基準面は**このスラブへ直接**与える。
			// スラブスタイルは作らない・当てない（draw/Floor と同じ。draw/DrawUtil.h
			// 「複合オブジェクトの構成」）。
			{
				VW_DRAW_TIME("スラブ:スタイル解除");
				gSDK->ConvertToUnstyledSlab(object);
			}
			// 構成層そのものの時間は draw/DrawUtil の SetComponents が「構成層:*」の区間へ積む
			// （床板・底盤・立上りの合算。どれがどれかはフェーズの時刻差が持つ）。
			SetComponents(object, slab.components);
			{
				VW_DRAW_TIME("スラブ:基準面と高さ");
				SetSlabDatum(object, slab.datum, static_cast<short>(slab.components.size()));

				// SetSlabHeight は厚みではなく**基準面の高さ**（絶対 Z）を設定する。命令の
				// elevation はコンクリート天端の絶対 Z なのでそのまま渡す。
				gSDK->SetSlabHeight(object, slab.elevation);

				// 天端を底盤天端レベルへバインドする（offset はそのレベルからの差。
				// 主たる底盤は 0）。
				gSDK->SetObjectStoryBound(object, static_cast<Sint32>(StoryBoundSlot::Slab),
										  StoryBoundData(slab.bound));
			}

			{
				VW_DRAW_TIME("スラブ:リセット");
				gSDK->ResetObject(object);
			}

			// 削り取った位置を埋める可視の 3D ソリッド（2 つ目の実体）。**スラブの確定後**に
			// 置く（ResetObject がスラブを再計算する前に置くと、同じレイヤの図形として巻き込まれ
			// かねない）。
			DrawBeamSolids(slab.modifiers, slab.drawClass);
			return true;
		}

		// 壁結合の joinModifier（SDK の JoinModifierType）へ変換する。命令の enum は SDK の値
		// （T=1 / L=2 / X=3 / Auto=4）に合わせてある（core/Document.h）が、数値の一致に
		// 頼らず名前で対応させる。
		JoinModifierType JoinModifier(core::WallJoinType type)
		{
			switch (type)
			{
			case core::WallJoinType::T:
				return kTWallJoin;
			case core::WallJoinType::L:
				return kLWallJoin;
			case core::WallJoinType::X:
				return kXWallJoin;
			case core::WallJoinType::Auto:
				return kAutoWallJoin;
			}
			return kLWallJoin;
		}

		// 結合種別の表示名（診断の内訳に出す）。
		std::string JoinTypeLabel(core::WallJoinType type)
		{
			switch (type)
			{
			case core::WallJoinType::T:
				return "T";
			case core::WallJoinType::L:
				return "L";
			case core::WallJoinType::X:
				return "X";
			case core::WallJoinType::Auto:
				return "Auto";
			}
			return "?";
		}
	} // namespace

	std::size_t drawWalls(const core::Document& document, core::ProgressReporter& progress,
						  ObjectHandles* handles)
	{
		std::size_t drawn = 0;
		for (std::size_t index = 0; index < document.walls.size(); ++index)
		{
			const core::WallCommand& wall = document.walls[index];

			if (!AdvanceProgress(progress))
				break;

			// 配置先レイヤ（"F-立上り"）が無い命令はスキップする（規約は ActivateExistingLayer）。
			if (ActivateExistingLayer(wall.layer) == nil)
				continue;

			bool placed = false;
			const MCObjectHandle object = DrawOneWall(wall, placed);
			if (placed)
				++drawn;
			// 壁結合で参照できるよう、**壁を作れた命令だけ**を対応表へ記録する（フォールバック
			// 描画＝直線で残した命令は結合できないので入れない）。
			if (handles != nullptr && object != nil)
				handles->table().handles.emplace(index, object);
		}

		return drawn;
	}

	std::size_t drawWallJoins(const core::Document& document, core::ProgressReporter& progress,
							  const ObjectHandles& handles, std::string* outNote)
	{
		const std::map<std::size_t, MCObjectHandle>& table = handles.table().handles;

		std::size_t joined = 0;
		std::size_t refused = 0; // JoinWalls が false を返した件数（診断用）
		std::map<core::WallJoinType, std::size_t> refusedByType;
		// 拒否された結合の交点（命令の順に先頭から kMaxRefusedPoints 件）。件数と種別だけでは
		// 解析側のどの交点を疑うかが分からないため、座標も診断に出す（issue #231）。
		constexpr std::size_t kMaxRefusedPoints = 5;
		std::vector<core::Vec2> refusedPoints;
		for (const core::WallJoinCommand& join : document.wallJoins)
		{
			if (!AdvanceProgress(progress))
				break;

			const auto first = table.find(join.a);
			const auto second = table.find(join.b);
			// どちらかが未配置（レイヤ未生成・フォールバック描画）の命令はスキップする。
			if (first == table.end() || second == table.end())
				continue;

			// ピック点は解析側が算出済みの「残す側」の点をそのまま渡す（ヘッダ冒頭
			// 「壁結合の手順」）。結合できたかは戻り値で判定する（失敗しても他は続ける）。
			if (gSDK->JoinWalls(first->second, second->second, WorldPt(join.pickA.x, join.pickA.y),
								WorldPt(join.pickB.x, join.pickB.y), JoinModifier(join.joinType),
								static_cast<Boolean>(join.capped), kJoinShowAlerts))
				++joined;
			else
			{
				++refused;
				refusedByType[join.joinType] += 1;
				if (refusedPoints.size() < kMaxRefusedPoints)
					refusedPoints.push_back(join.point);
			}
		}

		// **結合の後に端部のキャップを設定し直す**。JoinWalls は結合した端のキャップを自分で
		// 書き換えるので、最後に命令どおりへ揃え直さないと「取り合う端が閉じたまま」
		// （T 字でぶつかる側の端線が見える）や「自由端が開いたまま」（閉じ線が無い）が残る
		// ——実機で両方が起きた（docs/DEV-NOTES.md M10）。結合を拒否された命令があっても、
		// 配置できた立上りは必ず命令どおりの端部になる。
		//
		// **キャップを設定し直したら壁をリセットする**（順序: キャップ → リセット）。実機で
		// 「54 件のうち 53 件は VW が結合を受け付けているのに T 字の面線が残る」——結合は
		// 成立しているのに平面の 2D 表現が古いまま——という状態になった。手で壁スタイルを
		// 編集すると表現が変わる（＝壁を再計算すれば直る）ことも分かっているので、
		// ResetObject で明示的に再計算する（docs/DEV-NOTES.md M10）。
		for (const auto& entry : table)
		{
			if (entry.first < document.walls.size())
				SetWallCaps(entry.second, document.walls[entry.first]);
			gSDK->ResetObject(entry.second);
		}

		// 診断（draw/Member と同じ流儀）。**VW に結合を拒否された件数・種別・交点だけ**を出す。
		// 「命令はあるのに繋がらない」ときに解析側の判定（種別・ピック点）を疑う手掛かりになる。
		// 実データでは 0 件なので、出たら異常。
		//
		// 【削除した診断】M10 の切り分けでは「レイヤ上の壁を数える／命令と端点を照合する」
		// 診断も追加していたが、原因（地中梁の平行移動・X 結合の仕様）が分かった時点で役目を
		// 終えたので削除した。**結合は壁芯の端点を動かしうるし、X 結合は仕様で壁を 1 本増やす**
		// ので、本数や端点の一致を「異常」として出すと平常時から出続ける（docs/DEV-NOTES.md M10）。
		if (outNote != nullptr && refused > 0)
		{
			std::string breakdown;
			for (const auto& entry : refusedByType)
			{
				if (!breakdown.empty())
					breakdown += " ";
				breakdown += JoinTypeLabel(entry.first) + ":" + std::to_string(entry.second);
			}
			std::string points;
			for (const core::Vec2& point : refusedPoints)
			{
				points += " (" + std::to_string(std::lround(point.x)) + "," +
						  std::to_string(std::lround(point.y)) + ")";
			}
			if (refused > refusedPoints.size())
				points += " …";
			*outNote = "壁結合: " + std::to_string(refused) + " 件を VW が拒否しました（" +
					   breakdown + "）:" + points + "。";
		}
		return joined;
	}

	std::size_t drawSlabs(const core::Document& document, core::ProgressReporter& progress)
	{
		std::size_t drawn = 0;
		for (const core::SlabCommand& slab : document.slabs)
		{
			if (!AdvanceProgress(progress))
				break;

			// 配置先レイヤ（"F-底盤"）が無い命令はスキップする。
			if (ActivateExistingLayer(slab.layer) == nil)
				continue;

			if (DrawOneSlab(slab))
				++drawn;
		}
		return drawn;
	}
} // namespace HomeskzIfcImport::draw

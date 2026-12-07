//
//	ParseSheetTests.cpp
//
//	シート（伏図）解析（src/parse/Sheet）の単体テスト。VectorWorks SDK を一切 include せず、
//	無 SDK のテストハーネス（TestFramework.h）で走る（CLAUDE.md「テスト方針」）。
//	**期待値は手書きで持つ**（他の実装の出力と機械的に突き合わせることはしない）。
//
//	検証項目（docs/DEV-NOTES.md M13）: 伏図のタイトル（床／小屋／母屋）・切断レベルによる span 柱
//	レイヤの絞り込み・シートレイヤ番号の連番（基礎伏図 1 →柱梁伏図 2… →母屋伏図）・
//	基礎の有無による基礎伏図とアンカーボルトの出し分け・母屋伏図を作る階（屋根版のある階）・
//	**グラフィック凡例**（柱梁伏図・母屋伏図は常に載せる。基礎伏図はアンカーボルトを
//	置いたときだけ）・**表示レイヤが必ずストーリの作るレイヤに実在すること**（レイヤ名の
//	規約がずれていない）・並び順に依存しない決定性。実フィクスチャのパスは CMake が
//	HOMESKZ_FIXTURES_DIR で渡す。
//

#include "Fixtures.h"
#include "TestFramework.h"

#include "core/Document.h"
#include "core/ImportOptions.h"
#include "parse/AnchorBolt.h"
#include "parse/Column.h"
#include "parse/ColumnMark.h"
#include "parse/Context.h"
#include "parse/Footing.h"
#include "parse/Loader.h"
#include "parse/PlanLevel.h"
#include "parse/Rafter.h"
#include "parse/Sheet.h"
#include "parse/Story.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

using namespace HomeskzIfcImport;
using HomeskzIfcImport::core::SheetCommand;
using HomeskzIfcImport::parse::buildAnchorBoltCommands;
using HomeskzIfcImport::parse::buildColumnCommands;
using HomeskzIfcImport::parse::buildColumnWallSheetCommands;
using HomeskzIfcImport::parse::buildFloorFramingSheetCommands;
using HomeskzIfcImport::parse::buildFoundationSheetCommands;
using HomeskzIfcImport::parse::buildFoundationStoryCommand;
using HomeskzIfcImport::parse::buildMoyaSheetCommands;
using HomeskzIfcImport::parse::buildSheetCommands;
using HomeskzIfcImport::parse::buildStoryCommands;
using HomeskzIfcImport::parse::collectColumnSpans;
using HomeskzIfcImport::parse::collectPlanMarkLayers;
using HomeskzIfcImport::parse::collectStories;
using HomeskzIfcImport::parse::ColumnSpan;
using HomeskzIfcImport::parse::columnWallPlanTitle;
using HomeskzIfcImport::parse::Context;
using HomeskzIfcImport::parse::floorPlanTitle;
using HomeskzIfcImport::parse::hasFoundation;
using HomeskzIfcImport::parse::kFloorPlanCutOffset;
using HomeskzIfcImport::parse::kFloorPlanStartNumber;
using HomeskzIfcImport::parse::kFoundationSheetNumber;
using HomeskzIfcImport::parse::kFoundationSheetTitle;
using HomeskzIfcImport::parse::kLayerFoundationAnchor;
using HomeskzIfcImport::parse::kMoyaPlanCutOffset;
using HomeskzIfcImport::parse::Model;
using HomeskzIfcImport::parse::moyaPlanTitle;
using HomeskzIfcImport::parse::PlanLevel;
using HomeskzIfcImport::parse::planLevelTitleSuffix;
using HomeskzIfcImport::parse::PlanMarkLayer;
using HomeskzIfcImport::parse::spanLayersAtCut;
using HomeskzIfcImport::parse::storyHasRoofSlab;
using HomeskzIfcImport::parse::storyLayerName;
using HomeskzIfcTests::fixture;
using HomeskzIfcTests::forEachFixture;

namespace
{
	// 試験用の span 柱レイヤ。3 階建てで、1 階管柱・1〜2 階通し柱・下屋の小屋束・2 階管柱・
	// 主屋根の小屋束を並べたもの。通し番号は各階の伏図レベル 1 つ（1 / 3 / 5）と、その
	// 後ろの母屋のレベル（2 / 4 / 6。parse/PlanLevel）。小屋束の上端は母屋のレベル。
	std::vector<ColumnSpan> sampleSpans()
	{
		return {
			ColumnSpan{1.0, 3.0, "1±0_2±0-柱", "2±0"}, ColumnSpan{1.0, 5.0, "1±0_3±0-柱", "3±0"},
			ColumnSpan{3.0, 4.0, "2±0_2+1-柱", "2+1"}, ColumnSpan{3.0, 5.0, "2±0_3±0-柱", "3±0"},
			ColumnSpan{5.0, 6.0, "3±0_3+1-柱", "3+1"}};
	}

	bool contains(const std::vector<std::string>& values, const std::string& value)
	{
		return std::find(values.begin(), values.end(), value) != values.end();
	}

	// story 命令が作るデザインレイヤ名の全集合（伏図の表示レイヤはここに実在しなければ
	// ならない）。基礎ストーリは buildStoryCommands には含まれないので、呼び出し側が
	// 基礎のレイヤを追加する。
	std::set<std::string> storyLayerNames(const Model& model)
	{
		std::set<std::string> names;
		for (const core::StoryCommand& story : buildStoryCommands(model))
		{
			for (const core::LevelCommand& level : story.levels)
				names.insert(level.layer);
			// レベルを持たずに階だけに結ぶレイヤ（柱の span レイヤ）。
			names.insert(story.storyLayers.begin(), story.storyLayers.end());
		}
		return names;
	}
} // namespace

// --- タイトル ---------------------------------------------------------------

TEST(FloorPlanTitleNamesFloorsAndRoof)
{
	// 一般階は「{階番号}階床伏図」、最上階は主屋根が架かる階番号を付けた「{階数}階小屋伏図」。
	CHECK(floorPlanTitle(0, false, 3) == "1階床伏図");
	CHECK(floorPlanTitle(1, false, 3) == "2階床伏図");
	CHECK(floorPlanTitle(2, true, 3) == "2階小屋伏図");
	// 2 階建て（ストーリ 2 つ）なら 1 階床伏図 + 1 階小屋伏図。
	CHECK(floorPlanTitle(1, true, 2) == "1階小屋伏図");
}

TEST(ColumnWallPlanTitleUsesFloorNumber)
{
	// 柱壁伏図は床伏図と同じ階番号（0 起点の index + 1）。
	CHECK_EQ(columnWallPlanTitle(0), std::string("1階柱壁伏図"));
	CHECK_EQ(columnWallPlanTitle(1), std::string("2階柱壁伏図"));
}

TEST(MoyaPlanTitleUsesStoryIndex)
{
	// 屋根が架かる階番号（0 起点 index をそのまま）。3 階建ての主屋根は index=3。
	CHECK(moyaPlanTitle(1) == "1階母屋伏図");
	CHECK(moyaPlanTitle(3) == "3階母屋伏図");
}

// --- 切断レベルによる span 柱レイヤの絞り込み --------------------------------

TEST(SpanLayersAtCutIncludesSpansCrossingTheCut)
{
	const std::vector<ColumnSpan> spans = sampleSpans();

	// 1 階床伏図（切断 1.25）: 1 階を base とする柱と、そこから上へ貫く通し柱。
	const std::vector<std::string> first = spanLayersAtCut(spans, 0 + kFloorPlanCutOffset);
	CHECK(first == (std::vector<std::string>{"1±0_2±0-柱", "1±0_3±0-柱"}));

	// 2 階床伏図（切断 3.25）: 2 階を base とする柱・小屋束に加え、貫いてきた通し柱。
	const std::vector<std::string> second = spanLayersAtCut(spans, 2 + kFloorPlanCutOffset);
	CHECK(second == (std::vector<std::string>{"1±0_3±0-柱", "2±0_2+1-柱", "2±0_3±0-柱"}));

	// 3 階小屋伏図（切断 5.25）: **下屋の小屋束（to=4）は写り込まない**。3 階床までの
	// 柱（to=5）も切断より下なので出ず、主屋根の小屋束だけが残る。
	const std::vector<std::string> top = spanLayersAtCut(spans, 4 + kFloorPlanCutOffset);
	CHECK(top == (std::vector<std::string>{"3±0_3+1-柱"}));
}

TEST(MoyaCutShowsOnlyColumnsPiercingTheRoof)
{
	const std::vector<ColumnSpan> spans = sampleSpans();

	// 1 階母屋伏図（2 階の母屋のレベル 4 + 0.25）: 下屋を貫いて立ち上がる主屋の柱
	// （"1±0_3±0" / "2±0_3±0"）だけ。母屋を支える下屋の小屋束（"2±0_2+1"。to＝母屋の
	// レベル 4）は切断より低いので断面としては出ない。
	const std::vector<std::string> lower = spanLayersAtCut(spans, 4 + kMoyaPlanCutOffset);
	CHECK(lower == (std::vector<std::string>{"1±0_3±0-柱", "2±0_3±0-柱"}));

	// 2 階母屋伏図（3 階の母屋のレベル 6 + 0.25）: **柱レイヤは 1 つも載らない**。主屋根を
	// 貫いて立ち上がる柱は無く、主屋根を支える小屋束（"3±0_3+1"。to=6）も切断より低い
	// ため断面は出ない——母屋伏図は母屋の上からの見下げ図なので、これが意図した結果
	// （小屋束の位置は M12 の伏図記号で示す）。
	const std::vector<std::string> upper = spanLayersAtCut(spans, 6 + kMoyaPlanCutOffset);
	CHECK(upper.empty());
}

TEST(SpanLayersAtCutHandlesEmptySpans)
{
	// 柱が 1 本も無い（span レイヤが無い）文書でも異常終了せず、単に空になる。
	CHECK(spanLayersAtCut({}, 1.25).empty());
}

// --- フィクスチャ通し --------------------------------------------------------

#ifdef HOMESKZ_FIXTURES_DIR

TEST(FoundationSheetOnlyWhenFoundationExists)
{
	forEachFixture(
		failures,
		[&](const std::string&, const Model& model)
		{
			const std::vector<SheetCommand> sheets = buildFoundationSheetCommands(model);
			if (!hasFoundation(model))
			{
				CHECK(sheets.empty());
				return;
			}
			CHECK(sheets.size() == 1);
			CHECK(sheets[0].number == kFoundationSheetNumber);
			CHECK(sheets[0].title == kFoundationSheetTitle);
			// 図番・図面タイトルはシートレイヤ番号・タイトルと同じ値。
			CHECK(sheets[0].viewport.drawingNumber == sheets[0].number);
			CHECK(sheets[0].viewport.drawingTitle == sheets[0].title);
			// 底盤・立上り・床束・アンカーボルト・通り芯の 5 枚。
			CHECK(sheets[0].viewport.layers.size() == 5);
			CHECK(contains(sheets[0].viewport.layers, "F-底盤"));
			CHECK(contains(sheets[0].viewport.layers, "F-立上り"));
			CHECK(contains(sheets[0].viewport.layers, "F-床束"));
			CHECK(contains(sheets[0].viewport.layers, kLayerFoundationAnchor));
			CHECK(contains(sheets[0].viewport.layers, core::kGridLayer));
			// 床付け（捨てコンクリート・砕石）はクラスで隠す（その 2 つだけ）。
			CHECK(sheets[0].viewport.hiddenClasses.size() == 2);
			CHECK(contains(sheets[0].viewport.hiddenClasses, "z構成要素-捨てコンクリート"));
			CHECK(contains(sheets[0].viewport.hiddenClasses, "z構成要素-砕石"));
		});
}

TEST(FloorFramingSheetPerPlanLevelWithBeamAndGridLayers)
{
	forEachFixture(
		failures,
		[&](const std::string&, const Model& model)
		{
			Context context(model);
			const auto stories = collectStories(context);
			const std::vector<PlanLevel>& levels = context.planLevels();
			const std::vector<SheetCommand> sheets = buildFloorFramingSheetCommands(model);
			// 伏図レベル（横架材の高さ）1 つにつき伏図 1 枚。番号は 2 から連番。
			CHECK(sheets.size() == levels.size());
			if (sheets.size() != levels.size())
				return;
			for (std::size_t k = 0; k < sheets.size(); ++k)
			{
				const PlanLevel& level = levels[k];
				const std::size_t i = level.story;
				const bool isTop = stories[i].isTop;
				// 番号は並べる buildSheetCommands が振る（ここでは空）。
				CHECK(sheets[k].number.empty());
				CHECK(sheets[k].title == floorPlanTitle(i, isTop, stories.size()) +
											 planLevelTitleSuffix(levels, level));

				// その伏図レベルの横架材レイヤ（"2±0-横架材"。最上階も "横架材"）と通り芯は
				// 必ず載る。
				CHECK(contains(sheets[k].viewport.layers,
							   parse::levelLayerName(i, isTop, level.step, "横架材天端")));
				CHECK(contains(sheets[k].viewport.layers, core::kGridLayer));

				// 標準の伏図レベルは、最上階以外なら床（FL）が載る。最下階は基礎があるとき
				// だけアンカーボルトが載る。
				if (level.standard)
					CHECK(contains(sheets[k].viewport.layers,
								   parse::levelLayerName(i, isTop, 0.0, "FL")) == !isTop);
				const bool expectAnchor = (i == 0) && !isTop && hasFoundation(model);
				CHECK(contains(sheets[k].viewport.layers, kLayerFoundationAnchor) == expectAnchor);
				// クラスで隠すのは基礎伏図だけ（柱梁伏図は全クラス表示）。
				CHECK(sheets[k].viewport.hiddenClasses.empty());
				// 軒桁は専用レイヤでも柱梁伏図にはふつうに映す（薄くしない）。
				const std::string eaves = parse::levelLayerName(i, isTop, level.step, "軒桁");
				CHECK(contains(sheets[k].viewport.layers, eaves) ==
					  (storyLayerNames(model).count(eaves) == 1));
				CHECK(sheets[k].viewport.grayedLayers.empty());
			}
		});
}

TEST(SkipFloorGetsFramingSheetPerBeamHeight)
{
	// スキップフロア_サンプルは 2FL に GL+2699（FL-872）/ GL+3531（FL-40）、RFL に
	// GL+5542（軒高-832）/ GL+6010（軒高-364）/ GL+6374（軒高±0）の横架材がある。高さは
	// FL・軒高から書く。伏図は高さごとに 1 枚（ご要望）、同じ階に高さが複数あれば
	// タイトルに高さを添える。
	bool ok = false;
	const Model& model = fixture("スキップフロア_サンプル.ifc", ok);
	CHECK(ok);
	const std::vector<SheetCommand> sheets = buildFloorFramingSheetCommands(model);
	const std::vector<std::string> titles = {"1階床伏図",
											 "2階床伏図（FL-872）",
											 "2階床伏図（FL-40）",
											 "2階小屋伏図（軒高-832）",
											 "2階小屋伏図（軒高-364）",
											 "2階小屋伏図（軒高±0）"};
	CHECK_EQ(sheets.size(), titles.size());
	if (sheets.size() != titles.size())
		return;
	for (std::size_t k = 0; k < titles.size(); ++k)
		CHECK_EQ(sheets[k].title, titles[k]);

	// 標準の高さ（2FL の横架材天端 GL+3531・RFL の軒高 GL+6374）は "±0"、それ以外は標準
	// からの段数の符号のレイヤ（ご要望。高さの数値は書かない）。
	CHECK(contains(sheets[1].viewport.layers, "2-1-横架材"));
	CHECK(!contains(sheets[1].viewport.layers, "2±0-横架材"));
	CHECK(contains(sheets[2].viewport.layers, "2±0-横架材"));
	CHECK(contains(sheets[5].viewport.layers, "R±0-横架材"));
	CHECK(contains(sheets[3].viewport.layers, "R-2-横架材"));
	CHECK(contains(sheets[4].viewport.layers, "R-1-横架材"));
	// 段差の床（GL+2699 の横架材に載る床）は GL+2699 の伏図にだけ出る。
	CHECK(contains(sheets[1].viewport.layers, "2-1-FL"));
	CHECK(!contains(sheets[2].viewport.layers, "2-1-FL"));
	CHECK(contains(sheets[2].viewport.layers, "2±0-FL"));
}

TEST(MergedPlanLevelsShareOneFramingSheet)
{
	// 設計者が「前のレベルとまとめる」を選んだ高さは、1 枚の伏図にまとまる。レイヤは
	// まとめた単位で 1 つ（標準を含めば標準のレイヤ）。階の高さを全部まとめれば伏図は
	// 階に 1 枚なので、タイトルは従来のまま（高さを添えるのは同じ階に伏図が 2 枚以上
	// あるときだけ）。
	bool ok = false;
	const Model& model = fixture("スキップフロア_サンプル.ifc", ok);
	CHECK(ok);
	core::ImportOptions options;
	options.setMergeWithPrevious(core::PlanLevelKey{1, 3531}, true);
	options.setMergeWithPrevious(core::PlanLevelKey{2, 6010}, true);
	options.setMergeWithPrevious(core::PlanLevelKey{2, 6374}, true);
	Context context(model, options);
	const std::vector<SheetCommand> sheets = buildFloorFramingSheetCommands(context);
	CHECK_EQ(sheets.size(), std::size_t(3));
	if (sheets.size() != 3)
		return;
	CHECK_EQ(sheets[0].title, std::string("1階床伏図"));
	CHECK_EQ(sheets[1].title, std::string("2階床伏図"));
	CHECK_EQ(sheets[2].title, std::string("2階小屋伏図"));
	CHECK(contains(sheets[1].viewport.layers, "2±0-横架材"));
	CHECK(contains(sheets[2].viewport.layers, "R±0-横架材"));

	// 一部だけまとめると、まとめた伏図のタイトルに高さを並べる。
	core::ImportOptions partial;
	partial.setMergeWithPrevious(core::PlanLevelKey{2, 6010}, true);
	Context partialContext(model, partial);
	const std::vector<SheetCommand> partialSheets = buildFloorFramingSheetCommands(partialContext);
	CHECK_EQ(partialSheets.size(), std::size_t(5));
	if (partialSheets.size() == 5)
	{
		CHECK_EQ(partialSheets[3].title, std::string("2階小屋伏図（軒高-832・軒高-364）"));
		// まとめた単位の段数で呼ぶ（5542 と 6010 で 1 段。標準 6374 の 1 段下）。
		CHECK(contains(partialSheets[3].viewport.layers, "R-1-横架材"));
		CHECK_EQ(partialSheets[4].title, std::string("2階小屋伏図（軒高±0）"));
	}
	// まとめたので高さ別のレイヤは無く、すべての横架材が標準のレイヤに載る。
	for (const core::MemberCommand& member : context.members())
		CHECK(parse::stripLevelStep(member.layer) == member.layer);
}

TEST(MoyaSheetPerStoryWithRoofSlab)
{
	forEachFixture(
		failures,
		[&](const std::string&, const Model& model)
		{
			Context context(model);
			const auto stories = collectStories(context);
			const std::vector<SheetCommand> sheets = buildMoyaSheetCommands(model);

			// 屋根版を持つ階の数だけ作られる。
			std::size_t expected = 0;
			for (const auto& info : stories)
			{
				if (storyHasRoofSlab(context, info.id))
					++expected;
			}
			CHECK(sheets.size() == expected);

			std::size_t seq = 0;
			for (std::size_t i = 0; i < stories.size(); ++i)
			{
				if (!storyHasRoofSlab(context, stories[i].id))
					continue;
				const SheetCommand& sheet = sheets[seq];
				CHECK(sheet.number.empty());
				CHECK(sheet.title == moyaPlanTitle(i));
				// 屋根版のある階には必ず垂木・野地板レイヤが作られる（parse/Story）。
				CHECK(contains(sheet.viewport.layers, storyLayerName(i, stories[i].isTop, "垂木")));
				CHECK(
					contains(sheet.viewport.layers, storyLayerName(i, stories[i].isTop, "野地板")));
				CHECK(contains(sheet.viewport.layers, core::kGridLayer));
				// 母屋伏図には床（FL）を載せない（梁組と分ける図なので）。
				CHECK(!contains(sheet.viewport.layers,
								parse::levelLayerName(i, stories[i].isTop, 0.0, "FL")));
				// 同じ階の軒桁は、あればグレーで重ねる（表示レイヤには入れない）。
				const std::string eaves = parse::levelLayerName(i, stories[i].isTop, 0.0, "軒桁");
				CHECK(!contains(sheet.viewport.layers, eaves));
				CHECK(contains(sheet.viewport.grayedLayers, eaves) ==
					  (storyLayerNames(model).count(eaves) == 1));
				// 登り梁は上端がいちばん上の伏図レベルに届くものだけ（span レイヤの範囲が母屋
				// 伏図の切断を含むもの。ご要望。parse/PlanLevel の noboribariSpan）。母屋伏図に
				// 映る span の to は「いちばん上の通し番号 + 1」（整数）。
				for (const std::string& layer : sheet.viewport.layers)
				{
					if (layer.find("登り梁") == std::string::npos)
						continue;
					double from = 0.0;
					double to = 0.0;
					CHECK(
						parse::parseSpanOrdinals(context.planLevels(), layer, "登り梁", from, to));
					CHECK(to == std::floor(to) && from < to);
				}
				++seq;
			}
		});
}

TEST(ColumnWallSheetsCarryOnlyColumnsWallsAndGrid)
{
	forEachFixture(failures,
				   [&](const std::string&, const Model& model)
				   {
					   Context context(model);
					   const auto stories = collectStories(context);
					   const std::vector<SheetCommand> all = buildSheetCommands(context);
					   std::vector<const SheetCommand*> sheets;
					   for (const SheetCommand& sheet : all)
					   {
						   if (sheet.kind == core::PlanKind::ColumnWall)
							   sheets.push_back(&sheet);
					   }
					   CHECK(!sheets.empty());

					   std::set<std::string> titles;
					   for (const SheetCommand* sheet : sheets)
					   {
						   titles.insert(sheet->title);
						   // 通り芯は必ず載り、横架材・床・伏図記号と凡例は載らない（柱と耐力壁の図。
						   // 並ぶシンボルが無いので凡例は空の箱になる）。
						   CHECK(contains(sheet->viewport.layers, core::kGridLayer));
						   CHECK(!sheet->legend.has_value());
						   CHECK(sheet->viewport.grayedLayers.empty());
						   for (const std::string& layer : sheet->viewport.layers)
						   {
							   CHECK(layer.find("横架材") == std::string::npos);
							   CHECK(layer.find("FL") == std::string::npos);
							   CHECK(layer.find("伏図記号") == std::string::npos);
						   }
					   }
					   // 伏図レベルごとに 1 枚（同じタイトルが 2 枚無い）で、最上階（小屋組の階）の
					   // 伏図レベルには作らない。
					   CHECK(titles.size() == sheets.size());
					   std::size_t floorLevels = 0;
					   for (const PlanLevel& level : context.planLevels())
					   {
						   if (!stories[level.story].isTop)
							   ++floorLevels;
					   }
					   CHECK(sheets.size() <= floorLevels);
				   });
}

TEST(ShearWallsAppearOnlyOnColumnWallSheets)
{
	// 耐力壁は柱壁伏図にだけ映す（ご要望。M46）。耐力壁の命令が載るレイヤは、どれかの
	// 柱壁伏図にちょうど 1 度だけ映り、ほかの種類の伏図には映らない。
	forEachFixture(failures,
				   [&](const std::string&, const Model& model)
				   {
					   Context context(model);
					   const std::vector<SheetCommand> sheets = buildSheetCommands(context);
					   std::set<std::string> wallLayers;
					   for (const core::ShearWallCommand& wall : context.shearWalls())
						   wallLayers.insert(wall.layer);
					   for (const std::string& layer : wallLayers)
					   {
						   std::size_t shown = 0;
						   for (const SheetCommand& sheet : sheets)
						   {
							   if (!contains(sheet.viewport.layers, layer))
								   continue;
							   CHECK(sheet.kind == core::PlanKind::ColumnWall);
							   ++shown;
						   }
						   CHECK_EQ(shown, std::size_t(1));
					   }
					   for (const SheetCommand& sheet : sheets)
					   {
						   if (sheet.kind == core::PlanKind::ColumnWall)
							   continue;
						   for (const std::string& layer : sheet.viewport.layers)
							   CHECK(layer.find("耐力壁") == std::string::npos);
					   }
				   });
}

TEST(ColumnWallSheetPerPlanLevelLikeFloorFraming)
{
	// 柱壁伏図は柱梁伏図と同じ規則で伏図レベルごとに 1 枚（ご要望。M46）。スキップ
	// フロア_サンプルの 2 階は横架材の高さが 2 つ（2-1 / 2±0）あるので柱壁伏図も 2 枚で、
	// それぞれ同じ伏図レベルの柱梁伏図と同じ柱レイヤを映し、その伏図レベルに立つ耐力壁だけを
	// 映す。
	bool ok = false;
	const Model& model = fixture("スキップフロア_サンプル.ifc", ok);
	CHECK(ok);
	Context context(model);
	const std::vector<SheetCommand> framing = buildFloorFramingSheetCommands(context);
	const std::vector<SheetCommand> sheets = buildColumnWallSheetCommands(context);
	const std::vector<std::string> titles = {"1階柱壁伏図", "2階柱壁伏図（FL-872）",
											 "2階柱壁伏図（FL-40）"};
	CHECK_EQ(sheets.size(), titles.size());
	if (sheets.size() != titles.size() || framing.size() < 3)
		return;
	for (std::size_t k = 0; k < titles.size(); ++k)
	{
		CHECK_EQ(sheets[k].title, titles[k]);
		// 柱は同じ伏図レベルの柱梁伏図と同じ span レイヤ。
		std::vector<std::string> framingColumns;
		for (const std::string& layer : framing[k].viewport.layers)
		{
			if (layer.ends_with("-柱"))
				framingColumns.push_back(layer);
		}
		std::vector<std::string> columns;
		for (const std::string& layer : sheets[k].viewport.layers)
		{
			if (layer.ends_with("-柱"))
				columns.push_back(layer);
		}
		CHECK(columns == framingColumns);
	}
	// 耐力壁はその伏図レベルに立つものだけ（2-1 の柱壁伏図に 2±0 の耐力壁を混ぜない）。
	for (const std::string& layer : sheets[1].viewport.layers)
	{
		if (layer.ends_with("-耐力壁"))
			CHECK(layer.starts_with("2-1_"));
	}
	for (const std::string& layer : sheets[2].viewport.layers)
	{
		if (layer.ends_with("-耐力壁"))
			CHECK(layer.starts_with("2±0_"));
	}
}

TEST(SheetsStackFromTheBottomStory)
{
	// 伏図は下から積み上げる（ご要望。M46）: 基礎伏図 →（伏図レベルの順に）柱梁伏図 →
	// 同じ伏図レベルの柱壁伏図 → … → 母屋伏図。スキップフロアの 2 階は段ごとに
	// 床伏図・柱壁伏図が対で並ぶ。
	bool ok = false;
	const Model& model = fixture("スキップフロア_サンプル.ifc", ok);
	CHECK(ok);
	const std::vector<SheetCommand> sheets = buildSheetCommands(model);
	std::vector<std::string> titles;
	for (const SheetCommand& sheet : sheets)
	{
		if (sheet.kind != core::PlanKind::Moya)
			titles.push_back(sheet.title);
	}
	std::vector<std::string> expected = {"1階床伏図",
										 "1階柱壁伏図",
										 "2階床伏図（FL-872）",
										 "2階柱壁伏図（FL-872）",
										 "2階床伏図（FL-40）",
										 "2階柱壁伏図（FL-40）",
										 "2階小屋伏図（軒高-832）",
										 "2階小屋伏図（軒高-364）",
										 "2階小屋伏図（軒高±0）"};
	if (hasFoundation(model))
		expected.insert(expected.begin(), kFoundationSheetTitle);
	CHECK(titles == expected);
	// 母屋伏図は最後にまとめて並ぶ。
	bool moya = false;
	for (const SheetCommand& sheet : sheets)
	{
		if (sheet.kind == core::PlanKind::Moya)
			moya = true;
		else
			CHECK(!moya);
	}
	CHECK(moya);
}

TEST(SheetNumbersAreUniqueAndConsecutive)
{
	forEachFixture(failures,
				   [&](const std::string&, const Model& model)
				   {
					   const std::vector<SheetCommand> sheets = buildSheetCommands(model);
					   CHECK(!sheets.empty());

					   // 基礎がある文書は基礎伏図が先頭（番号 1）。無ければ柱梁伏図の 2 から始まる。
					   std::set<std::string> numbers;
					   int expected = hasFoundation(model) ? 1 : kFloorPlanStartNumber;
					   for (const SheetCommand& sheet : sheets)
					   {
						   CHECK(sheet.number == std::to_string(expected));
						   CHECK(!sheet.title.empty());
						   CHECK(!sheet.viewport.layers.empty());
						   numbers.insert(sheet.number);
						   ++expected;
					   }
					   CHECK(numbers.size() == sheets.size());
				   });
}

TEST(ViewportLayersExistAmongStoryLayers)
{
	// **伏図が映そうとするレイヤは必ず実在する**。ストーリが作るレイヤ名（＋通り芯・
	// 基礎ストーリの 4 枚・伏図記号レイヤ）に含まれない名前があれば、レイヤ名の規約が
	// どこかでずれている（命令はあるのにビューポートが空になる、という形の不具合を防ぐ
	// 関門）。**伏図記号レイヤ（"{to}-柱伏図記号"）はストーリが作らない独立レイヤ**で、
	// 通り芯 "共通" と同じく描画側（draw/ColumnMark）が用意するので、ここも通り芯と
	// 同じ扱いで既知の名前に追加する（規約を持つ parse/ColumnMark から引く）。
	forEachFixture(failures,
				   [&](const std::string&, const Model& model)
				   {
					   std::set<std::string> known = storyLayerNames(model);
					   known.insert(core::kGridLayer);
					   core::StoryCommand foundation;
					   if (buildFoundationStoryCommand(model, foundation))
					   {
						   for (const core::LevelCommand& level : foundation.levels)
							   known.insert(level.layer);
					   }
					   Context context(model);
					   for (const PlanMarkLayer& layer : collectPlanMarkLayers(
								collectColumnSpans(context.columns(), context.planLevels())))
						   known.insert(layer.layer);

					   for (const SheetCommand& sheet : buildSheetCommands(model))
					   {
						   for (const std::string& layer : sheet.viewport.layers)
							   CHECK(known.count(layer) == 1);
						   for (const std::string& layer : sheet.viewport.grayedLayers)
							   CHECK(known.count(layer) == 1);
					   }
				   });
}

// --- グラフィック凡例（M13） ------------------------------------------------

TEST(FoundationSheetLegendFollowsAnchorBolts)
{
	forEachFixture(failures,
				   [&](const std::string&, const Model& model)
				   {
					   const std::vector<SheetCommand> sheets = buildFoundationSheetCommands(model);
					   if (sheets.empty())
						   return;

					   // 凡例に並ぶのは基礎伏図に映るシンボル（＝アンカーボルト）なので、**1 本も
					   // 置かない文書では凡例そのものを作らない**（空の箱を図面に残さない）。
					   const bool expected = !buildAnchorBoltCommands(model).empty();
					   CHECK(sheets[0].legend.has_value() == expected);
				   });
}

TEST(FloorMoyaAndColumnWallSheetsAlwaysCarryLegend)
{
	forEachFixture(
		failures,
		[&](const std::string&, const Model& model)
		{
			// 柱梁伏図・母屋伏図は**必ず**凡例を載せる（何が並ぶかは凡例オブジェクト自身の
			// ソース定義が決めるので、解析側では中身の有無を判断できない）。命令が持つのは
			// 「凡例が有る」ことだけで、基礎伏図の凡例との違いも「どの伏図に載るか」しかない。
			for (const std::vector<SheetCommand>& sheets :
				 {buildFloorFramingSheetCommands(model), buildMoyaSheetCommands(model)})
			{
				for (const SheetCommand& sheet : sheets)
				{
					CHECK(sheet.legend.has_value());
				}
			}
			// 柱壁伏図は凡例を載せない（映るのは柱・耐力壁・通り芯だけで、並ぶシンボルが無い。M46）。
			for (const SheetCommand& sheet : buildColumnWallSheetCommands(model))
			{
				CHECK(!sheet.legend.has_value());
			}
		});
}

TEST(SheetCommandsAreDeterministic)
{
	forEachFixture(failures,
				   [&](const std::string&, const Model& model)
				   {
					   const std::vector<SheetCommand> first = buildSheetCommands(model);
					   const std::vector<SheetCommand> second = buildSheetCommands(model);
					   CHECK(first.size() == second.size());
					   for (std::size_t i = 0; i < first.size(); ++i)
					   {
						   CHECK(first[i].number == second[i].number);
						   CHECK(first[i].title == second[i].title);
						   CHECK(first[i].viewport.layers == second[i].viewport.layers);
						   CHECK(first[i].legend.has_value() == second[i].legend.has_value());
					   }
				   });
}

#endif // HOMESKZ_FIXTURES_DIR

TEST_MAIN();

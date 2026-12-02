//
//	ParseSummaryTests.cpp
//
//	IFC 読み取りサマリ（src/parse/Summary）の単体テスト。無 SDK のテストハーネスで走る
//	（CLAUDE.md「テスト方針」）。ダイアログ表示（SDK 依存）を切り離し、件数集計と文言
//	整形だけを検証する。フィクスチャのパスは CMake が HOMESKZ_FIXTURES_DIR で渡す。
//

#include "Fixtures.h"
#include "TestFramework.h"

#include "parse/Loader.h"
#include "parse/Summary.h"

#include "core/Document.h"
#include "core/ImportOptions.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

using namespace HomeskzIfcImport::parse;
using HomeskzIfcImport::core::Document;
using HomeskzIfcImport::core::DrawCounts;
using HomeskzIfcImport::core::ImportOptions;
using HomeskzIfcImport::core::SymbolRole;

namespace
{
	// counts の中から表示用 IFC 型名で件数を引く（見つからなければ最大値を返して
	// テストを明確に失敗させる）。
	std::size_t countOf(const IfcSummary& summary, const std::string& ifcType)
	{
		for (const IfcTypeCount& c : summary.counts)
			if (c.ifcType == ifcType)
				return c.count;
		return static_cast<std::size_t>(-1);
	}
} // namespace

// ---------------------------------------------------------------------------
// 合成モデルでの集計
// ---------------------------------------------------------------------------

TEST(summarize_model_counts_known_types)
{
	// 通り芯 2・柱 1・金物 1。ほかの主要型は 0 件でも counts に並ぶ（固定順）。
	std::string const text = "DATA;\n"
							 "#1=IFCGRIDAXIS('X1',#10,.T.);\n"
							 "#2=IFCGRIDAXIS('X2',#10,.T.);\n"
							 "#3=IFCCOLUMN('c',$,'STANDCOLUMN',$,$,$,$,$,$);\n"
							 "#4=IFCMECHANICALFASTENER('m',$,$,$,$,$,$,$,$);\n"
							 "ENDSEC;\n";
	Model const model = loadIfcFromText(text);
	IfcSummary const summary = summarizeModel(model);

	CHECK(summary.loaded);
	// 主要型は固定の 7 種すべてが並ぶ。
	CHECK_EQ(summary.counts.size(), static_cast<std::size_t>(7));
	CHECK_EQ(countOf(summary, "IfcGridAxis"), static_cast<std::size_t>(2));
	CHECK_EQ(countOf(summary, "IfcColumn"), static_cast<std::size_t>(1));
	CHECK_EQ(countOf(summary, "IfcMechanicalFastener"), static_cast<std::size_t>(1));
	// 出現しない型も 0 件で含まれる（表示が入力でブレない）。
	CHECK_EQ(countOf(summary, "IfcBeam"), static_cast<std::size_t>(0));
	CHECK_EQ(countOf(summary, "IfcFooting"), static_cast<std::size_t>(0));
	// エンティティ総数は 4。
	CHECK_EQ(summary.entityCount, static_cast<std::size_t>(4));
}

TEST(summarize_model_order_is_grid_first)
{
	// 表示順の先頭は通り芯（M1 が最初の縦切り）。決定的な並びであることを固定する。
	Model const model = loadIfcFromText("#1=IFCGRIDAXIS('X1',$,.T.);\n");
	IfcSummary const summary = summarizeModel(model);
	CHECK(!summary.counts.empty());
	CHECK_EQ(summary.counts.front().ifcType, std::string("IfcGridAxis"));
	CHECK_EQ(summary.counts.front().label, std::string("通り芯"));
}

// ---------------------------------------------------------------------------
// 文言整形
// ---------------------------------------------------------------------------

TEST(format_summary_lists_counts)
{
	Model const model = loadIfcFromText("#1=IFCGRIDAXIS('X1',$,.T.);\n"
										"#2=IFCGRIDAXIS('X2',$,.T.);\n"
										"#3=IFCGRIDAXIS('X3',$,.T.);\n");
	std::string const text = formatSummary(summarizeModel(model));

	// 日本語ラベル・IFC 型名・件数が本文に出る（「通り芯 (IfcGridAxis): 3」）。
	CHECK(text.find("通り芯") != std::string::npos);
	CHECK(text.find("IfcGridAxis") != std::string::npos);
	CHECK(text.find("(IfcGridAxis): 3") != std::string::npos);
	CHECK(text.find("エンティティ総数: 3") != std::string::npos);
}

TEST(format_summary_reports_load_failure)
{
	// 読み込めなかったサマリ（loaded=false）は失敗メッセージになる。
	IfcSummary const failed; // 既定は loaded=false
	std::string const text = formatSummary(failed);
	CHECK(text.find("読み込めませんでした") != std::string::npos);
}

// ---------------------------------------------------------------------------
// 実フィクスチャ
// ---------------------------------------------------------------------------

TEST(summarize_ifc_reads_fixture)
{
	std::string const path = HomeskzIfcTests::fixturePath("minimal_grid.ifc");
	IfcSummary const summary = summarizeIfc(path);

	CHECK(summary.loaded);
	// minimal_grid.ifc は通り芯 3・階 1（LoaderTests と同じ既知の内訳）。
	CHECK_EQ(countOf(summary, "IfcGridAxis"), static_cast<std::size_t>(3));
	CHECK_EQ(countOf(summary, "IfcBuildingStorey"), static_cast<std::size_t>(1));
	CHECK(summary.entityCount > 0);
}

TEST(summarize_ifc_missing_file_reports_not_loaded)
{
	IfcSummary const summary = summarizeIfc(HomeskzIfcTests::fixturePath("does_not_exist.ifc"));
	CHECK(!summary.loaded);
	CHECK(summary.counts.empty());
	CHECK(formatSummary(summary).find("読み込めませんでした") != std::string::npos);
}

// ---------------------------------------------------------------------------
// インポート完了ダイアログの本文（M15「完了文言の集約」／M19「短い完了・厚いログ」）
// ---------------------------------------------------------------------------

namespace
{
	// 横架材 3 本・柱 2 本だけを持つ最小の命令セット。中身は参照しないので既定値のままでよい
	// （formatImportResult が読むのは**件数**だけ）。
	Document sampleDocument()
	{
		Document document;
		document.members.resize(3);
		document.columns.resize(2);
		return document;
	}

	// 全要素に 1 件ずつ入れた命令セット。**要素表（Summary.cpp の kElements）を端から端まで
	// 通す**ために使う——要素を追加したときに表へ書き忘れると、下の 2 つのケースが失敗する。
	Document fullDocument()
	{
		Document document;
		document.stories.resize(1);
		document.grids.resize(1);
		document.walls.resize(1);
		document.wallJoins.resize(1);
		document.slabs.resize(1);
		document.floors.resize(1);
		document.members.resize(1);
		document.columns.resize(1);
		document.rafters.resize(1);
		document.roofs.resize(1);
		document.anchorBolts.resize(1);
		document.floorPosts.resize(1);
		document.fireBraces.resize(1);
		document.joints.resize(1);
		document.splices.resize(1);
		document.columnMarks.resize(1);
		document.shearWalls.resize(1);
		document.sheets.resize(1);
		document.sections.resize(1);
		return document;
	}

	// fullDocument をすべて描画できた場合の件数。
	DrawCounts fullCounts()
	{
		DrawCounts counts;
		counts.valid = true;
		counts.stories = 1;
		counts.grids = 1;
		counts.walls = 1;
		counts.wallJoins = 1;
		counts.slabs = 1;
		counts.floors = 1;
		counts.members = 1;
		counts.columns = 1;
		counts.rafters = 1;
		counts.roofs = 1;
		counts.anchorBolts = 1;
		counts.floorPosts = 1;
		counts.fireBraces = 1;
		counts.joints = 1;
		counts.splices = 1;
		counts.columnMarks = 1;
		counts.shearWalls = 1;
		counts.sheets = 1;
		counts.sections = 1;
		return counts;
	}
} // namespace

TEST(format_import_result_is_short_and_names_the_file)
{
	// **完了ダイアログは短く保つ**（M19）。読むのは「どのファイルを・成功したのか・
	// 問題はあったのか」の 3 つで、**件数も所要時間も要素ごとの内訳もログにある**。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;

	std::string const text = formatImportResult(sampleDocument(), counts, "安藤邸.ifc");

	CHECK(text.find("取り込みが完了しました。") != std::string::npos);
	CHECK(text.find("ファイル: 安藤邸.ifc") != std::string::npos);
	// **件数も所要時間も要素の行も出さない**（どれもログにある）。
	CHECK(text.find("描いたもの") == std::string::npos);
	CHECK(text.find("所要") == std::string::npos);
	CHECK(text.find("横架材") == std::string::npos);
	CHECK(text.find("柱:") == std::string::npos);
	// ログの場所も出さない（ログ自身の見出しが持つ）。
	CHECK(text.find("ログ: ") == std::string::npos);
	// 問題が無いのだから、ログの確認を促す案内も出さない。
	CHECK(text.find("ログを表示") == std::string::npos);
}

TEST(format_import_result_flags_a_shortfall_as_a_problem)
{
	// 命令はあるのに描画できなかったなら「うまくいかなかったところがある」と言い、
	// 内訳（どの要素が何本足りないか）はログへ送る。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 0;

	std::string const text = formatImportResult(sampleDocument(), counts);

	CHECK(text.find("うまくいかなかったところがあります") != std::string::npos);
	CHECK(text.find("くわしい内訳と原因はログにあります") != std::string::npos);
	// 何件描画できたかはログで読む（ダイアログには出さない）。
	CHECK(text.find("3/5") == std::string::npos);
}

TEST(format_import_result_flags_draw_diagnostics_as_a_problem)
{
	// 件数が揃っていても描画側が異常を記録したなら「問題あり」。**平常の記録（notes）は
	// 問題にしない**——毎回出るものを問題にすると、ダイアログが常に「問題あり」になる。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;
	counts.diagnostics = "横架材: 断面が入りませんでした";
	CHECK(formatImportResult(sampleDocument(), counts).find("うまくいかなかった") !=
		  std::string::npos);

	DrawCounts quiet;
	quiet.valid = true;
	quiet.members = 3;
	quiet.columns = 2;
	quiet.notes = "伏図の割り付け（mm）: 用紙 594×420";
	CHECK(formatImportResult(sampleDocument(), quiet).find("取り込みが完了しました") !=
		  std::string::npos);
	// 記録はダイアログには出さない（ログにだけ出る）。
	CHECK(formatImportResult(sampleDocument(), quiet).find("割り付け") == std::string::npos);
}

TEST(format_import_result_tells_to_update_viewports_only_when_drawings_were_made)
{
	// 図を 1 枚でも作ったなら、**取り込み直後の伏図・軸組図は 1 回の「更新」が要る**ことを
	// 必ず伝える（誤った描画結果を断りなく見せないため）。
	// 理由: VW はレイヤを高さの降順で描画するので、床仕上げ天端が構造天端より上にある以上、
	// そのままでは床が柱・梁を覆う。並べた重ね順は図面には入っていて、更新すればそちらで
	// 再描画される（SDK リファレンス Findings「Layers and Stories」）。
	DrawCounts drawn;
	drawn.valid = true;
	drawn.sheets = 1;
	CHECK(formatImportResult(sampleDocument(), drawn).find("1 回「更新」") != std::string::npos);

	DrawCounts sections;
	sections.valid = true;
	sections.sections = 1;
	CHECK(formatImportResult(sampleDocument(), sections).find("1 回「更新」") != std::string::npos);

	// 図を 1 枚も作っていない取り込みでは出さない（関係のない案内で埋めない）。
	DrawCounts none;
	none.valid = true;
	none.members = 3;
	none.columns = 2;
	CHECK(formatImportResult(sampleDocument(), none).find("1 回「更新」") == std::string::npos);
}

TEST(format_import_result_reports_cancel)
{
	// 中止は「最後まで描画されなくて当然」なので、問題あり扱いにしない（原因を探しに行かせない）。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 1;
	counts.cancelled = true;

	std::string const text = formatImportResult(sampleDocument(), counts);

	CHECK(text.find("キャンセルされたため、途中で中断しました") != std::string::npos);
	CHECK(text.find("うまくいかなかった") == std::string::npos);
}

TEST(format_import_result_warns_only_when_undo_falls_short)
{
	// **1 回で戻せるなら何も書かない**——メニューの「取り消し」が機能するのは当たり前で、書くと
	// かえって読む量が増える。戻せない／一部しか戻らないのは当然ではないので伝える
	// （間違えたときの戻し方が変わる。判断材料は描画側が置く。core::DrawCounts）。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;

	// (1) undo イベントを張れた＝1 回で戻せる。断りは要らない。
	counts.undoArmed = true;
	CHECK(formatImportResult(sampleDocument(), counts).find("取り消し") == std::string::npos);

	// (2) 取り込み前から在ったレイヤへも描画した＝その分は戻らない。
	counts.undoPartial = true;
	CHECK(formatImportResult(sampleDocument(), counts).find("新しく作ったレイヤの分だけ") !=
		  std::string::npos);

	// (3) そもそも張れなかった＝戻せない。保存せずに閉じるしかない。
	counts.undoArmed = false;
	counts.undoPartial = false;
	CHECK(formatImportResult(sampleDocument(), counts).find("「取り消し」では戻せません") !=
		  std::string::npos);

	// 何も描画していないとき（命令が 0 件）は取り消しの話をしない。
	DrawCounts empty;
	empty.valid = true;
	CHECK(formatImportResult(Document{}, empty).find("取り消し") == std::string::npos);
}

TEST(format_log_result_always_records_how_far_undo_reaches)
{
	// **ログには常に残す**——ダイアログから除いた「1 回で戻せる」も、後から
	// 「戻せたはずでは」を確かめるときの手掛かりになる。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;
	counts.undoArmed = true;

	CHECK(formatLogResult(sampleDocument(), counts, 1.0).find("取り消し: 「取り消し」1 回で") !=
		  std::string::npos);
}

TEST(format_import_result_reports_invalid_document)
{
	// 検証に落ちたときは何も描画していないので、件数は並べず理由だけを返す。
	DrawCounts const counts; // 既定は valid=false
	std::string const text = formatImportResult(sampleDocument(), counts);

	CHECK(text.find("検証に通らなかった") != std::string::npos);
	CHECK(text.find("描いたもの") == std::string::npos);
}

TEST(format_import_result_reports_empty_document)
{
	// 命令が 1 件も無ければ「見つかりませんでした」。検証自体は空の Document でも通る。
	DrawCounts counts;
	counts.valid = true;
	std::string const text = formatImportResult(Document{}, counts);

	CHECK(text.find("見つかりませんでした") != std::string::npos);
	// 「ホームズ君の IFC か」を疑う場面なので、ここでもログへ誘導する
	// （何を探して何が無かったのかはログにしか無い）。
	CHECK(text.find("ログを表示") != std::string::npos);
}

TEST(import_outcome_classifies_the_run)
{
	// **ダイアログもログも同じ判断を使う**ので、「成功と言いながらログには問題が並ぶ」
	// という食い違いが起きない。ここでその判断そのものを固定する。
	DrawCounts success;
	success.valid = true;
	success.members = 3;
	success.columns = 2;
	CHECK(importOutcome(sampleDocument(), success).status == ImportStatus::Success);
	CHECK_EQ(importOutcome(sampleDocument(), success).placed, static_cast<std::size_t>(5));
	CHECK_EQ(importOutcome(sampleDocument(), success).commands, static_cast<std::size_t>(5));

	DrawCounts warning = success;
	warning.columns = 1;
	CHECK(importOutcome(sampleDocument(), warning).status == ImportStatus::Warning);

	// 中止は Warning より優先（最後まで描画されないのが当たり前だから）。
	DrawCounts cancelled = warning;
	cancelled.cancelled = true;
	CHECK(importOutcome(sampleDocument(), cancelled).status == ImportStatus::Cancelled);

	DrawCounts const invalid; // valid=false
	CHECK(importOutcome(sampleDocument(), invalid).status == ImportStatus::Invalid);

	DrawCounts empty;
	empty.valid = true;
	CHECK(importOutcome(Document{}, empty).status == ImportStatus::Empty);
}

TEST(document_command_count_sums_every_element_list)
{
	// **要素を追加したときに数え漏らさない**ための検査。Document の各リストに 1 件ずつ
	// 入れたら、総数はリストの数と一致しなければならない（kElements の網羅性を固定する）。
	CHECK_EQ(documentCommandCount(fullDocument()), static_cast<std::size_t>(19));
	CHECK_EQ(documentCommandCount(Document{}), static_cast<std::size_t>(0));
}

// ---------------------------------------------------------------------------
// 診断ログの本文（M19「短い完了・厚いログ」）
// ---------------------------------------------------------------------------

TEST(format_log_header_names_the_build_time_and_file)
{
	// 報告に貼られたログから最初に知りたいのは「どのリビジョンを・いつ・どのファイルに
	// 対して動かしたか」。その 3 つが必ず頭に並ぶ。
	BuildInfo build;
	build.plugin = "min-nano_structureDev";
	build.channel = "dev";
	build.commit = "1a2b3c4";
	build.branch = "claude/example";
	build.platform = "macOS";

	std::string const text = formatLogHeader(build, "/Users/x/安藤邸.ifc", 12876543ULL,
											 "2026-08-29 14:03:21", "/tmp/min-nano_structure.log");

	CHECK(text.find("日時: 2026-08-29 14:03:21") != std::string::npos);
	CHECK(text.find("min-nano_structureDev") != std::string::npos);
	CHECK(text.find("dev") != std::string::npos);
	CHECK(text.find("commit 1a2b3c4") != std::string::npos);
	CHECK(text.find("branch claude/example") != std::string::npos);
	CHECK(text.find("macOS") != std::string::npos);
	// 対象は**フルパス**（同じ名前の IFC を版ごとに持つのが普通なので名前だけでは足りない）。
	CHECK(text.find("対象: /Users/x/安藤邸.ifc") != std::string::npos);
	CHECK(text.find("12.3 MB") != std::string::npos);
	// **ログの置き場所はログ自身が持つ**（ダイアログには出さない。M19）。
	CHECK(text.find("ログ: /tmp/min-nano_structure.log") != std::string::npos);
}

TEST(format_log_header_says_when_there_is_no_log_file)
{
	// 一時ディレクトリへ書けなかったとき。**省略せずに書けなかったと出す**——場所を出さないと、
	// 存在しないファイルを探させてしまう。本文はダイアログのログ欄に出ているので、そこを
	// コピーすればよいと伝える。
	std::string const text = formatLogHeader(BuildInfo{}, "a.ifc", 0, "2026-08-29 14:03:21");
	CHECK(text.find("ログ: （ファイルへは書けませんでした") != std::string::npos);
}

TEST(format_log_header_scales_the_file_size)
{
	// 大きさは桁に合わせて読める形にする（「12876543 バイト」では大小が把握できない）。
	CHECK(formatLogHeader(BuildInfo{}, "a.ifc", 3ULL * 1024ULL * 1024ULL, "").find("3.0 MB") !=
		  std::string::npos);
	CHECK(formatLogHeader(BuildInfo{}, "a.ifc", 2048ULL, "").find("2.0 KB") != std::string::npos);
	CHECK(formatLogHeader(BuildInfo{}, "a.ifc", 512ULL, "").find("512 バイト") !=
		  std::string::npos);
}

TEST(format_log_header_fills_unknown_fields)
{
	// ビルドの素性が分からなくても行は省略しない（「無い」ことも情報なので書き出す）。
	std::string const text = formatLogHeader(BuildInfo{}, "", 0, "");
	CHECK(text.find("日時: 不明") != std::string::npos);
	CHECK(text.find("ビルド: 不明") != std::string::npos);
	CHECK(text.find("対象: 不明") != std::string::npos);
	// 大きさが分からないときは括弧ごと出さない。
	CHECK(text.find("（0") == std::string::npos);
}

TEST(format_log_result_lists_every_element_and_the_verdict)
{
	// 表（kElements）の**全行**を通し、表示名と助数詞をここで固定する。要素を追加したときに
	// 表へ書き忘れれば document_command_count のケースが、ラベルや助数詞を取り違えれば
	// このケースが失敗する。**完了ダイアログから除いた内訳はここにある。**
	std::string const text = formatLogResult(fullDocument(), fullCounts(), 71.4);

	CHECK(text.find("結果: 成功") != std::string::npos);
	CHECK(text.find("所要: 1 分 11 秒") != std::string::npos);
	CHECK(text.find("描いたもの: 19 件") != std::string::npos);
	CHECK(text.find("ストーリ: 1 層") != std::string::npos);
	CHECK(text.find("通り芯: 1 本") != std::string::npos);
	CHECK(text.find("立上り: 1 本") != std::string::npos);
	CHECK(text.find("壁結合: 1 箇所") != std::string::npos);
	CHECK(text.find("底盤: 1 枚") != std::string::npos);
	CHECK(text.find("床: 1 枚") != std::string::npos);
	CHECK(text.find("横架材: 1 本") != std::string::npos);
	CHECK(text.find("柱: 1 本") != std::string::npos);
	CHECK(text.find("垂木: 1 本") != std::string::npos);
	CHECK(text.find("野地板: 1 枚") != std::string::npos);
	CHECK(text.find("アンカーボルト: 1 本") != std::string::npos);
	CHECK(text.find("床束: 1 本") != std::string::npos);
	CHECK(text.find("火打: 1 本") != std::string::npos);
	CHECK(text.find("仕口: 1 箇所") != std::string::npos);
	CHECK(text.find("継手: 1 箇所") != std::string::npos);
	CHECK(text.find("柱記号: 1 個") != std::string::npos);
	CHECK(text.find("耐力壁: 1 枚") != std::string::npos);
	CHECK(text.find("伏図: 1 枚") != std::string::npos);
	CHECK(text.find("軸組図: 1 枚") != std::string::npos);
	// 並びは draw/ExecuteDocument のディスパッチ順（ストーリが先頭・軸組図が末尾）。
	CHECK(text.find("ストーリ: 1 層") < text.find("軸組図: 1 枚"));
}

TEST(element_rows_return_the_table_as_numbers)
{
	// 内訳を**整形せずに**返す口（elementRows）。表（kElements）の全行を同じ順で返し、命令の
	// 無い要素も行を省かない——数字を値で受け取る側（今後の CLI の ifc_summary）が、行の
	// 有無ではなく 0 で「解析で 0 件」を読めるように。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 2;
	counts.columns = 2;
	const std::vector<ElementRow> rows = elementRows(sampleDocument(), counts);

	CHECK_EQ(rows.size(), std::size_t{21});
	CHECK_EQ(rows.front().label, std::string("ストーリ"));
	CHECK_EQ(rows.front().unit, std::string("層"));
	CHECK_EQ(rows.front().commands, std::size_t{0});
	CHECK_EQ(rows.back().label, std::string("レベル記号"));

	const auto find = [&rows](const std::string& label)
	{ return std::ranges::find(rows, label, &ElementRow::label); };
	const auto members = find("横架材");
	CHECK(members != rows.end());
	if (members != rows.end())
	{
		CHECK_EQ(members->unit, std::string("本"));
		CHECK_EQ(members->commands, std::size_t{3});
		CHECK_EQ(members->placed, std::size_t{2}); // 描画できなかった 1 本は差で分かる
	}
	const auto columns = find("柱");
	CHECK(columns != rows.end());
	if (columns != rows.end())
	{
		CHECK_EQ(columns->commands, std::size_t{2});
		CHECK_EQ(columns->placed, std::size_t{2});
	}
	// 並びは formatLogResult の内訳と同じ（横架材が柱より先）。
	CHECK(members < columns);
}

TEST(format_log_result_shows_shortfall_notes_and_records)
{
	// 描画できなかった分は「描画できた数/命令数」で、原因（注意）と平常の記録（記録）は
	// 見出しを分けて並べる——前者だけが「問題あり」の根拠になるから。
	DrawCounts counts; // 件数はすべて 0 のまま
	counts.valid = true;
	counts.diagnostics = "柱: 断面が入りませんでした";
	counts.notes = "伏図の割り付け（mm）: 用紙 594×420";

	std::string const text = formatLogResult(fullDocument(), counts, 0.0);

	CHECK(text.find("結果: 問題あり") != std::string::npos);
	CHECK(text.find("ストーリ: 0/1 層") != std::string::npos);
	CHECK(text.find("軸組図: 0/1 枚") != std::string::npos);
	CHECK(text.find("アンカーボルト: 0/1 本") != std::string::npos);
	CHECK(text.find("注意:\n  柱: 断面が入りませんでした") != std::string::npos);
	CHECK(text.find("記録:\n  伏図の割り付け") != std::string::npos);
	// 所要が分からない（0）ときは行ごと出さない。
	CHECK(text.find("所要:") == std::string::npos);
}

TEST(format_log_result_reports_an_empty_document)
{
	// 取り込める要素が 1 つも無かった取り込み（ホームズ君以外の IFC・空のファイル）。
	// 内訳は無いが、**結末はログにも残す**——報告で「何も起きなかった」と言われたときに、
	// 解析まで進んで 0 件だったのか、その手前で止まったのかを分けられる。
	DrawCounts counts;
	counts.valid = true;
	std::string const text = formatLogResult(Document{}, counts, 0.5);
	CHECK(text.find("結果: 対象なし") != std::string::npos);
	CHECK(text.find("描いたもの: 0 件") != std::string::npos);
	CHECK(text.find("所要: 0.5 秒") != std::string::npos);
	CHECK(text.find("内訳:") == std::string::npos);
}

TEST(format_log_result_indents_multi_line_notes)
{
	// 描画側の説明は要素ごとに 1 行ずつ積まれる（draw/ExecuteDocument）。ログでは 2 字
	// 下げて並べ、**空行は除く**（積み方の都合で混じっても箇条書きが崩れない）。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;
	counts.diagnostics = "1 行目\n\n2 行目";

	std::string const text = formatLogResult(sampleDocument(), counts, 1.0);
	CHECK(text.find("注意:\n  1 行目\n  2 行目\n") != std::string::npos);
}

TEST(format_log_result_folds_long_records_under_their_heading)
{
	// 描画側の記録は 1 件を 1 行に詰めて返す。幅を超える行は「見出し:」の下へ項目を
	// 1 段下げて並べ、**括弧の中の " / " では分けない**。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;
	counts.notes = "伏図の割り付け（mm）: 用紙 420×297 / 印刷可能 420×297 / 凡例 22 / "
				   "建物 12610×10790 → 用紙上 252×216 / 縮尺 1/50 / 余白 四辺 0"
				   "（SDK は値を書いた / シートレイヤ 420×297）。2 文目の補足です。\n"
				   "短い記録: そのまま";

	std::string const text = formatLogResult(sampleDocument(), counts, 1.0);
	CHECK(text.find("記録:\n"
					"  伏図の割り付け（mm）:\n"
					"    用紙 420×297\n"
					"    印刷可能 420×297\n"
					"    凡例 22\n"
					"    建物 12610×10790 → 用紙上 252×216\n"
					"    縮尺 1/50\n"
					"    余白 四辺 0（SDK は値を書いた / シートレイヤ 420×297）。\n"
					"    2 文目の補足です。\n"
					"  短い記録: そのまま\n") != std::string::npos);
}

TEST(format_log_result_splits_long_items_at_commas)
{
	// " / " で分けてもなお長い項目（検算のパラメータの羅列）は ", " でも分ける。
	DrawCounts counts;
	counts.valid = true;
	counts.members = 3;
	counts.columns = 2;
	std::string params;
	for (int i = 0; i < 12; ++i)
		params += (i == 0 ? "" : ", ") + std::string("Param") + std::to_string(i) + "(説明)=100";
	counts.notes = "柱の実測（取り込み後）: 測れた 2 本 / 1 本目 " + params;

	std::string const text = formatLogResult(sampleDocument(), counts, 1.0);
	CHECK(text.find("  柱の実測（取り込み後）:\n    測れた 2 本\n    1 本目 Param0(説明)=100\n"
					"    Param1(説明)=100\n") != std::string::npos);
	CHECK(text.find("    Param11(説明)=100\n") != std::string::npos);
}

TEST(fold_record_lines_folds_long_records)
{
	// 字下げは付けず、空行は除く。
	const std::string folded = foldRecordLines(
		"\n短い: そのまま\n\n長い記録: " + std::string(60, 'a') + " / " + std::string(60, 'b'));
	CHECK_EQ(folded, "短い: そのまま\n長い記録:\n  " + std::string(60, 'a') + "\n  " +
						 std::string(60, 'b'));
}

TEST(format_log_result_reports_cancel_and_invalid)
{
	DrawCounts cancelled;
	cancelled.valid = true;
	cancelled.members = 1;
	cancelled.cancelled = true;
	CHECK(formatLogResult(sampleDocument(), cancelled, 1.0).find("結果: 中断（キャンセル）") !=
		  std::string::npos);

	DrawCounts const invalid; // valid=false
	std::string const text = formatLogResult(sampleDocument(), invalid, 1.0);
	CHECK(text.find("結果: 失敗") != std::string::npos);
	// 何も描画していないので内訳は並べない。
	CHECK(text.find("横架材") == std::string::npos);
}

TEST(format_import_error_includes_detail)
{
	// 例外の説明はそのまま本文へ載せる（ネイティブの異常は再現条件が分からなくなりがちで、
	// ここで捨てるとユーザーからは「黙って止まった」としか見えない）。
	std::string const text = formatImportError("bad_alloc");
	CHECK(text.find("予期しないエラー") != std::string::npos);
	CHECK(text.find("詳細: bad_alloc") != std::string::npos);
}

TEST(format_import_error_without_detail_says_unknown)
{
	// std::exception ですらないものを受けたときは説明が無い（catch(...)）。
	std::string const text = formatImportError("");
	CHECK(text.find("詳細: 原因不明") != std::string::npos);
}

TEST(format_import_error_names_the_file_and_points_at_the_log)
{
	// ログの最終行の直後が原因箇所（core/Trace.h）。場所はログ自身の見出しにあるので、
	// ここでは「ログを見てください」とファイル名だけを言う。
	std::string const text = formatImportError("bad_alloc", "安藤邸.ifc");
	CHECK(text.find("ファイル: 安藤邸.ifc") != std::string::npos);
	CHECK(text.find("どこまで進んでいたかはログにあります") != std::string::npos);
	CHECK(text.find("ログ: ") == std::string::npos);
}

TEST(format_import_options_lists_every_role_and_marks_the_defaults)
{
	// ログの見出しの次に置く 1 段落。「シンボルが 1 つも置かれない」の切り分けは
	// まずここを読むところから始まるので、**全役割が必ず並ぶ**。
	ImportOptions options;
	options.setSymbol(SymbolRole::FloorPost, "床束_大");
	std::string const text = formatImportOptions(options);

	CHECK(text.find("設定: 配置するシンボル") != std::string::npos);
	// 差し替えた行は名前だけ、変更していない行は「（既定）」付き。
	CHECK(text.find("床束: 床束_大") != std::string::npos);
	CHECK(text.find("床束: 床束_大（既定）") == std::string::npos);
	CHECK(text.find("仕口: 仕口（既定）") != std::string::npos);
	// M28 図面枠は役割の表に載らないので、末尾に 1 行だけ追加される。既定は「置かない」。
	CHECK(text.find("図面枠スタイル: 置かない") != std::string::npos);
	// M31 寸法も同じく末尾に 1 行。既定は「入れない」。
	CHECK(text.find("寸法規格: 入れない") != std::string::npos);
	// M34 軸組図から外す通りも末尾に 1 行。既定は「なし」（すべて描画する）。
	CHECK(text.find("軸組図から外す通り: なし") != std::string::npos);
	// 伏図のまとめ方も末尾に 1 行。既定は「まとめない」。
	CHECK(text.find("伏図のまとめ方: まとめない") != std::string::npos);
	// 垂木の断面も末尾に 1 行。既定は 45×45。
	CHECK(text.find("垂木の断面: 45×45 mm（既定）") != std::string::npos);
	// 役割の数 ＋ 図面枠・寸法・伏図のまとめ方・外す通り・垂木の断面の 5 行だけ行がある
	// （見出しの 1 行を加えた数）。
	CHECK_EQ(std::ranges::count(text, '\n'),
			 std::ptrdiff_t(HomeskzIfcImport::core::kSymbolRoleCount) + 5);
}

TEST(format_import_options_lists_the_merged_plan_levels)
{
	// 前のレベルとまとめる高さは、階と高さで 1 行に並ぶ（「伏図の枚数が思ったのと違う」の
	// 切り分けは、この行を読むところから始まる）。
	ImportOptions options;
	options.setMergeWithPrevious(HomeskzIfcImport::core::PlanLevelKey{1, 3531}, true);
	options.setMergeWithPrevious(HomeskzIfcImport::core::PlanLevelKey{2, 6374}, true);
	std::string const text = formatImportOptions(options);

	CHECK(text.find("伏図のまとめ方: 2番目の階の GL+3531 を前のレベルとまとめる / "
					"3番目の階の GL+6374 を前のレベルとまとめる") != std::string::npos);
	CHECK(text.find("まとめない") == std::string::npos);
}

TEST(format_import_options_names_the_chosen_title_block_style)
{
	// 図面枠を置く設定なら、当てるスタイル名がそのまま出る（「枠が出ない」の切り分けは
	// まずこの行と、描画側の「図面枠:」の行を突き合わせるところから始まる）。
	ImportOptions options;
	options.setTitleBlockStyle("名無し建築士事務所");
	std::string const text = formatImportOptions(options);

	CHECK(text.find("図面枠スタイル: 名無し建築士事務所") != std::string::npos);
	CHECK(text.find("図面枠スタイル: 置かない") == std::string::npos);
}

TEST(format_import_options_names_the_chosen_dimension_style)
{
	ImportOptions options;
	options.setDimensionStandard("構造図 寸法");
	std::string const text = formatImportOptions(options);

	CHECK(text.find("寸法規格: 構造図 寸法") != std::string::npos);
	CHECK(text.find("寸法規格: 入れない") == std::string::npos);
}

TEST(format_import_options_lists_the_skipped_sections_in_name_order)
{
	// 除外した通りは名前順に並ぶ（選んだ順に依らない）。
	ImportOptions options;
	options.setSkippedSections({"Y2", "X1"});
	std::string const text = formatImportOptions(options);

	CHECK(text.find("軸組図から外す通り: X1, Y2") != std::string::npos);
	CHECK(text.find("軸組図から外す通り: なし") == std::string::npos);
}

TEST(format_import_options_names_the_rafter_size)
{
	// 既定のままなら「（既定）」を添える。
	std::string const defaults = formatImportOptions(ImportOptions{});
	CHECK(defaults.find("垂木の断面: 45×45 mm（既定）") != std::string::npos);

	ImportOptions options;
	options.setRafterSize(60.5, 90.0);
	std::string const text = formatImportOptions(options);
	CHECK(text.find("垂木の断面: 60.5×90 mm") != std::string::npos);
	CHECK(text.find("（既定）", text.find("垂木の断面")) == std::string::npos);
}

TEST(format_import_options_says_which_roles_are_skipped)
{
	// 取り込まない役割は名前の代わりに「取り込まない」。名前を出すと「その名前で置いた
	// はずなのに図面に無い」と読み違えさせる。
	ImportOptions options;
	options.setEnabled(SymbolRole::FireBrace, false);
	std::string const text = formatImportOptions(options);

	CHECK(text.find("火打: 取り込まない") != std::string::npos);
	CHECK(text.find("火打: 鋼製火打") == std::string::npos);
	CHECK(text.find("仕口: 仕口（既定）") != std::string::npos);
}

TEST_MAIN();

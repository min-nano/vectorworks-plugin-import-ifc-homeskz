//
//	CliRoutines.h
//
//	**CLI（vw2026）へ公開するツールの表と、成否の JSON。** 殻（Extensions/ExtCliLibrary）が
//	この表からプラグインライブラリルーチンを登録し、本体（parse/CliTools）が成否の JSON を
//	組み立てる。設計は docs/dev-notes/design/cli-provider.md、規約の真実は cli 側の
//	`docs/plugin/interop.md`（提供者の規約）。
//
//	【SDK にも core にも依存しない】殻は `MinNanoStructureCore` をリンクしない（CLAUDE.md
//	「破ってはならない決めごと」7）ので、殻と本体の両方が使うものはヘッダだけで完結させる。
//	型の値は SDK の `EPluginLibraryArgType` の値をそのまま書き、殻が `static_assert` で SDK の
//	定数と一致することを確かめる（ExtCliLibrary.cpp）。
//
//	【cli-tools.json と一致させる】cli は呼ぶたびに Vectorworks に登録されたシグネチャを読み、
//	配布 zip の直下の `cli-tools.json`（リポジトリの `resources/cli-tools.json`）の記述と照合して、
//	一致しなければ呼ばない。食い違いを実機で初めて知ることにならないよう、この表と記述の一致を
//	tests/CliToolsTests.cpp が確かめる。**ツールを足すときは、この表・`cli-tools.json`・殻の
//	振り分け・本体の境界の関数を同時に直す**（殻が変わるので Vectorworks の再起動が要る）。
//

#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace HomeskzIfcImport::cli
{
	// SDK の `EPluginLibraryArgType` の値（Kernel/API/MiniCadCallBacks.h）。殻が static_assert で
	// 一致を確かめる。表に使う型だけを置く。
	inline constexpr short kArgLongVar = 4;
	inline constexpr short kArgString = 18;
	inline constexpr short kArgStringVar = 19;

	// 引数 1 つ。typeName は cli-tools.json に書く SDK の定数名（テストが記述と照合する）。
	struct Param
	{
		const char* name;
		short type;
		const char* typeName;
	};

	inline constexpr Param kParamEnd{nullptr, 0, nullptr};

	// ルーチン 1 つ。**戻り値は持たない**（成否は出力の `status` で返す。cli の規約「成否」）。
	// params は `name == nullptr` で終わる。
	inline constexpr std::size_t kMaxParams = 11;
	struct Routine
	{
		const char* tool; // cli-tools.json の name（cli からは `<フォルダ名>.<tool>`）
		const char* routine;	 // 登録する名前（SFunctionDef::fName）
		const char* description; // 登録の説明（VectorScript の関数一覧に出る）
		std::array<Param, kMaxParams + 1> params;
	};

	// 登録の名前は `MinNanoStructure_<ツール>`。Universal のルーチンの名前は Python の `vs` の
	// 属性になるので Python の識別子とし、接頭辞で他のプラグイン・内蔵の関数と重ならないように
	// する（Findings「Plug-in Interop」「名前と scope の決め方」）。**接頭辞はプラグインを改名
	// しても変えない**（名前空間 HomeskzIfcImport と同じく内部の綴り）。
	//
	// **表の並びが殻の振り分けの添字になる**（Vectorworks は Execute に関数名ではなく表の添字を
	// 渡す）。並べ替えるときは ExtCliLibrary.cpp の振り分けも直す。
	enum RoutineIndex : std::size_t
	{
		kIfcSummary = 0,
		kImportIfc = 1,
		kRoutineCount = 2,
	};

	inline constexpr std::array<Routine, kRoutineCount> kRoutines = {{
		{"ifc_summary",
		 "MinNanoStructure_IfcSummary",
		 "ホームズ君 IFC を解析し、要素ごとの命令数を JSON で返す（図面に触れない）",
		 {{{"ifc", kArgString, "kStringArgType"},
		   {"summary", kArgStringVar, "kStringVarArgType"},
		   {"status", kArgStringVar, "kStringVarArgType"},
		   kParamEnd}}},
		{"import_ifc",
		 "MinNanoStructure_ImportIfc",
		 "ホームズ君 IFC を前面の図面へダイアログなしで取り込む",
		 {{{"ifc", kArgString, "kStringArgType"},
		   {"settings", kArgString, "kStringArgType"},
		   {"drawn", kArgLongVar, "kLongVarArgType"},
		   {"log", kArgStringVar, "kStringVarArgType"},
		   {"status", kArgStringVar, "kStringVarArgType"},
		   kParamEnd}}},
	}};

	// 引数の数（終端を含まない）。
	constexpr std::size_t paramCount(const Routine& routine)
	{
		std::size_t n = 0;
		while (n < kMaxParams && routine.params[n].name != nullptr)
			++n;
		return n;
	}

	// 出力の型か（入力の欄だけを読み、出力の欄は読まない。cli の規約「提供者の義務」）。
	constexpr bool isOutput(short type)
	{
		return type == kArgStringVar || type == kArgLongVar;
	}

	// 成否を書く欄。**どのツールも最後の引数**（`status`）。
	constexpr std::size_t statusIndex(const Routine& routine)
	{
		return paramCount(routine) - 1;
	}

	// -----------------------------------------------------------------------
	// 成否の JSON（cli の規約「成否」）。成功は `{"ok":true}` のみ。失敗は
	// `{"ok":false,"code":…,"error":…,"detail":{"reason":…}}`。code は `invalid_args`（引数の
	// 誤り）か `internal`（その他）。reason は機械が読む短い綴り。
	//
	// **殻もここを使う**（本体を確保できない・引数の型が違うときに殻が書く）ので、core/Json に
	// 頼らずにここで書き出す。

	// JSON の文字列リテラル（引用符を含む）。制御文字は \u00XX にする。UTF-8 の多バイト文字は
	// そのまま通す（JSON は UTF-8 をそのまま許す）。
	inline std::string jsonString(std::string_view text)
	{
		constexpr std::string_view kHex = "0123456789abcdef";
		std::string out;
		out.reserve(text.size() + 2);
		out.push_back('"');
		for (const char c : text)
		{
			const auto byte = static_cast<unsigned char>(c);
			switch (c)
			{
			case '"':
				out += "\\\"";
				break;
			case '\\':
				out += "\\\\";
				break;
			case '\n':
				out += "\\n";
				break;
			case '\r':
				out += "\\r";
				break;
			case '\t':
				out += "\\t";
				break;
			default:
				if (byte < 0x20)
				{
					out += "\\u00";
					out.push_back(kHex[byte >> 4]);
					out.push_back(kHex[byte & 0x0f]);
				}
				else
				{
					out.push_back(c);
				}
				break;
			}
		}
		out.push_back('"');
		return out;
		// 閉じ括弧は例外が出たときの後始末（out の破棄）にしか通らず、テストでは通らない
		// （gcov の "====="。parse/ShearWall.cpp と同じ）。
	} // GCOVR_EXCL_LINE

	inline std::string statusOk()
	{
		return R"({"ok":true})";
	}

	inline std::string statusError(std::string_view code, std::string_view error,
								   std::string_view reason)
	{
		return std::string(R"({"ok":false,"code":)") + jsonString(code) + R"(,"error":)" +
			   jsonString(error) + R"(,"detail":{"reason":)" + jsonString(reason) + "}}";
	}
} // namespace HomeskzIfcImport::cli

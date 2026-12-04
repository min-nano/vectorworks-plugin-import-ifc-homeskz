//
//	Extensions/ExtCliLibrary.cpp
//
//	CLI（vw2026）へ公開するツールの登録と取り次ぎ（意図は ExtCliLibrary.h 参照）。
//

#include "PluginPrefix.h"
#include "BuildConfig.h"
#include "Extensions/ExtCliLibrary.h"

#include "CliRoutines.h"
#include "PayloadSession.h"

#include <array>
#include <cstddef>
#include <string>

namespace HomeskzIfcImport
{
	namespace
	{
		// 表（src/CliRoutines.h）は SDK を include しないので、型の値を SDK の定数と照合する。
		// 食い違えば登録したシグネチャが cli-tools.json の記述と合わなくなる。
		static_assert(cli::kArgLongVar == kLongVarArgType);
		static_assert(cli::kArgString == kStringArgType);
		static_assert(cli::kArgStringVar == kStringVarArgType);
		static_assert(cli::kMaxParams == static_cast<std::size_t>(kMaxPluginLibraryArgs));

		// 登録する関数の表。**`fName == nullptr` で終端する**（VWExtensionVSFunctions が数える）。
		// 関数ローカル static で持つ理由は ExtColumnMark の parametricDef と同じ（名前空間スコープの
		// 初期化子から SDK の非ローカル static を参照しない）。
		const SFunctionDef* libraryDef()
		{
			static const std::array<SFunctionDef, cli::kRoutineCount + 1> defs = []
			{
				std::array<SFunctionDef, cli::kRoutineCount + 1> out{};
				for (std::size_t i = 0; i < cli::kRoutineCount; ++i)
				{
					const cli::Routine& routine = cli::kRoutines[i];
					SFunctionDef& def = out[i];
					def.fName = routine.routine;
					def.fCategory = PLUGIN_VWR_ID;
					def.fDescription = routine.description;
					def.fVersion = 1;
					def.fScope = static_cast<Sint8>(kVLIBScopeUniversal);
					def.fHasReturnValue = false;
					for (std::size_t p = 0; p < cli::paramCount(routine); ++p)
					{
						def.fParams[p].fName = routine.params[p].name;
						def.fParams[p].fType =
							static_cast<EPluginLibraryArgType>(routine.params[p].type);
					}
				}
				// 最後の要素は値初期化のまま（fName == nullptr）で終端になる。
				return out;
			}();
			return defs.data();
		}

		// TXString → UTF-8（`operator const char*` が UTF-8 を返す）。
		std::string Utf8(const TXString& text)
		{
			const char* p = static_cast<const char*>(text);
			return p != nullptr ? std::string(p) : std::string();
		}

		// 出力の欄へ書く。**argType を先に立ててから値を書く**（文字列の出力の欄は setter が
		// argType を立てない。Findings「Plug-in Interop」「argType は setter が立てる」）。
		void WriteString(PluginLibraryArg& slot, const std::string& text)
		{
			slot.argType = kStringVarArgType;
			slot.strValue = TXString(text.c_str());
		}

		void WriteLong(PluginLibraryArg& slot, int value)
		{
			slot.argType = kLongVarArgType;
			// 値は SDK の C の構造体（PluginLibraryArg）の無名の共用体にあり、型は直前の argType で
			// 示す（Vectorworks はその argType で読む）。共用体を避ける手段が無いので、この行だけ
			// 規則を無効にする。
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access)
			slot.longValue = static_cast<Sint32>(value);
		}

		// 入力の欄が登録の型か。違えば読まずに status へ書く理由を返す（空なら全て一致）。
		std::string CheckInputTypes(const PluginLibraryArgTable& table, const cli::Routine& routine)
		{
			for (std::size_t i = 0; i < cli::paramCount(routine); ++i)
			{
				const cli::Param& param = routine.params[i];
				if (cli::isOutput(param.type))
					continue;
				if (static_cast<short>(table.args[i].argType) != param.type)
				{
					return std::string("引数 ") + param.name + " の型が登録と違います（" +
						   param.typeName + " で渡してください。受け取った型の値 " +
						   std::to_string(static_cast<int>(table.args[i].argType)) + "）";
				}
			}
			return {};
		}

		void RunIfcSummary(PluginLibraryArgTable& table, const PayloadUse& use)
		{
			const std::string ifc = Utf8(table.args[0].strValue);
			std::string summary;
			std::string status;
			std::string error;
			if (!use->cliIfcSummary(ifc, summary, status, error))
				status = cli::statusError("internal", error, "payload_error");
			WriteString(table.args[1], summary);
			WriteString(table.args[2], status);
		}

		void RunImportIfc(PluginLibraryArgTable& table, const PayloadUse& use)
		{
			const std::string ifc = Utf8(table.args[0].strValue);
			const std::string settings = Utf8(table.args[1].strValue);
			int drawn = 0;
			std::string log;
			std::string status;
			std::string error;
			if (!use->cliImportIfc(ifc, settings, drawn, log, status, error))
				status = cli::statusError("internal", error, "payload_error");
			WriteLong(table.args[2], drawn);
			WriteString(table.args[3], log);
			WriteString(table.args[4], status);
		}
	} // namespace

	// --------------------------------------------------------------------------
	// NOLINT: IMPLEMENT_VWVSFunctionsExtension は SDK のマクロで、展開の中に clang-tidy が
	// const を求める `static VWIID iid` がある（マクロ側のコード）。
	// NOLINTBEGIN(misc-const-correctness)
	// UUID: a0c6ea08-19d2-4ba6-8fea-f1890cc665d5
	IMPLEMENT_VWVSFunctionsExtension(
		/*Extension class*/ CExtCliLibrary,
		/*Event sink*/ CCliLibrary_EventSink,
		/*Universal name*/ kCliLibraryUniversalName,
		/*Version*/ 1,
		/*UUID*/ 0xa0c6ea08, 0x19d2, 0x4ba6, 0x8f, 0xea, 0xf1, 0x89, 0x0c, 0xc6, 0x65, 0xd5);
	// NOLINTEND(misc-const-correctness)

	// --------------------------------------------------------------------------
	void CCliLibraryRoutine::DispatchRoutine(Sint32 routineSelector,
											 VWPluginLibraryArgTable& argTable)
	{
		// **添字は表の添字。** 範囲の外は何もせずに戻る（表の外を読まない）。
		if (routineSelector < 0 || static_cast<std::size_t>(routineSelector) >= cli::kRoutineCount)
			return;
		PluginLibraryArgTable* const table = argTable;
		if (table == nullptr)
			return;
		const cli::Routine& routine = cli::kRoutines[static_cast<std::size_t>(routineSelector)];
		PluginLibraryArg& status = table->args[cli::statusIndex(routine)];

		try
		{
			const std::string mismatch = CheckInputTypes(*table, routine);
			if (!mismatch.empty())
			{
				WriteString(status, cli::statusError("internal", mismatch, "argument_type"));
				return;
			}

			// 本体を確保する（必要なら新しいものへ入れ替える。PayloadSession.h）。
			const PayloadUse use;
			if (!use.ok())
			{
				WriteString(status,
							cli::statusError("internal", "本体を読み込めません: " + use.error(),
											 "payload_unavailable"));
				return;
			}

			switch (routineSelector)
			{
			case cli::kIfcSummary:
				RunIfcSummary(*table, use);
				break;
			case cli::kImportIfc:
				RunImportIfc(*table, use);
				break;
			default:
				break;
			}
		}
		catch (...)
		{
			// **例外を Vectorworks へ戻さない。** 書き込みでも例外が出うる（メモリ不足）ので、
			// それも捕捉して諦める。
			//
			// NOLINTBEGIN(bugprone-empty-catch): 書き込みを諦めて戻るのが**この場所では正しい**
			// 振る舞い（Vectorworks のコールバックの中で、失敗を伝える先は status の欄しか無く、
			// その書き込みが失敗している）。例外の握り潰しを禁じる規則をここだけ無効にする。
			try
			{
				WriteString(status, cli::statusError("internal", "ツールの実行が例外で中断しました",
													 "exception"));
			}
			catch (...)
			{
			}
			// NOLINTEND(bugprone-empty-catch)
		}
	}

	// --------------------------------------------------------------------------
	CCliLibrary_EventSink::CCliLibrary_EventSink(IVWUnknown* parent)
		: VWVSFunctions_EventSink(parent)
	{
		// isLocalMemory = true: この受け口と一緒に delete される。
		this->AddRoutine(SDK_NEW CCliLibraryRoutine, true);
	}

	CCliLibrary_EventSink::~CCliLibrary_EventSink() = default;

	// --------------------------------------------------------------------------
	CExtCliLibrary::CExtCliLibrary(CallBackPtr cbp) : VWExtensionVSFunctions(cbp, libraryDef()) {}

	CExtCliLibrary::~CExtCliLibrary() = default;

	Uint32 CExtCliLibrary::Initialize()
	{
		return VectorWorks::Extension::kExtensionVSFunctionsInitFlag_DontOpenResource;
	}

	void CExtCliLibrary::InitRoutines() {}
} // namespace HomeskzIfcImport

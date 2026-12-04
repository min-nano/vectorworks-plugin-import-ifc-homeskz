//
//	Extensions/ExtCliLibrary.h
//
//	**CLI（vw2026）へ公開するツールの登録。** src/CliRoutines.h の表の 1 行につき 1 つの
//	プラグインライブラリルーチン（VectorScript から見れば関数ライブラリの関数）を登録し、
//	呼ばれたら本体（ペイロード）へ取り次ぐ。cli は `ISDK::CallPluginLibrary` で名前を指定して
//	呼ぶ。設計は docs/dev-notes/design/cli-provider.md、規約の真実は cli 側の
//	`docs/plugin/interop.md`（提供者の規約）。
//
//	【殻に置く理由】Vectorworks は `plugin_module_main` で受け取った登録の番地を保持し続けるので、
//	読み込み直す本体には置けない（[Findings「Plug-in Interop」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Interop.md)
//	「呼ばれる側を C++ で提供する」）。**ここでするのは登録と取り次ぎだけ**で、ツールの実装は
//	本体（parse/CliTools・draw/CliImport）にある。
//
//	【登録の決めごと】
//	  * `fScope` は `kVLIBScopeUniversal`（SDKOnly・NemetschekOnly は `CallPluginLibrary` から
//	    呼べない。Findings「呼べるかは提供側の scope 次第」）。
//	  * 戻り値は持たない（`fHasReturnValue = false`）。成否は最後の出力 `status` で返す。
//	  * `Initialize()` は `kExtensionVSFunctionsInitFlag_DontOpenResource` を返す（関数の定義は
//	    コードの表が持つので、`.vwr` の VLIB リソースを要らない）。
//
//	【取り次ぎの決めごと】（cli の規約「提供者の義務」）
//	  * **`Execute` の添字（表の添字）の範囲を確かめる**（VWFC の振り分けのマクロは上限を見ない）。
//	  * **入力の欄の `argType` を確かめてから読む。** Universal のルーチンは VectorScript・Python
//	    からも呼ばれ、Vectorworks は型を照合しない。違えば読まずに `status` へ `internal`
//	    （reason `argument_type`）を書く。**出力の欄は読まない**（初期化されていないことがある）。
//	  * 本体を確保できなければ `status` へ `internal`（reason `payload_unavailable`）を書く。
//	  * **例外を外へ出さない**（モジュールと Vectorworks のフレームを越えて巻き戻るため）。
//

#pragma once

#include "PluginPrefix.h"

#include "VWFC/PluginSupport/VWExtensionVSFunctions.h"

namespace HomeskzIfcImport
{
	using namespace VWFC::PluginSupport;

	// 拡張機能のユニバーサル名。**ルーチンの名前（MinNanoStructure_…）とは別のもの**で、
	// 拡張機能そのものの同一性（docs/development/identifiers.md）。
	constexpr const char* kCliLibraryUniversalName = "CExtCliLibrary_MinNanoStructure";

	// 呼ばれたルーチンを本体へ取り次ぐ。Vectorworks は関数名ではなく表の添字で呼ぶ。
	class CCliLibraryRoutine : public VWPluginLibraryRoutine
	{
	public:
		void DispatchRoutine(Sint32 routineSelector, VWPluginLibraryArgTable& argTable) override;
	};

	// 呼び出しの受け口。ルーチンはコンストラクタで登録する（基底の Execute が登録済みの
	// ルーチンへ振り分ける）。
	class CCliLibrary_EventSink : public VWVSFunctions_EventSink
	{
	public:
		explicit CCliLibrary_EventSink(IVWUnknown* parent);
		~CCliLibrary_EventSink() override;
	};

	// 拡張そのもの（ModuleMain が REGISTER_Extension で登録する）。
	class CExtCliLibrary : public VWExtensionVSFunctions
	{
		DEFINE_VWVSFunctionsExtension;

	public:
		explicit CExtCliLibrary(CallBackPtr cbp);
		~CExtCliLibrary() override;

		// `.vwr` の VLIB リソースを開かせない（上記）。基底（VWExtensionVSFunctions）で public
		// なので、可視性を揃える。
		Uint32 Initialize() override;

	protected:
		// ルーチンは受け口のコンストラクタで登録する（上記）。
		void InitRoutines() override;
	};
} // namespace HomeskzIfcImport

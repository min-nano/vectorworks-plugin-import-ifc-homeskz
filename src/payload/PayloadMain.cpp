//
//	payload/PayloadMain.cpp
//
//	**本体（ペイロード）の入口。** ここが持っているのは「殻から呼ばれたものを、中の実装へ
//	取り次ぐ」処理だけ。実処理は draw::runImportCommand（本番の取り込み）と
//	draw::recalculate*（PIO のリセット）にある。
//	メニュー・PIO の登録と自動アップデートは殻の側（そちらはめったに変わらない＝再起動も
//	めったに要らない）。
//
//	Vectorworks はこのモジュールを知らない——読み込むのは殻（src/PayloadHost.cpp）で、
//	境界は C の ABI（src/PayloadAbi.h）。だから**アンロードして、置き換えて、再読み込み
//	できる**＝プラグインのアップデートに Vectorworks の再起動が要らない。
//
//	【SDK をどう使えるようにするか】gSDK / gCBP / gVWMM は静的ライブラリ（libVWSDK.a /
//	VWSDK.lib）が持つ**モジュールごとのグローバル**である。このモジュールは自分の複製を
//	持っているので、読み込んだだけでは全部 nil のまま。殻が受け取った CallBackPtr を受け取って
//	::GS_InitializeVCOM へ渡すと、そこで設定される——通常のプラグインの plugin_module_main が
//	行っているのと同じことを、必要な値を外から受け取って行う形
//	（[SDK リファレンス「プラグインモジュールの読み込みと入れ替え」](https://github.com/min-nano/vectorworks-developer-sdk-reference/blob/main/Findings/Plug-in%20Modules.md)
//	で実測済み）。
//
//	【境界を越えさせないもの】例外（すべてここで捕捉する）、C++ のオブジェクト、アンロード
//	した後も使われる文字列（返す const char* は殻がその場で複製する約束）。
//

#include "PluginPrefix.h"

#include "BuildConfig.h"
#include "PayloadAbi.h"
#include "PayloadHostHolder.h"
#include "CliRoutines.h"
#include "draw/CliImport.h"
#include "draw/ColumnMarkPio.h"
#include "draw/HostServices.h"
#include "draw/ImportCommand.h"
#include "draw/ShearWallPio.h"
#include "parse/CliTools.h"

#include "core/Immortal.h"

#include <exception>
#include <string>
#include <vector>

namespace
{
	using namespace HomeskzIfcImport;

	// **殻から渡されたものは、ポインタで持たずに複製する。** そうしないと、殻の load から
	// 戻った時点で無効なポインタを持つことになる（理由と異常終了の仕方は PayloadHostHolder.h）。
	payload::HostHolder gHost;
	bool gPayloadReady = false;

	// CLI のツールが返す文字列の置き場。**次に本体を呼ぶまで有効**（殻がその場で複製する。
	// src/PayloadAbi.h）。
	struct CliOutputs
	{
		std::string summary;
		std::string log;
		std::string status;
	};

	// **プロセスの終了時に破棄されない置き場所に置く**（core/Immortal.h）。殻は終了時にも
	// vw_payload_shutdown を呼び、そこでこれを空にする。名前空間スコープの変数にしておくと、
	// その時点で既に破棄されていて、解放済みの領域を解放し直す（issue #237）。
	CliOutputs& cliOutputs()
	{
		return core::immortal<CliOutputs>();
	}

	const char* NonNull(const char* text)
	{
		return text != nullptr ? text : "";
	}

	// `ifc_summary` の解析が想定外の例外で中断したことを、成否の JSON（`internal`・
	// `exception`）で返す。**例外を成否の JSON にするのはこの境界だけ**（parse/CliTools.h）。
	// 文言の組み立てでも例外が出うる（メモリ不足）ので、そのときは呼び出しが失敗したとだけ返す
	// （殻が `payload_error` として返す）。
	int CliSummaryException(const char** outSummary, const char** outStatus, const char* what)
	{
		if (outSummary == nullptr || outStatus == nullptr)
			return kVwPayloadErrAbi;
		try
		{
			std::string error = "IFC の解析が例外で中断しました";
			if (what != nullptr)
				error += std::string(": ") + what;
			cliOutputs() = CliOutputs{std::string(), std::string(),
									  cli::statusError("internal", error, "exception")};
			*outSummary = cliOutputs().summary.c_str();
			*outStatus = cliOutputs().status.c_str();
			return kVwPayloadOk;
		}
		catch (...)
		{
			return kVwPayloadErrException;
		}
	}
} // namespace

// ---------------------------------------------------------------------------
// **SDK の静的ライブラリをリンクするモジュールが必ず定義しなければならない 2 つ。**
// どちらも libVWSDK.a / VWSDK.lib の中から参照されるので、Vectorworks にプラグインとして
// 登録されないこのモジュールでも要る（無いとリンクで未解決になる。SDK リファレンス
// 「プラグインモジュールの読み込みと入れ替え」）。

// ① GS_InitializeVCOM がこれを呼ぶ（Include/VectorworksSDK.h の注記どおり）。
extern "C" Sint32 GS_EXTERNAL_ENTRY plugin_module_ver()
{
	return SDK_VERSION;
}

// ② リソース（.vwr）の識別子。TXResStr / TXLegacyResource / GS_GetLayoutFromRsrc から
//    参照される。**このモジュールは .vwr を持たない**（メニュー名・PIO 名・パラメータ名の
//    文字列はすべて殻の側が登録に使うもの）が、リンクを通すために定義だけ要る。値は殻と
//    同じものにしておく。
const char* DefaultPluginVWRIdentifier()
{
	return PLUGIN_VWR_ID;
}

// ---------------------------------------------------------------------------
// ここから下が殻との境界（src/PayloadAbi.h）。**例外を外へ出さない。**

VW_PAYLOAD_EXPORT unsigned int vw_payload_abi_version()
{
	return VW_PAYLOAD_ABI_VERSION;
}

VW_PAYLOAD_EXPORT int vw_payload_init(const VwPayloadHost* host)
{
	try
	{
		// **受け取ってその場で複製する**（版と大きさの確認も入れ物の側で行う）。以降、殻から
		// 渡された記憶域には二度とアクセスしない。
		const int adopted = gHost.adopt(host);
		if (adopted != kVwPayloadOk)
			return adopted;

		// **ここが要点。** 自分の側の gSDK / gCBP / gVWMM を設定する。
		const VCOMError err = ::GS_InitializeVCOM(gHost.callbacks());
		if (err != kVCOMError_NoError)
		{
			gHost.forget();
			return kVwPayloadErrVcom;
		}
		if (gSDK == nil)
		{
			gHost.forget();
			return kVwPayloadErrVcom;
		}

		// **殻から借りた機能を本体の中へ登録する**（draw/HostServices.h）。借りるのは同梱
		// スクリプトの実行だけで、本体からは実行できない——同梱物の場所が要るが、本体が
		// 読み込まれるのは一時ディレクトリの複製だから。
		// **複製して保持する**のは境界の決めごとどおり（PayloadHostHolder.h）。
		draw::HostServices services;
		if (gHost.canRunScripts())
		{
			services.runScript = [](const std::string& baseName,
									const std::vector<std::string>& args, std::string& out)
			{ return gHost.runScript(baseName, args, out); };
		}
		draw::setHostServices(services);

		gPayloadReady = true;
		return kVwPayloadOk;
	}
	catch (...)
	{
		gHost.forget();
		gPayloadReady = false;
		return kVwPayloadErrException;
	}
}

VW_PAYLOAD_EXPORT int vw_payload_info(VwPayloadInfo* out)
{
	try
	{
		// **init の前でも答える。** 殻は「読み込んだものが何か」を先に示せたほうがよい
		// （ABI が合わずに破棄するときも、何を破棄したのか表示できる）。返す const char* は
		// 静的な文字列リテラルなので、アンロードするまで有効である。
		if (out == nullptr || out->size < sizeof(VwPayloadInfo))
			return kVwPayloadErrAbi;
		out->commit = VW_BUILD_VERSION;
		out->branch = VW_BUILD_BRANCH;
		return kVwPayloadOk;
	}
	catch (...)
	{
		return kVwPayloadErrException;
	}
}

VW_PAYLOAD_EXPORT int vw_payload_run_import()
{
	try
	{
		if (!gPayloadReady || gSDK == nil)
			return kVwPayloadErrNotInit;
		// 取り込みは自分の中で例外を捕捉し、ユーザーへはダイアログで表示する
		// （draw/ImportRun.cpp）。ここは**境界の最後の防御**として、そこで漏れたものを
		// 捕捉するだけ。
		draw::runImportCommand();
		return kVwPayloadOk;
	}
	catch (...)
	{
		return kVwPayloadErrException;
	}
}

VW_PAYLOAD_EXPORT int vw_payload_recalculate(unsigned int kind, void* objectHandle, int* outEvent)
{
	try
	{
		if (outEvent == nullptr)
			return kVwPayloadErrAbi;
		// kObjectEventNoErr は VWFC::PluginSupport にあり、ここは大域スコープなので
		// 修飾して参照する（draw/ColumnMarkPio.h の注記と同じ理由）。
		*outEvent = VWFC::PluginSupport::kObjectEventNoErr;
		if (!gPayloadReady || gSDK == nil)
			return kVwPayloadErrNotInit;

		// MCObjectHandle は境界を void* で受け渡す（src/PayloadAbi.h「SDK を include しない」）。
		auto* const object = reinterpret_cast<MCObjectHandle>(objectHandle);
		switch (kind)
		{
		case kVwPayloadPioColumnMark:
			*outEvent = draw::recalculateColumnMark(object);
			return kVwPayloadOk;
		case kVwPayloadPioShearWall:
			*outEvent = draw::recalculateShearWall(object);
			return kVwPayloadOk;
		default:
			// 殻のほうが新しく、こちらの知らない PIO を要求してきた。**描画せずに正常
			// 終了として返す**（殻は kObjectEventNoErr を返し、既に描画してあるものを
			// 消さない）。
			return kVwPayloadErrUnknownId;
		}
	}
	catch (...)
	{
		return kVwPayloadErrException;
	}
}

// CLI（vw2026）へ公開するツール（src/CliRoutines.h・docs/dev-notes/design/cli-provider.md）。
// **ツールの失敗（引数の誤り・図面が無い）は kVwPayloadOk のまま outStatus で返す。** 戻り値が
// それ以外になるのは、呼べなかった（init の前・引数の欄が無い）か、ここで例外を捕捉したときだけ。
VW_PAYLOAD_EXPORT int vw_payload_cli_ifc_summary(const char* ifc, const char** outSummary,
												 const char** outStatus)
{
	try
	{
		if (outSummary == nullptr || outStatus == nullptr)
			return kVwPayloadErrAbi;
		*outSummary = "";
		*outStatus = "";
		if (!gPayloadReady)
			return kVwPayloadErrNotInit;
		// 解析だけなので SDK を呼ばない（parse/CliTools）。
		const parse::CliSummary result = parse::cliIfcSummary(NonNull(ifc));
		cliOutputs() = CliOutputs{result.summary, std::string(), result.status};
		*outSummary = cliOutputs().summary.c_str();
		*outStatus = cliOutputs().status.c_str();
		return kVwPayloadOk;
	}
	catch (const std::exception& error)
	{
		return CliSummaryException(outSummary, outStatus, error.what());
	}
	catch (...)
	{
		return CliSummaryException(outSummary, outStatus, nullptr);
	}
}

VW_PAYLOAD_EXPORT int vw_payload_cli_import_ifc(const char* ifc, const char* settings,
												int* outDrawn, const char** outLog,
												const char** outStatus)
{
	try
	{
		if (outDrawn == nullptr || outLog == nullptr || outStatus == nullptr)
			return kVwPayloadErrAbi;
		*outDrawn = 0;
		*outLog = "";
		*outStatus = "";
		if (!gPayloadReady || gSDK == nil)
			return kVwPayloadErrNotInit;
		const draw::CliImportResult result = draw::runCliImport(NonNull(ifc), NonNull(settings));
		cliOutputs() = CliOutputs{std::string(), result.log, result.status};
		*outDrawn = result.drawn;
		*outLog = cliOutputs().log.c_str();
		*outStatus = cliOutputs().status.c_str();
		return kVwPayloadOk;
	}
	catch (...)
	{
		return kVwPayloadErrException;
	}
}

VW_PAYLOAD_EXPORT void vw_payload_shutdown()
{
	// アンロードする直前に殻が呼ぶ。**殻へ渡したものを手放す**のがここの役割——このモジュールの
	// 番地を保持されたままアンロードすると、次にアクセスした瞬間に異常終了する。
	gPayloadReady = false;
	cliOutputs() = CliOutputs{};
	// 殻から借りたものを手放す（このモジュールの番地も、殻の番地も持ち越さない）。
	draw::clearHostServices();
	gHost.forget();
}

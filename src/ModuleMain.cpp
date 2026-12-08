//
//	ModuleMain.cpp
//
//	Main entry point for the Vectorworks plug-in module. Vectorworks loads the
//	built .vwlibrary and calls plugin_module_main to register the extensions it
//	provides.
//

#include "PluginPrefix.h"
#include "BuildConfig.h"
#include "Extensions/ExtCliLibrary.h"
#include "Extensions/ExtColumnMark.h"
#include "Extensions/ExtShearWall.h"
#include "Extensions/ExtMenu.h"
#include "Extensions/ExtUpdateMenu.h"
#include "PayloadSession.h"

// Identifier used by Vectorworks to locate this plug-in's resources (.vwr) at
// run time. Must match the base name of the packaged .vwr ("min-nano-ifc-import.vwr",
// the same for the release and the prerelease builds). See BuildConfig.h.
const char* DefaultPluginVWRIdentifier()
{
	return PLUGIN_VWR_ID;
}

//------------------------------------------------------------------
// Report the SDK version this plug-in was compiled against so Vectorworks can
// decide whether it is safe to load.
extern "C" Sint32 GS_EXTERNAL_ENTRY plugin_module_ver()
{
	return SDK_VERSION;
}

//------------------------------------------------------------------
// Module entry point.
// More info: https://github.com/Vectorworks/developer-sdk/blob/main/Info/Plug-in%20Module.md
// (The old developer.vectorworks.net wiki has been retired; the SDK docs now
// live in the Vectorworks/developer-sdk repository — see docs/development/sdk-docs.md.)
//
extern "C" Sint32 GS_EXTERNAL_ENTRY plugin_module_main(Sint32 action, void* moduleInfo,
													   const VWIID& iid,
													   IVWUnknown*& inOutInterface, CallBackPtr cbp)
{
	// Initialize the VCOM (Vectorworks Component Object Model) mechanism.
	::GS_InitializeVCOM(cbp);

	// CallBackPtr を記録しておき、本体（ペイロード）を読み込むときに渡して初期化させる
	// （src/PayloadAbi.h / src/PayloadSession.h）。
	// **本体にも同じ CallBackPtr が要る。** gSDK / gCBP は SDK の静的ライブラリが持つ
	// モジュールごとのグローバルなので、殻が初期化しても本体の側は空のまま。**殻と本体を
	// 分けていることが、アップデートに Vectorworks の再起動を不要にしている要点である。**
	HomeskzIfcImport::RememberSdkCallbacks(cbp);

	// **ここでアップデートの確認はしない。** 確認の入口は
	//   * メニューコマンド「アップデータを確認」（Extensions/ExtUpdateMenu.h）
	//   * 取り込みコマンドの先頭（Extensions/ExtMenu.cpp）
	// の 2 つである（src/Updater.h「いつ確認するか」）。
	//
	// 以前は起動時（この関数の中）で自動的に実行していた。それをやめられたのは、プラグインが
	// **殻と本体**に分かれて、本体だけの更新なら再起動が要らなくなったため
	// （src/PayloadAbi.h）。起動のたびに確認する必要が無くなったうえ、起動を待たせず、
	// **確認したいときに実行できる**ほうが自然である。加えて、ここで実行していたために
	// 再起動を Vectorworks 自身に要求できなかった（読み込み中は終了できない）という制約も、
	// 同時に解消されている（src/Updater.cpp の Restart）。

	Sint32 reply = 0L;

	using namespace VWFC::PluginSupport;

	// Register the IFC import menu command extension.
	REGISTER_Extension<HomeskzIfcImport::CExtMenuImportIfc>(
		GROUPID_ExtensionMenu, action, moduleInfo, iid, inOutInterface, cbp, reply);

	// M12 柱・小屋束の記号 PIO。メニューコマンドと同じモジュールに同梱する
	// （別プラグインにしない。Extensions/ExtColumnMark.h 冒頭）。
	REGISTER_Extension<HomeskzIfcImport::CExtColumnMark>(
		GROUPID_ExtensionParametric, action, moduleInfo, iid, inOutInterface, cbp, reply);

	// M19 耐力壁（筋かい・面材）の PIO。柱記号と同じく同じモジュールへ同梱する
	// （Extensions/ExtShearWall.h 冒頭）。
	REGISTER_Extension<HomeskzIfcImport::CExtShearWall>(
		GROUPID_ExtensionParametric, action, moduleInfo, iid, inOutInterface, cbp, reply);

	// 「アップデータを確認」コマンド。起動時の自動確認をやめた代わりの入口
	// （Extensions/ExtUpdateMenu.h）。
	REGISTER_Extension<HomeskzIfcImport::CExtMenuCheckUpdate>(
		GROUPID_ExtensionMenu, action, moduleInfo, iid, inOutInterface, cbp, reply);

	// CLI（vw2026）へ公開するツールのプラグインライブラリルーチン（Extensions/ExtCliLibrary.h）。
	// cli のプラグインが `CallPluginLibrary` で名前を指定して呼ぶ。登録は殻でしかできない
	// （Vectorworks が番地を保持し続けるため）。
	REGISTER_Extension<HomeskzIfcImport::CExtCliLibrary>(
		VectorWorks::Extension::GROUPID_ExtensionVSFunctions, action, moduleInfo, iid,
		inOutInterface, cbp, reply);

	return reply;
}

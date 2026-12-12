//
//	UpdaterFlow.cpp
//
//	The two update flows, written against IUpdaterHost (UpdaterHost.h) instead of
//	the SDK. This file includes NO Vectorworks header, so it compiles and runs on
//	a plain toolchain and is linked into both the plug-in and the unit tests. All
//	decisions delegate to the pure helpers in UpdaterParse.h; all side effects go
//	through the injected host.
//
//	**いつ実行されるか。**
//	  * メニューコマンド「アップデータを確認」……… UpdateCheckKind::Manual
//	  * 取り込みコマンドに付随して ……………… UpdateCheckKind::Silent
//	の入口から呼ばれる。異なるのは**どの場面で利用者へ表示するか**だけで（UpdaterHost.h の
//	UpdateCheckKind）、更新があるときの流れ——インストールして、要るなら再起動——は同じで
//	ある。以前は Vectorworks の起動時
//	（プラグインの読み込み中）に 1 度きり実行していた。
//

#include "UpdaterHost.h"
#include "UpdaterParse.h"

#include <string>
#include <vector>

using namespace HomeskzIfcImport::UpdaterParse;

namespace HomeskzIfcImport
{
	namespace
	{
		// 配布物の名前（＝インストール先のフォルダ名・アセット名）と、利用者に表示する名前。
		// **この 2 つは別物**——前者はファイル名なので ASCII、後者はプラグインの名前。
		// 配布物の名前はリリースとプレリリースで同じ（プラグインは 1 つ。src/BuildConfig.h）。
		constexpr const char* kPluginName = "min-nano-ifc-import";
		constexpr const char* kStableDisplayName = "みんなの IFC 取り込み";

		// **cli で更新するときに渡す min-nano のレジストリの URL**（末尾に `<cli>.json` を付ける。
		// 2026 は `vw2026.json`、2025 は `vw2025.json`）。本プラグインは cli の既定のレジストリには
		// 載っておらず、こちらにだけあるので、`--registry` を付けないと cli は名前を見つけられない
		// （`in no registry`。issue #243）。cli はインストールの記録に渡された URL を文字列のまま残し、
		// 更新では同一の文字列を要求するので、インストールの案内（docs/user-guide/install.md）と
		// 一字一句同じ URL にする（cli の docs/registry.md「min-nano のレジストリ」。URL は変えない）。
		constexpr const char* kMinNanoRegistryBase =
			"https://raw.githubusercontent.com/min-nano/vectorworks-plugin-command-line-interface/"
			"main/registry/";

		// Run the bundled installer for one plug-in via the host. Returns true on
		// success; fills errorOut with the script's message (or a fallback) on
		// failure. The "could not start" wording is kept here, next to the flow,
		// rather than in the host.
		bool Install(IUpdaterHost& host, const std::string& url, const std::string& name,
					 std::string& installedShellIdOut, std::string& errorOut)
		{
			std::string out;
			installedShellIdOut.clear();
			if (!host.RunScript({"do-install", url, name}, out))
			{
				errorOut = "アップデータを起動できませんでした。";
				return false;
			}
			if (InstallReportedOk(out))
			{
				// インストールしたビルドの殻の ID。**「再起動が要るか」はこれで決まる**
				// （UpdaterParse.h）。古いスクリプトはこの行を出力しないので空になり、
				// そのときは安全側＝再起動を尋ねる側として扱う。
				installedShellIdOut = InstalledShellId(out);
				return true;
			}

			errorOut = InstallErrorText(out, "インストールに失敗しました。");
			return false;
		}

		// ビルドを利用者に表示するときの名前。**ブランチ名があればそれ**——リリースの表示名
		// （name）は "Dev: <branch> (<sha>)" なので、コミットを並べると同じものが 2 度
		// 表示される。branch はこの列を出力しない古い同梱スクリプトでは空になるので、そのときは
		// 表示名で代用する（UpdaterParse.h の DevBuild）。
		std::string DevBuildLabel(const DevBuild& b)
		{
			return b.branch.empty() ? b.name : b.branch;
		}

		// **いまインストールされているビルドの表記は 1 か所で定める**（開発版の流れは 3 か所で
		// これを表示する——「ほかに選べるビルドはありません」「そのままです」、そして選択
		// ダイアログの先頭）。どれも同じ 1 つのビルドを指しているので、表記が揺れると同じ状態が
		// 別物に見える。
		std::string CurrentDevLabel(const CurrentDevBuild& current)
		{
			return "現在: " + current.branch + " (" + current.commit + ")";
		}

		// **確認そのものができなかった。** オフライン・GitHub の一時的な不調・同梱
		// スクリプトを起動できない、のいずれか。
		//
		// Manual（メニューコマンド）のときは**必ず伝える**——実行したのに何も起きないと、
		// 「最新だった」のか「そもそも動いていない」のかが利用者には区別できない。
		// Silent（取り込みに付随する確認）では何も表示せずに進む: 取り込みたいだけの人に、
		// 接続できないことを毎回知らせても意味が無い。
		void ReportCheckFailed(IUpdaterHost& host, UpdateCheckKind kind, const std::string& reason)
		{
			if (kind != UpdateCheckKind::Manual)
				return;

			std::string advice = reason;
			if (!advice.empty())
				advice += "\n\n";
			advice += "ネットワークに繋がっていないか、リリースを取得できませんでした。\n"
					  "しばらく待ってからもう一度お試しください。";
			host.Inform("更新を確認できませんでした。", advice);
		}

		// **入れ替えが済んだあとの結末。**
		//
		//   * 本体だけが新しくなった（殻の ID が同じ）… 読み込まれている本体をアンロード
		//     するだけで、次の取り込み・次の PIO リセットから新しいコードが動く。
		//     **再起動を尋ねない。**
		//   * 殻まで変わった …………………………………… 読み込めるのは次の起動だけなので、
		//     従来どおり再起動を尋ねる（OfferRestart）。
		//
		// 判断できないとき（スクリプトが ID を出力しない古い版など）は「要る」として扱う。
		//
		// プラグインは 2 つのモジュールに分かれていて（src/PayloadAbi.h）、Vectorworks が
		// 起動時にしか読み込めないのは**殻**だけ。中身（解析・描画・PIO の作図）は殻が
		// 自分で読み込む**本体**にあるので、この 2 通りになる。
		void OfferRestart(IUpdaterHost& host, const std::string& text, const std::string& detail);

		bool FinishInstall(IUpdaterHost& host, const std::string& text, const std::string& detail,
						   const std::string& runningShellId, const std::string& installedShellId)
		{
			if (!NeedsRestartAfterInstall(runningShellId, installedShellId))
			{
				// **ここでホットリロードが機能する。** アンロードしておけば、次に本体を使う
				// ときに新しいファイルが再読み込みされる（src/PayloadSession.h）。アンロード
				// できなかった——本体のコードがまだ実行中の——ときだけ、次回の起動へ回す。
				std::string advice = detail;
				if (!advice.empty())
					advice += "\n\n";
				if (host.DropLoadedPayload())
					advice += "Vectorworks の再起動は要りません。\n"
							  "次の取り込みから新しいビルドが動きます。";
				else
					advice +=
						"反映は次に Vectorworks を起動したときです。\n"
						"（いま動いている処理があるため、その場では入れ替えられませんでした）";
				host.Inform(text, advice);
				return true;
			}

			OfferRestart(host, text, detail);
			return true;
		}

		// 殻まで変わったときの結末。コンパイル済みの殻は起動時にしか読み込まれないので、
		// 新しいビルドは Vectorworks を再起動するまで動かない——だからこれは通知ではなく
		// **再起動ボタンを持つ質問**にしてある。「後で」を選んだら何もしない: いま閉じた
		// ダイアログが既に再起動の必要を告げているので、重ねて通知しても煩わしいだけである。
		// チャンネルごとの詳細（build / branch+commit）は `detail` で受け取り、共通の
		// 再起動の文言の上に表示する。
		void OfferRestart(IUpdaterHost& host, const std::string& text, const std::string& detail)
		{
			std::string advice = detail;
			if (!advice.empty())
				advice += "\n\n";
			// 再起動は Vectorworks 自身に要求する（SDK の CloseAllFilesAndQuitVectorworks。
			// src/Updater.cpp）。開いている文書は通常どおり保存を確認してから閉じられ、
			// そこで取り消せば Vectorworks は終了しない——だからそう表示する。
			advice += "反映するには Vectorworks の再起動が必要です。\n"
					  "今すぐ再起動しますか？（開いているファイルは保存を確認します）";

			if (!host.Ask(text, advice, "再起動", "後で"))
				return;

			// The restart could not even be requested. Nothing was lost — the new
			// build is installed and will load at the next start-up — but say so,
			// otherwise pressing 再起動 looks like it did nothing at all.
			if (!host.Restart())
				host.Inform("再起動できませんでした。",
							"お手数ですが、手動で Vectorworks を再起動してください。\n"
							"（更新自体は完了しているので、次回の起動で反映されます）");
		}

		// **cli でインストールされたなら、自前のアップデータは何もしない。** 自前の
		// インストーラはフォルダごと置き換えるので、cli の記録が消え、以後 cli で更新も
		// アンインストールもできなくなる（cli は記録の無いフォルダに触れない）。そこで更新は
		// cli に任せ、Manual のときだけその手順を案内する。戻り値は「cli に任せた」。
		bool DeferToCli(IUpdaterHost& host, UpdateCheckKind kind)
		{
			const std::string cli = host.CliInstaller();
			if (cli.empty())
				return false;
			if (kind == UpdateCheckKind::Manual)
				host.Inform(std::string(kStableDisplayName) + "は " + cli +
								" でインストールされています。",
							"更新は Vectorworks を終了してから、次のコマンドで行ってください"
							"（開発版は @ の後にタグを指定します）。\n" +
								cli + " install " + kPluginName + "@latest --registry " +
								kMinNanoRegistryBase + cli + ".json");
			return true;
		}
	} // namespace

	bool RunStableUpdateCheckWith(IUpdaterHost& host, UpdateCheckKind kind,
								  const std::string& runningShellId)
	{
		if (DeferToCli(host, kind))
			return true;

		std::string out;
		if (!host.RunScript({"q-stable"}, out))
		{
			// 同梱スクリプトが見つからない／起動できない。
			ReportCheckFailed(host, kind, "アップデータを起動できませんでした。");
			return true;
		}

		// オフライン・GitHub の不調はスクリプトが error= で返す。
		const std::string scriptError = ValueOf(out, "error");
		if (!scriptError.empty())
		{
			ReportCheckFailed(host, kind, scriptError);
			return true;
		}

		StableStatus const st = EvaluateStable(out);
		if (!st.offerUpdate)
		{
			// 出力が不足している（リリースに配布 zip が無い等）のと、既に最新なのとは
			// 意味が違う——前者は**確認できていない**ので、そう伝える。
			if (st.latest.empty() || st.url.empty())
				ReportCheckFailed(host, kind, "リリースの情報が不完全です。");
			else if (kind == UpdateCheckKind::Manual)
				host.Inform(std::string(kStableDisplayName) + "は最新です。",
							"build: " + st.latest);
			return true;
		}

		std::string const shownInstalled = st.installed.empty() ? "none" : st.installed;
		if (!host.Ask("新しい安定版ビルドがあります。今すぐインストールしますか？",
					  "インストール済み: " + shownInstalled + "\n最新: " + st.latest,
					  "インストール", "後で"))
			return true;

		std::string err;
		std::string installedShellId;
		if (Install(host, st.url, kPluginName, installedShellId, err))
			return FinishInstall(host, std::string(kStableDisplayName) + "を更新しました。",
								 "build: " + st.latest, runningShellId, installedShellId);

		host.Inform("更新に失敗しました。", err);
		return false;
	}

	bool RunDevUpdateCheckWith(IUpdaterHost& host, UpdateCheckKind kind,
							   const std::string& shellBranch, const std::string& shellCommit,
							   const std::string& runningShellId)
	{
		if (DeferToCli(host, kind))
			return true;

		std::string out;
		if (!host.RunScript({"q-dev"}, out))
		{
			ReportCheckFailed(host, kind, "アップデータを起動できませんでした。");
			return true;
		}

		const std::string scriptError = ValueOf(out, "error");
		if (!scriptError.empty())
		{
			ReportCheckFailed(host, kind, scriptError);
			return true;
		}

		// **「いま」はディスク上にインストールされているビルドである**（UpdaterParse.h の
		// ResolveCurrentDevBuild）。殻にコンパイルされたブランチと sha は、本体だけを
		// 入れ替えたあとでは前のブランチを名乗ったままなので、それを基準にすると
		// 切り替えたはずのブランチへ切り替わらない（docs/DEV-NOTES.md M26）。
		CurrentDevBuild const current = ResolveCurrentDevBuild(out, shellBranch, shellCommit);

		// Candidates to switch TO: every prerelease except the installed build.
		std::vector<DevBuild> const others = DevSwitchCandidates(out, current.commit);

		// どのビルドをインストールするか。Manual は選ばせ、Silent は同じブランチのものだけを選ぶ。
		DevBuild pick;
		// 選んだのが本番のリリースか（Manual の選択肢の末尾。下記）。
		bool pickedRelease = false;
		if (kind != UpdateCheckKind::Manual)
		{
			// **取り込みに付随する確認ではブランチ選択を出さない。** ここで選ぶのは「いま
			// 動いているのと同じブランチの、別のコミット」だけ——それだけが「自分のビルドが
			// 新しくなった」に該当する（UpdaterParse.h の FindDevBuildForBranch）。
			// ブランチが分からないときは何も選ばない＝何も表示せずに取り込みへ進む。
			int const idx = FindDevBuildForBranch(others, current.branch);
			if (idx < 0)
				return true;
			pick = others[static_cast<std::size_t>(idx)];

			if (!host.Ask("同じブランチの新しい開発版ビルドがあります。"
						  "今すぐインストールしますか？",
						  "branch: " + current.branch + "\nインストール済み: " + current.commit +
							  "\n新しいビルド: " + pick.commit,
						  "インストール", "後で"))
				return true;
		}
		else
		{
			// **本番のリリースへ戻る道を末尾に並べる。** 本番と開発版は同じフォルダへ入り、
			// 開発版の殻はこの流れしか持たないので、ここに無ければ開発版を入れた人は本番へ
			// 戻れない（PR が閉じてそのプレリリースが消えた後も開発版のまま残る）。取得できない
			// ときは並べない（開発版の選択はそのまま続けられる）。
			DevBuild release;
			{
				std::string stableOut;
				if (host.RunScript({"q-stable"}, stableOut))
				{
					StableStatus const st = EvaluateStable(stableOut);
					if (!st.latest.empty() && !st.url.empty() && st.latest != current.commit)
					{
						release.commit = st.latest;
						release.name = std::string(kStableDisplayName) + "（リリース版）";
						release.url = st.url;
					}
				}
			}
			std::vector<DevBuild> choices = others;
			if (!release.url.empty())
				choices.push_back(release);

			// Nothing to choose between: no prereleases exist, or the only one is
			// the running build itself. **メニューから明示的に呼ばれている**ので、
			// 起動時に自動で実行していた頃と違って何も表示せずに終えることはできない。
			if (choices.empty())
			{
				host.Inform("ほかに選べる開発版ビルドはありません。", CurrentDevLabel(current));
				return true;
			}

			// One drop-down listing everything: entry 0 is the installed build,
			// entries 1.. are the other branches' prereleases, then the release.
			std::vector<std::string> items;
			items.push_back(CurrentDevLabel(current) + " ― インストール済み");
			for (const DevBuild& b : choices)
				items.push_back(DevBuildLabel(b) + "  (" + b.commit + ")");

			int const sel = host.PickBuild(items, /*initialSel*/ 0);
			if (sel < 0)
				return true; // cancelled -> keep the loaded build

			// Map the selection back to a candidate (entry 0 or an out-of-range
			// value both mean "keep the installed build"). See ResolveDevSelection.
			int const idx = ResolveDevSelection(static_cast<short>(sel), choices.size());
			if (idx < 0)
			{
				// **選んだ結末は必ず返す。** 「現在のまま」を選んだときに何も表示せずに閉じると、
				// 別のものを選んだつもりの人には「選んだのに切り替わらない」と映り、
				// 選び間違えたのか何も起きなかったのかを区別できない（取り消したときだけは
				// 何も表示しなくてよい——それは「何もしない」という意思表示だから）。
				host.Inform("開発版ビルドはそのままです。", CurrentDevLabel(current));
				return true;
			}
			pick = choices[static_cast<std::size_t>(idx)];
			pickedRelease = !release.url.empty() && static_cast<std::size_t>(idx) == others.size();
		}

		// A different build was chosen: install it, then offer the restart that
		// actually loads it (or hot-reload the payload, if only that changed).
		std::string err;
		std::string installedShellId;
		if (Install(host, pick.url, kPluginName, installedShellId, err))
		{
			if (pickedRelease)
				return FinishInstall(host,
									 std::string(kStableDisplayName) + "をインストールしました。",
									 "build: " + pick.commit, runningShellId, installedShellId);
			return FinishInstall(host, "開発版ビルドをインストールしました。",
								 "branch: " + DevBuildLabel(pick) + "\ncommit: " + pick.commit,
								 runningShellId, installedShellId);
		}

		// **インストールできなかった。** 取り込みへは進ませない（インストールすると答えた人は
		// 新しいビルドで取り込むつもりでいる）。
		host.Inform("インストールに失敗しました。", err);
		return false;
	}
} // namespace HomeskzIfcImport

//
//	PayloadHost.cpp
//
//	PayloadHost.h の実装。**SDK の型は使わない**（境界を SDK から独立に保つため。
//	プリコンパイルヘッダ経由で宣言は入ってくるが、ここでは使わない）。プラットフォーム
//	判別も SDK の GS_MAC / GS_WIN ではなくコンパイラ定義の __APPLE__ / _WIN32 で行う。
//
//	プラットフォーム依存はここに閉じている:
//	  * 自分の位置           … mac: dladdr / win: GetModuleHandleExW
//	  * 読み込み・解決・アンロード … mac: dlopen/dlsym/dlclose / win: LoadLibraryExW ほか
//	  * 残っているかの確認   … mac: dlopen(RTLD_NOLOAD) / win: GetModuleHandleW
//	ファイルの複製・削除は std::filesystem で足りるので分岐しない。印（大きさと更新時刻）は
//	OS の API で読む（StampOf の注記）。
//

#include "PluginPrefix.h"
#include "BuildConfig.h"
#include "PayloadHost.h"
#include "Updater.h"

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#	include <Windows.h>
#else
#	include <dlfcn.h>
#	include <sys/stat.h>
#endif

namespace HomeskzIfcImport
{
	namespace
	{
#if defined(_WIN32)
		std::wstring Widen(const std::string& s)
		{
			if (s.empty())
				return L"";
			const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
			std::wstring w((size_t)n, L'\0');
			::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
			return w;
		}

		std::string Narrow(const std::wstring& w)
		{
			if (w.empty())
				return "";
			const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0,
												nullptr, nullptr);
			std::string s((size_t)n, '\0');
			::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr,
								  nullptr);
			return s;
		}

		// GetLastError() を読める形に（メッセージまでは要らない。番号があれば特定できる）。
		std::string LastError(const char* what)
		{
			return std::string(what) + " が失敗しました（GetLastError=" +
				   std::to_string((unsigned long)::GetLastError()) + "）";
		}
#endif
	} // namespace

	// -----------------------------------------------------------------------
	bool PayloadModule::open(const std::string& path, std::string& error)
	{
		error.clear();
		if (fHandle != nullptr)
		{
			error = "すでに読み込んでいる（" + fPath + "）";
			return false;
		}
		if (path.empty())
		{
			error = "パスが空";
			return false;
		}

#if defined(_WIN32)
		// LOAD_WITH_ALTERED_SEARCH_PATH: 依存 DLL を**そのファイルの隣**から探させる
		// （Vectorworks 本体のフォルダではなく）。
		HMODULE handle =
			::LoadLibraryExW(Widen(path).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (handle == nullptr)
		{
			error = LastError("LoadLibraryExW");
			return false;
		}
		fHandle = (void*)handle;
#else
		// RTLD_NOW: 未解決シンボルを**読み込んだ時点で**検出して失敗させる（呼んだ瞬間に
		// 異常終了するより、読み込みが失敗して理由が出るほうが調査しやすい）。
		// RTLD_LOCAL: このモジュールのシンボルをプロセス全体へ公開しない。本体は自分の SDK
		// （libVWSDK.a）の複製を持つので、公開すると殻の側の同名シンボルと混ざりうる。
		void* handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
		if (handle == nullptr)
		{
			const char* why = ::dlerror();
			error =
				std::string("dlopen が失敗しました: ") + ((why != nullptr) ? why : "(理由なし)");
			return false;
		}
		fHandle = handle;
#endif
		fPath = path;
		return true;
	}

	bool PayloadModule::close(std::string& error)
	{
		error.clear();
		if (fHandle == nullptr)
			return true;

#if defined(_WIN32)
		const BOOL ok = ::FreeLibrary((HMODULE)fHandle);
		fHandle = nullptr;
		if (ok == 0)
		{
			error = LastError("FreeLibrary");
			return false;
		}
#else
		const int rc = ::dlclose(fHandle);
		fHandle = nullptr;
		if (rc != 0)
		{
			const char* why = ::dlerror();
			error =
				std::string("dlclose が失敗しました: ") + ((why != nullptr) ? why : "(理由なし)");
			return false;
		}
#endif
		return true;
	}

	void* PayloadModule::symbol(const char* name) const
	{
		if (fHandle == nullptr || name == nullptr)
			return nullptr;
#if defined(_WIN32)
		return (void*)::GetProcAddress((HMODULE)fHandle, name);
#else
		return ::dlsym(fHandle, name);
#endif
	}

	// -----------------------------------------------------------------------
	std::string OwnModulePath()
	{
#if defined(_WIN32)
		HMODULE self = nullptr;
		if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
									 GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
								 reinterpret_cast<LPCWSTR>(&OwnModulePath), &self) == 0 ||
			self == nullptr)
			return "";
		std::wstring buf(MAX_PATH, L'\0');
		DWORD len = ::GetModuleFileNameW(self, buf.data(), (DWORD)buf.size());
		while (len == buf.size())
		{
			buf.resize(buf.size() * 2, L'\0');
			len = ::GetModuleFileNameW(self, buf.data(), (DWORD)buf.size());
		}
		if (len == 0)
			return "";
		buf.resize(len);
		return Narrow(buf);
#else
		Dl_info info{};
		if (::dladdr(reinterpret_cast<const void*>(&OwnModulePath), &info) == 0 ||
			info.dli_fname == nullptr)
			return "";
		return info.dli_fname;
#endif
	}

	std::string BundledPayloadPath()
	{
		const std::string self = OwnModulePath();
		if (self.empty())
			return "";
		// 名前は殻と同じ（stable と dev は同じ名前で、入れれば互いに置き換わる）。
		const std::string name = payloadpath::FileNameFor(PLUGIN_VWR_ID);
#if defined(_WIN32)
		return payloadpath::WinPayloadPathFromModule(self, name);
#else
		return payloadpath::MacPayloadPathFromBinary(self, name);
#endif
	}

	// **std::filesystem を使わない。** MSVC の <filesystem> は file_size /
	// last_write_time の中でフラグの enum を範囲外にキャストしており、clang-tidy の
	// 静的解析（clang-analyzer-optin.core.EnumCastOutOfRange）がそれを我々の呼び出しの
	// 経路として報告する（tidy-windows で実測）。**標準ライブラリ内部の警告を抑制するより、
	// OS の API を直接呼び出すほうが単純**で、あわせて「file_time_type の epoch は処理系依存」
	// という但し書きも要らなくなる（st_mtime も FILETIME も実時刻である）。
	PayloadStamp StampOf(const std::string& path)
	{
		PayloadStamp stamp;
		if (path.empty())
			return stamp;

#if defined(_WIN32)
		WIN32_FILE_ATTRIBUTE_DATA info{};
		if (::GetFileAttributesExW(Widen(path).c_str(), GetFileExInfoStandard, &info) == 0)
			return stamp;
		stamp.size = (static_cast<unsigned long long>(info.nFileSizeHigh) << 32) |
					 static_cast<unsigned long long>(info.nFileSizeLow);
		ULARGE_INTEGER when{};
		when.LowPart = info.ftLastWriteTime.dwLowDateTime;
		when.HighPart = info.ftLastWriteTime.dwHighDateTime;
		// FILETIME は 100ns 刻み。秒まで丸めれば「前と違うか」を判定するには十分。
		stamp.modified = static_cast<long long>(when.QuadPart / 10000000ULL);
#else
		// `stat` は関数名でもあるので型は elaborated-type-specifier で綴る。別名を挟むのは
		// clang-format が `struct stat info{};` を型定義と読んで改行してしまうため。値初期化
		// しておく（未初期化のままだと cppcoreguidelines-pro-type-member-init の警告が出る）。
		using FileStat = struct stat;
		FileStat info{};
		if (::stat(path.c_str(), &info) != 0)
			return stamp;
		stamp.size = static_cast<unsigned long long>(info.st_size);
		stamp.modified = static_cast<long long>(info.st_mtime);
#endif
		stamp.valid = true;
		return stamp;
	}

	std::string TempDirectory()
	{
		std::error_code ec;
		const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
		if (ec)
			return "";
		return dir.string();
	}

	char PathSeparator()
	{
#if defined(_WIN32)
		return '\\';
#else
		return '/';
#endif
	}

	bool CopyFileTo(const std::string& from, const std::string& to, std::string& error)
	{
		error.clear();
		std::error_code ec;
		// **同名のファイルが残っていれば先に削除し、新しいファイルとして複製する。** 世代の
		// 番号は Vectorworks を起動するたびに 1 から振り直すので、前回の起動で残った複製
		// （終了時にアンロードされないと残る）と同じ名前になる。それを上書きで書き換えると、
		// mac では新しい版の初回の読み込みが署名の範囲の不一致（payload_unavailable）で失敗し、
		// 2 回目（別の世代の名前）では成功した。同じファイルを書き換えたことで、カーネルが
		// 前の内容の署名の情報を使ったためと推定している。削除できない（Windows で他の
		// プロセスが読み込んでいる）場合は、従来どおり上書きを試みる。
		std::filesystem::remove(to, ec);
		ec.clear();
		std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
		if (ec)
		{
			error = "複製に失敗しました（" + from + " → " + to + "）: " + ec.message();
			return false;
		}
		return true;
	}

	bool RemoveFileAt(const std::string& path, std::string& error)
	{
		error.clear();
		std::error_code ec;
		const bool removed = std::filesystem::remove(path, ec);
		if (ec)
		{
			error = "削除に失敗しました（" + path + "）: " + ec.message();
			return false;
		}
		if (!removed)
		{
			error = "そのファイルはありませんでした（" + path + "）";
			return false;
		}
		return true;
	}

	bool IsModuleStillLoaded(const std::string& path)
	{
		if (path.empty())
			return false;
#if defined(_WIN32)
		// 読み込まれていればハンドルが返る（参照数は増えない）。
		return ::GetModuleHandleW(Widen(path).c_str()) != nullptr;
#else
		// RTLD_NOLOAD: **すでに読み込まれているときだけ**ハンドルを返す。返ってきた
		// ハンドルは参照を 1 つ持つので、必ず dlclose して元へ戻す。
		void* handle = ::dlopen(path.c_str(), RTLD_NOLOAD | RTLD_LAZY);
		if (handle == nullptr)
			return false;
		(void)::dlclose(handle);
		return true;
#endif
	}

	// -----------------------------------------------------------------------
	// Payload — 本体の 1 世代ぶんの管理（PayloadHost.h）。
	// -----------------------------------------------------------------------
	namespace
	{
		// 世代の通し番号。**複製先の名前を毎回変える**ためのもの（Windows は読み込み中の
		// ファイルを置き換えられないので、使い回すと 2 回目が古いまま読まれる）。
		unsigned NextGeneration()
		{
			static unsigned sGeneration = 0;
			return ++sGeneration;
		}

		// **本体へ貸す「同梱スクリプトの実行」の実体**（src/PayloadAbi.h の
		// VwPayloadHost::runBundledScript）。
		//
		// 戻す文字列は**殻が所有し、次にこの関数を呼ぶまで保持する**。だから関数ローカルの
		// static に置く——本体側の記憶域に置くと、アンロードした瞬間に消えるものを殻が指す
		// ことになる（境界を越える記憶域の扱いは PayloadHostHolder.h と同じ理由で慎重にやる）。
		//
		// **例外を境界の外へ出さない。** 呼ぶのは本体（別モジュール）なので、ここから
		// 投げると巻き戻せる保証が無い。
		int ShellRunBundledScript(const char* scriptName, const char* const* args,
								  unsigned int argc, const char** out)
		{
			static std::string sOutput; // 直前の出力（次の呼び出しまで有効）
			try
			{
				sOutput.clear();
				if (out != nullptr)
					*out = "";
				if (scriptName == nullptr)
					return kVwPayloadErrHost;

				std::vector<std::string> arguments;
				arguments.reserve(argc);
				for (unsigned int i = 0; i < argc; ++i)
					arguments.emplace_back((args != nullptr && args[i] != nullptr) ? args[i] : "");

				if (!RunBundledScriptNamed(scriptName, arguments, sOutput))
					return kVwPayloadErrHost;
				if (out != nullptr)
					*out = sOutput.c_str();
				return kVwPayloadOk;
			}
			catch (...)
			{
				return kVwPayloadErrException;
			}
		}
	} // namespace

	// デストラクタから例外を出さない（出すと std::terminate で Vectorworks ごと終了する）。
	// unload が呼ぶ後片付け（FreeLibrary の失敗の文言の組み立て・一時ファイルの削除）は、
	// 文字列の確保や Windows でのパスの変換で例外を投げうる。ここでは片付けを諦めて続ける
	// （一時ファイルは世代ごとに名前が違うので、残っても次回に影響しない）。
	//
	// NOLINTBEGIN(bugprone-empty-catch): 片付けを諦めて続けるのが**この場所では正しい**
	// 振る舞い（デストラクタからは失敗を伝える先が無い）。例外の握り潰しを禁じる規則を
	// ここだけ無効にする。
	Payload::~Payload()
	{
		try
		{
			this->unload();
		}
		catch (...)
		{
		}
	}
	// NOLINTEND(bugprone-empty-catch)

	bool Payload::load(void* callbacks, std::string& error)
	{
		error.clear();
		if (fLoaded)
			return true;
		if (callbacks == nullptr)
		{
			error = "SDK のコールバックが空です（殻の初期化が済んでいない）。";
			return false;
		}

		fSourcePath = BundledPayloadPath();
		if (fSourcePath.empty())
		{
			error = "本体（" + payloadpath::FileNameFor(PLUGIN_VWR_ID) +
					"）の置き場所を割り出せませんでした。";
			return false;
		}

		// **印は複製の前に取る。** 読み込んだ世代がどのファイルだったかを記録するのが
		// 目的なので、途中で置き換えられても「読んだもの＝印」の対応が崩れない。
		fStamp = StampOf(fSourcePath);

		const std::string tempDir = TempDirectory();
		if (tempDir.empty())
		{
			error = "一時ディレクトリを取得できませんでした。";
			return false;
		}
		const std::string tag = std::to_string(NextGeneration());
		fTempPath = payloadpath::TempCopyPath(tempDir, tag, payloadpath::FileNameFor(PLUGIN_VWR_ID),
											  PathSeparator());

		// 複製してから読む（PayloadHost.h の「必ず複製してから読む」）。
		std::string why;
		if (!CopyFileTo(fSourcePath, fTempPath, why))
		{
			// **いちばん多いのは「本体だけが置かれていない」**——配布 zip には殻と本体の
			// 2 つが入っており、片方だけ置くと（あるいは殻しか入れ替えない古いアップデータ
			// で更新すると）この状態になる。**対処方法を具体的に示す**: 症状は「取り込みが
			// 始まらない」だけなので、これが無いと何をすればよいか分からない。
			error = "本体（" + payloadpath::FileNameFor(PLUGIN_VWR_ID) +
					"）が見つかりません。\n"
					"配布 zip の中の同名ファイルを、プラグイン本体と同じ場所へ置いてください:\n" +
					fSourcePath + "\n（" + why + "）";
			fTempPath.clear();
			return false;
		}

		if (!fModule.open(fTempPath, why))
		{
			error = "本体を読み込めませんでした。\n" + why;
			this->unload();
			return false;
		}

		auto abiFn = reinterpret_cast<VwPayloadAbiVersionFn>(fModule.symbol(VW_PAYLOAD_SYM_ABI));
		auto initFn = reinterpret_cast<VwPayloadInitFn>(fModule.symbol(VW_PAYLOAD_SYM_INIT));
		auto infoFn = reinterpret_cast<VwPayloadInfoFn>(fModule.symbol(VW_PAYLOAD_SYM_INFO));
		fImportFn = reinterpret_cast<VwPayloadRunImportFn>(fModule.symbol(VW_PAYLOAD_SYM_IMPORT));
		fRecalcFn = reinterpret_cast<VwPayloadRecalculateFn>(fModule.symbol(VW_PAYLOAD_SYM_RECALC));
		fShutdownFn =
			reinterpret_cast<VwPayloadShutdownFn>(fModule.symbol(VW_PAYLOAD_SYM_SHUTDOWN));
		fCliIfcSummaryFn = reinterpret_cast<VwPayloadCliIfcSummaryFn>(
			fModule.symbol(VW_PAYLOAD_SYM_CLI_IFC_SUMMARY));
		fCliImportIfcFn = reinterpret_cast<VwPayloadCliImportIfcFn>(
			fModule.symbol(VW_PAYLOAD_SYM_CLI_IMPORT_IFC));
		if (abiFn == nullptr || initFn == nullptr || infoFn == nullptr || fImportFn == nullptr ||
			fRecalcFn == nullptr || fShutdownFn == nullptr || fCliIfcSummaryFn == nullptr ||
			fCliImportIfcFn == nullptr)
		{
			error = "本体の形が違います（必要な関数が見つかりません）。\n"
					"殻と本体の版が食い違っている可能性があります。";
			this->unload();
			return false;
		}

		// **版が違うなら呼ばない。** 殻と本体は独立に配られるので、ここでしか気付けない。
		const unsigned int abi = abiFn();
		if (abi != VW_PAYLOAD_ABI_VERSION)
		{
			error = "殻と本体の版が違います（本体=" + std::to_string(abi) +
					" 殻=" + std::to_string(VW_PAYLOAD_ABI_VERSION) +
					"）。\nプラグインごと入れ替えてください。";
			this->unload();
			return false;
		}

		// 素性は init の前でも取得できる（読み込んだものが何かを先に示せるように）。
		VwPayloadInfo info{};
		info.size = static_cast<unsigned int>(sizeof(VwPayloadInfo));
		if (infoFn(&info) != kVwPayloadOk)
		{
			error = "本体の素性を取得できませんでした。";
			this->unload();
			return false;
		}
		// **その場で複製する**（本体の const char* は次の呼び出しまでしか有効でない）。
		fCommit = (info.commit != nullptr) ? info.commit : "";
		fBranch = (info.branch != nullptr) ? info.branch : "";

		// **これはメンバである（load のローカルではない）。** 古い本体は渡された
		// VwPayloadHost のポインタを持ち続けることがあり、その先がローカルだと load から
		// 戻った時点で無効になる（PayloadAbi.h / PayloadHostHolder.h）。**アンロードするまで
		// 保持する**のが殻の側の歯止め。
		fHost = VwPayloadHost{};
		fHost.size = static_cast<unsigned int>(sizeof(VwPayloadHost));
		fHost.abiVersion = VW_PAYLOAD_ABI_VERSION;
		fHost.callbacks = callbacks;
		// **殻の ID と、同梱スクリプトを実行する機能を貸す**（src/PayloadAbi.h）。どちらも
		// 本体からは取得できないもので、前者は殻にしかコンパイルされておらず、後者は
		// 同梱物の場所（本体が読み込まれるのは一時ディレクトリの複製）を要する。
		// VW_SHELL_ID は文字列リテラル＝この殻が生きている間ずっと有効。
		fHost.runBundledScript = &ShellRunBundledScript;

		const int status = initFn(&fHost);
		if (status != kVwPayloadOk)
		{
			error = "本体を初期化できませんでした（コード " + std::to_string(status) + "）。";
			this->unload();
			return false;
		}
		fLoaded = true;
		return true;
	}

	bool Payload::runImport(std::string& error)
	{
		error.clear();
		if (!fLoaded || fImportFn == nullptr)
		{
			error = "本体が読み込まれていません。";
			return false;
		}
		const int status = fImportFn();
		if (status != kVwPayloadOk)
		{
			error = "取り込みを開始できませんでした（コード " + std::to_string(status) + "）。";
			return false;
		}
		return true;
	}

	bool Payload::recalculate(unsigned int kind, void* objectHandle, int& outEvent,
							  std::string& error)
	{
		error.clear();
		outEvent = 0;
		if (!fLoaded || fRecalcFn == nullptr)
		{
			error = "本体が読み込まれていません。";
			return false;
		}
		const int status = fRecalcFn(kind, objectHandle, &outEvent);
		if (status != kVwPayloadOk)
		{
			error = "リセットを実行できませんでした（コード " + std::to_string(status) + "）。";
			return false;
		}
		return true;
	}

	namespace
	{
		// 本体が返した const char* を**その場で複製する**（次に本体を呼ぶまでしか有効でない）。
		std::string CopyOf(const char* text)
		{
			return text != nullptr ? std::string(text) : std::string();
		}
	} // namespace

	bool Payload::cliIfcSummary(const std::string& ifc, std::string& summary, std::string& status,
								std::string& error)
	{
		error.clear();
		if (!fLoaded || fCliIfcSummaryFn == nullptr)
		{
			error = "本体が読み込まれていません。";
			return false;
		}
		const char* outSummary = nullptr;
		const char* outStatus = nullptr;
		const int code = fCliIfcSummaryFn(ifc.c_str(), &outSummary, &outStatus);
		if (code != kVwPayloadOk)
		{
			error = "ツールを実行できませんでした（コード " + std::to_string(code) + "）。";
			return false;
		}
		summary = CopyOf(outSummary);
		status = CopyOf(outStatus);
		return true;
	}

	bool Payload::cliImportIfc(const std::string& ifc, const std::string& settings, int& drawn,
							   std::string& log, std::string& status, std::string& error)
	{
		error.clear();
		drawn = 0;
		if (!fLoaded || fCliImportIfcFn == nullptr)
		{
			error = "本体が読み込まれていません。";
			return false;
		}
		const char* outLog = nullptr;
		const char* outStatus = nullptr;
		const int code =
			fCliImportIfcFn(ifc.c_str(), settings.c_str(), &drawn, &outLog, &outStatus);
		if (code != kVwPayloadOk)
		{
			error = "ツールを実行できませんでした（コード " + std::to_string(code) + "）。";
			return false;
		}
		log = CopyOf(outLog);
		status = CopyOf(outStatus);
		return true;
	}

	void Payload::unload()
	{
		// 順序が要点。① 本体に殻への参照を手放させる ② アンロードする ③ 複製を削除する。
		if (fLoaded && fShutdownFn != nullptr)
			fShutdownFn();
		fLoaded = false;
		fImportFn = nullptr;
		fRecalcFn = nullptr;
		fShutdownFn = nullptr;
		fCliIfcSummaryFn = nullptr;
		fCliImportIfcFn = nullptr;
		fCommit.clear();
		fBranch.clear();
		fStamp = PayloadStamp{};
		// 本体は shutdown で手放したはず。殻の側も、渡していたものをここで破棄する
		// （アンロードした後に参照されても、少なくとも「無効な値」ではなくなる）。
		fHost = VwPayloadHost{};

		std::string ignored;
		(void)fModule.close(ignored);
		if (!fTempPath.empty())
		{
			// **アンロードできたことを別の手段で確かめてから削除する。** dlclose が 0 を
			// 返しても消えているとは限らないし、Windows では読み込み中のファイルは削除できない。
			// 残っても、次に同じ名前へ複製するときに CopyFileTo が先に削除する。
			if (!IsModuleStillLoaded(fTempPath))
				(void)RemoveFileAt(fTempPath, ignored);
			fTempPath.clear();
		}
	}
} // namespace HomeskzIfcImport

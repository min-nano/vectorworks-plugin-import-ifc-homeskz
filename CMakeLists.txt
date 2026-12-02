cmake_minimum_required(VERSION 3.20)

#
# みんなの構造設計支援 (min-nano_structure) - a Vectorworks 2026 plug-in for
# structural design work; today it imports ホームズ君構造EX IFC files.
#
# The build produces a loadable plug-in carrying the plug-in's menu commands and
# PIOs (see README.md). It builds on BOTH platforms Vectorworks 2026 supports,
# from the same sources:
#
#   * macOS   -> "min-nano_structure.vwlibrary" bundle (the .vwr resource lives
#                inside the bundle at Contents/Resources).
#   * Windows -> "min-nano_structure.vlb" (a DLL) with a sibling
#                "min-nano_structure.vwr" resource file next to it, as the SDK
#                expects on Windows.
#
# The plug-in identifiers (target, output name, bundle id, menu category) are
# documented in README.md ("プラグイン識別子"); this project derives them from the
# vectorworks-plugin-native-template it was ported from.
#
# Requirements:
#   macOS:
#     * Xcode command line tools (Xcode 16.2 is the version Vectorworks 2026
#       officially targets).
#     * The Vectorworks 2026 mac SDK (folder that CONTAINS "SDKLib").
#   Windows:
#     * Visual Studio 2022 (v143 toolset), x64.
#     * The Vectorworks 2026 win SDK (folder that CONTAINS "SDKLib").
#
# For Vectorworks 2025, pass -DVW_TARGET_VERSION=2025 and point VW_SDK_DIR at the
# 2025 SDK of the same platform (see VW_TARGET_VERSION below).
#
# Point CMake at the SDK folder that CONTAINS "SDKLib" via -DVW_SDK_DIR=/path
# (or the VW_SDK_DIR environment variable). Example:
#   macOS:   cmake -S . -B build -DVW_SDK_DIR=/path/to/2026-NNA-eng-mac-SDK
#            cmake --build build --config Release
#   Windows: cmake -S . -B build -DVW_SDK_DIR=C:/path/to/2026-NNA-eng-win-SDK
#            cmake --build build --config Release
#

# --- Architecture / deployment target (macOS only; set before project()) ----
# Default to Apple Silicon. Override with e.g.
#   -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"  for a universal binary.
# Guarded to the mac host so these cache variables aren't created on Windows.
#
# 対象とする Vectorworks の版（2026 / 2025）。VW_SDK_DIR に渡す SDK の版と揃える。
# 既定は 2026 で、2025 用は CI の build.yml が -DVW_TARGET_VERSION=2025 と 2025 の SDK で
# 別にビルドする（docs/development/build.md「Vectorworks 2025 向けのビルド」）。
# macOS の最小 OS の既定がこの値で決まるので、project() より前に宣言する。
set(VW_TARGET_VERSION
	"2026"
	CACHE STRING "Vectorworks version to build for (must match the SDK in VW_SDK_DIR)")
set_property(CACHE VW_TARGET_VERSION PROPERTY STRINGS 2026 2025)
if(NOT VW_TARGET_VERSION MATCHES "^(2025|2026)$")
	message(FATAL_ERROR "VW_TARGET_VERSION must be '2026' or '2025' (got '${VW_TARGET_VERSION}').")
endif()

if(CMAKE_HOST_APPLE)
	if(NOT DEFINED CMAKE_OSX_ARCHITECTURES)
		set(CMAKE_OSX_ARCHITECTURES
			"arm64"
			CACHE STRING "Target architectures")
	endif()
	if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
		# Vectorworks 2025 は macOS 13 でも動くので、2025 用はそこまで下げる（14.0 のままだと
		# macOS 13 の Vectorworks 2025 がプラグインを読み込めない）。
		if(VW_TARGET_VERSION STREQUAL "2025")
			set(_vw_default_deployment_target "13.0")
		else()
			set(_vw_default_deployment_target "14.0")
		endif()
		set(CMAKE_OSX_DEPLOYMENT_TARGET
			"${_vw_default_deployment_target}"
			CACHE STRING "Minimum macOS version")
	endif()
endif()

# On macOS the SDK headers are compiled as Objective-C++ (some mac headers
# #import CoreFoundation), matching how the SDK's own Xcode projects build. On
# Windows they are plain C++. So enable OBJCXX only where it exists.
project(MinNanoStructure LANGUAGES CXX)
if(APPLE)
	enable_language(OBJCXX)
endif()

# --- Build options -----------------------------------------------------------
# The loadable plug-in (needs the Vectorworks SDK; macOS/Windows only) and the
# unit tests are independent build products:
#   * VW_BUILD_PLUGIN (default ON)  -> the .vwlibrary / .vlb plug-in.
#   * VW_BUILD_TESTS  (default OFF) -> the SDK-free unit tests (src/core/ +
#                                      src/parse/ and the updater logic).
#                                      These build on ANY platform, so the coverage
#                                      job can run them on a plain Linux runner
#                                      with -DVW_BUILD_PLUGIN=OFF -DVW_BUILD_TESTS=ON.
#   * VW_ENABLE_COVERAGE (default OFF) -> add gcov instrumentation to the tests.
#   * VW_ENABLE_SANITIZERS (default OFF) -> build/run the tests under
#                                      AddressSanitizer + UndefinedBehaviorSanitizer
#                                      so out-of-bounds accesses, use-after-free,
#                                      leaks, and undefined behaviour fail the test
#                                      run. Catches memory-safety regressions from
#                                      refactoring and mishandling of unexpected
#                                      external input (e.g. the updater parser).
option(VW_BUILD_PLUGIN "Build the Vectorworks plug-in (requires the VW SDK)" ON)
option(VW_BUILD_TESTS "Build the unit tests" OFF)
option(VW_ENABLE_COVERAGE "Instrument the tests for code coverage (gcov/llvm-cov)" OFF)
option(VW_ENABLE_SANITIZERS "Build/run the tests under AddressSanitizer + UBSan" OFF)

# Which build kind(s) to build: "stable", "dev", or "both".
#
# **There is one plug-in** ("min-nano_structure"): the same name, universal names,
# UUIDs and bundle id for every build. main publishes a release and a pull request
# publishes a prerelease, told apart only by the release tag
# (docs/development/auto-update/channels.md). The two kinds differ only by the
# VW_DEV_BUILD define, which a prerelease ("dev") build compiles in: the MCP bridge,
# the draw-time verification (src/draw/Verify.h) and the dev-build update flow.
# On any one CI run only ONE kind is ever published, so CI passes
# -DVW_BUILD_CHANNEL to build just that one. "both" (the local default, and
# ci-debug's build) compiles both so that each #ifdef VW_DEV_BUILD branch is
# type-checked; the dev build then goes to the "dev/" folder of the build tree,
# because both have the same file names.
set(VW_BUILD_CHANNEL
	"both"
	CACHE STRING "Which plug-in channel(s) to build: stable, dev, or both")
set_property(CACHE VW_BUILD_CHANNEL PROPERTY STRINGS stable dev both)

# Precompiled header for the SDK umbrella (PluginPrefix.h). ON for real builds —
# it is the biggest compile-time win. Turned OFF only when generating the
# compile_commands.json that clang-tidy consumes: clang-tidy analyses the sources
# WITHOUT running the build, so the .pch is never produced and a compile database
# carrying "-include-pch <missing>.pch" would make every file error out. A
# PCH-free database gives clang-tidy the identical flags minus that include.
option(VW_ENABLE_PCH "Precompile PluginPrefix.h for the plug-in targets" ON)

if(VW_BUILD_PLUGIN
   AND NOT APPLE
   AND NOT WIN32)
	message(
		FATAL_ERROR
			"The Vectorworks plug-in can only be built on macOS or Windows. To build "
			"just the unit tests on this platform, configure with "
			"-DVW_BUILD_PLUGIN=OFF -DVW_BUILD_TESTS=ON.")
endif()

# --- SDK-free core/parse library ---------------------------------------------
# The 2-phase architecture (CLAUDE.md / docs/DEV-NOTES.md) keeps IFC parsing
# (src/parse/) and the phase-independent foundation (src/core/) STRICTLY free of
# the Vectorworks SDK, so they compile, run and unit-test on any toolchain — the
# same footing as the updater's SDK-free logic. This library is that code, built
# once as a single target that both the plug-in and the unit tests link against:
#
#   * the plug-in (VW_BUILD_PLUGIN) links it and adds the SDK-dependent draw/
#     phase (src/draw/) on top;
#   * the tests (VW_BUILD_TESTS) link it to exercise core/parse WITHOUT the SDK,
#     which is what lets the SDK-free Linux jobs build it with no SDK present.
#
# The dependency direction is enforced by construction: these sources include
# only core/ and parse/ headers (never PluginPrefix.h / the SDK). The draw/ phase
# is compiled into the plug-in target instead (it needs the SDK), and the two
# phases meet only through core/Document.h.
if(VW_BUILD_PLUGIN OR VW_BUILD_TESTS)
	add_library(
		MinNanoStructureCore STATIC
		src/core/Bridge.cpp
		src/core/Document.cpp
		src/core/DrawTiming.cpp
		src/core/FeedbackScratch.cpp
		src/core/FeedbackSession.cpp
		src/core/Geometry.cpp
		src/core/ImportOptions.cpp
		src/core/Json.cpp
		src/core/Layout.cpp
		src/core/Progress.cpp
		src/core/Region.cpp
		src/core/Trace.cpp
		src/parse/BuildDocument.cpp
		src/parse/Context.cpp
		src/parse/Feedback.cpp
		src/parse/Step.cpp
		src/parse/Loader.cpp
		src/parse/Summary.cpp
		src/parse/Grid.cpp
		src/parse/Story.cpp
		src/parse/Floor.cpp
		src/parse/Footing.cpp
		src/parse/Member.cpp
		src/parse/Column.cpp
		src/parse/ColumnMark.cpp
		src/parse/Noboribari.cpp
		src/parse/PlanLevel.cpp
		src/parse/AnchorBolt.cpp
		src/parse/FloorPost.cpp
		src/parse/FireBrace.cpp
		src/parse/Joint.cpp
		src/parse/Splice.cpp
		src/parse/Rafter.cpp
		src/parse/Roof.cpp
		src/parse/Section.cpp
		src/parse/ShearWall.cpp
		src/parse/Sheet.cpp
		src/parse/Tag.cpp
		src/parse/Dimension.cpp
		src/parse/StructuralClass.cpp
		src/parse/IfcGeometry.cpp)
	target_compile_features(MinNanoStructureCore PUBLIC cxx_std_20)
	# PUBLIC so every consumer (plug-in + tests) resolves "core/..." / "parse/..."
	# includes against src/ the same way.
	target_include_directories(MinNanoStructureCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

	# Our own SDK-free code is kept warning-clean, so warnings are errors here
	# (unlike the plug-in target, whose SDK headers are not warning-clean).
	if(MSVC)
		target_compile_options(MinNanoStructureCore PRIVATE /W4 /WX)
	else()
		target_compile_options(MinNanoStructureCore PRIVATE -Wall -Wextra -Werror)
	endif()

	# Match the tests' instrumentation so, when the coverage or sanitizer job
	# builds the tests, this library's code is measured / checked too (the test
	# executables carry the corresponding link flags; see tests/CMakeLists.txt).
	if(VW_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
		target_compile_options(
			MinNanoStructureCore
			PRIVATE -O0
					-g
					--coverage
					-fprofile-arcs
					-ftest-coverage)
	endif()
	if(VW_ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
		target_compile_options(
			MinNanoStructureCore PRIVATE -g -fno-omit-frame-pointer -fsanitize=address,undefined
										 -fno-sanitize-recover=all)
	endif()
endif()

if(VW_BUILD_PLUGIN)

	# --- Locate the Vectorworks SDK ---------------------------------------------
	if(NOT DEFINED VW_SDK_DIR AND DEFINED ENV{VW_SDK_DIR})
		set(VW_SDK_DIR "$ENV{VW_SDK_DIR}")
	endif()

	if(NOT DEFINED VW_SDK_DIR)
		message(
			FATAL_ERROR
				"VW_SDK_DIR is not set. Point it at the folder that contains 'SDKLib', e.g.\n"
				"  cmake -S . -B build -DVW_SDK_DIR=/path/to/2026-NNA-eng-<mac|win>-SDK")
	endif()

	set(VW_SDK_INCLUDE "${VW_SDK_DIR}/SDKLib/Include")

	if(NOT EXISTS "${VW_SDK_INCLUDE}/VectorworksSDK.h")
		message(FATAL_ERROR "Could not find VectorworksSDK.h under '${VW_SDK_INCLUDE}'.\n"
							"Check VW_SDK_DIR (currently '${VW_SDK_DIR}').")
	endif()

	# Per-platform library + resource-tool locations. Each platform's SDK ships a
	# different static library and a different BuildVWR tool.
	if(APPLE)
		set(VW_SDK_LIB "${VW_SDK_DIR}/SDKLib/LibMac/Release")
		if(NOT EXISTS "${VW_SDK_LIB}/libVWSDK.a")
			message(FATAL_ERROR "Could not find libVWSDK.a under '${VW_SDK_LIB}'.")
		endif()
		# BuildVWR packages resources/<name>.vwr into the bundle.
		set(VW_BUILDVWR "${VW_SDK_DIR}/SDKLib/ToolsMac/BuildVWR/BuildVWR")
	else()
		# Windows is x64-only. The SDK ships only x64 libraries (LibWin holds an
		# x64 VWSDK.lib / VWMM.lib — there is no ARM64 variant), and Vectorworks for
		# Windows itself is an x64 application. A plug-in DLL must match the host
		# process, so x64 is the only valid target — build with -A x64. This still
		# runs on Windows-on-ARM: there the x64 Vectorworks runs under the OS's x64
		# emulation and loads this x64 plug-in as-is (a native ARM64 plug-in could
		# not load into that emulated x64 host, and could not be linked anyway).
		if(CMAKE_GENERATOR_PLATFORM AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "^([xX]64|Win32)$")
			message(WARNING "Building for platform '${CMAKE_GENERATOR_PLATFORM}', but the "
							"Vectorworks SDK provides x64 libraries only. Configure with -A x64.")
		endif()
		set(VW_SDK_LIB "${VW_SDK_DIR}/SDKLib/LibWin/Release")
		if(NOT EXISTS "${VW_SDK_LIB}/VWSDK.lib")
			message(FATAL_ERROR "Could not find VWSDK.lib under '${VW_SDK_LIB}'.")
		endif()
		# buildvwr.exe writes <name>.vwr next to the module. It shells out to 7-Zip,
		# whose path is handed to it via the VWR_7ZCMD environment variable.
		set(VW_BUILDVWR "${VW_SDK_DIR}/SDKLib/ToolsWin/BuildVWR/buildvwr.exe")
		set(VW_BUILDVWR_7Z "${VW_SDK_DIR}/SDKLib/ToolsWin/BuildVWR/7z")
	endif()

	if(NOT EXISTS "${VW_BUILDVWR}")
		message(WARNING "BuildVWR tool not found at '${VW_BUILDVWR}'. The plug-ins will build, "
						"but their menu commands will have no display name. Ensure the SDK's "
						"ToolsMac/ToolsWin folder is present in VW_SDK_DIR.")
	endif()

	# --- Build stamp -------------------------------------------------------------
	# Short identifier of this exact build (git commit in CI, "local" otherwise).
	# Stamped into each build (mac: Info.plist, win: a "<name>.commit" sidecar) and
	# compiled in, so an installed build can be identified and compared by the
	# updater scripts and named in the dev build picker.
	if(NOT DEFINED VW_BUILD_VERSION)
		set(VW_BUILD_VERSION
			"local"
			CACHE STRING "Short build identifier (git commit)")
	endif()

	# Git branch this build came from ("main" for stable, the feature/PR branch for
	# a dev build, "local" otherwise). CI passes it via -DVW_BUILD_BRANCH; shown in
	# the dev build picker next to the commit.
	if(NOT DEFINED VW_BUILD_BRANCH)
		set(VW_BUILD_BRANCH
			"local"
			CACHE STRING "Git branch this build came from")
	endif()

	# --- 殻の ID ---------------------------------------------------------------
	# **「アップデートに再起動が要るか」を決める鍵**（src/UpdaterParse.h の
	# NeedsRestartAfterInstall）。Vectorworks が読み込むのは殻だけなので、**本体
	# （.vwpayload）しか変わっていないなら置き換えて再読み込みするだけで済み、殻まで変わって
	# いれば再起動が要る**（src/PayloadAbi.h）。
	#
	# 値は**殻にコンパイルされるものだけ**のハッシュにする。つまり draw/ や parse/ を
	# 直しても値は変わらず、殻の登録・更新・境界（src/PayloadAbi.h）を直せば必ず変わる
	# ——後者が要点で、版の食い違ったまま動作させないための歯止めになっている。
	#
	# **入れる基準はひとつ——「起動のときにしか読まれないか」。** Vectorworks が読み込むのは
	# 殻の**モジュール**だけで、そこへコンパイルされたものは次の起動まで入れ替わらない。
	# 逆に、**プロセスへ読み込まれず、使うたびにディスクから読み込まれるもの**は、置き換えた
	# 瞬間から新しいほうが使われる＝再起動は要らない。だから後者はここへ入れない。
	# **最小限に保つこと**——1 つ余計に入れるたびに、そこを直しただけで利用者へ再起動を
	# 強いることになる。
	#
	# 外部ツールを使わず CMake 組み込みのハッシュだけで出すのは、**mac と Windows の両方の
	# CI で同じ値が出ること**が要るため（片方でしか動かないツールを間に置くと、そこで値が
	# 食い違った時点で常に「再起動が要る」と判定されてしまう）。
	#
	# **改行を正規化してから混ぜる。** Windows のランナーは CRLF でチェックアウトするので、
	# 生のバイト列をそのままハッシュすると同じソースからプラットフォームごとに違う ID が
	# 出る（実測: 同じコミットの mac と win のリリースで値が食い違った）。判定は必ず同じ
	# プラットフォームの中で行われるので実害は無いが、**同じソースなら同じ ID** のほうが
	# 追いやすい。
	set(VW_SHELL_INPUTS
		CMakeLists.txt
		src/PluginPrefix.h
		src/BuildConfig.h
		src/Module-Info.plist.in
		src/ModuleMain.cpp
		src/PayloadAbi.h
		src/PayloadHost.h
		src/PayloadHost.cpp
		src/PayloadSession.h
		src/PayloadSession.cpp
		src/Updater.h
		src/Updater.cpp
		src/UpdaterFlow.cpp
		src/UpdaterHost.h
		src/UpdaterParse.h
		src/Extensions/ExtMenu.h
		src/Extensions/ExtMenu.cpp
		src/Extensions/ExtUpdateMenu.h
		src/Extensions/ExtUpdateMenu.cpp
		src/Extensions/ExtMcpMenu.h
		src/Extensions/ExtMcpMenu.cpp
		src/Extensions/ExtColumnMark.h
		src/Extensions/ExtColumnMark.cpp
		src/Extensions/ExtShearWall.h
		src/Extensions/ExtShearWall.cpp
		src/Extensions/ExtMcpPalette.h
		src/Extensions/ExtMcpPalette.cpp)
	# **パレットの HTML（`resources/common.vwr/html/`）は
	# ここに入れない。** `.vwr` の文字列（メニュー名）と同じく殻へコンパイルされるものでは
	# なく、パレットを開くときに読まれる。起動時に読み込まれた `.vwr` が入れ替えに追随するかは実機未確認だが、
	# 追随しなくても古い見た目のまま動くだけで、入れると HTML を直すたびに再起動を強いる。
	# **同梱スクリプト（`scripts/vw-*.sh` / `.ps1`）はここに入れない。** どれも殻へ
	# コンパイルされるものではなく、**呼ぶたびにパスからディスクを読む**（更新は
	# `src/Updater.cpp` がその場でプロセスを起こす）。置き換えれば次の呼び出しから新しいほうが走るので、
	# 再起動は要らない。
	#
	# M22.1 でプラグインのものが**プラグイン名のフォルダ 1 つ**に閉じ、インストーラが
	# そのフォルダごと置き換えるようになったので、**ディスク上のスクリプトは常に
	# 「いま入っているビルドのもの」**でもある。
	#
	# ここへ入れていたせいで実際に困った: M23 の実機 1 周目で見つかった
	# `vw-feedback.sh` の不具合（macOS の bash 3.2 で空配列を展開して異常終了する）を直すだけで、
	# 利用者に Vectorworks の再起動を強いることになった——**往復から再起動を無くす**のが
	# この仕組みの目的なのに、その修正のたびに再起動が要るのでは本末転倒である。
	#
	# 代わりに守ること: **走っている殻より新しいスクリプトが来うる**（本体だけを入れ替えた
	# 直後がそれ）。機械可読な出力の形（`installed=` / `build` 行 / `installed-shell=` /
	# `ok` / `error=`）は、**新旧どちらの組み合わせでも通るよう**に保つこと。逆向き
	# （古いスクリプト × 新しい殻）は以前からある前提で、`scripts/vw-update.sh` の冒頭が
	# そのために配置をインストーラへ委ねている。
	set(VW_SHELL_DIGEST_INPUT "")
	foreach(vw_shell_input IN LISTS VW_SHELL_INPUTS)
		if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${vw_shell_input}")
			message(FATAL_ERROR "VW_SHELL_INPUTS が指すファイルがありません: ${vw_shell_input}")
		endif()
		file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${vw_shell_input}" VW_SHELL_INPUT_TEXT)
		string(REPLACE "\r\n" "\n" VW_SHELL_INPUT_TEXT "${VW_SHELL_INPUT_TEXT}")
		string(SHA256 VW_SHELL_INPUT_DIGEST "${VW_SHELL_INPUT_TEXT}")
		string(APPEND VW_SHELL_DIGEST_INPUT "${vw_shell_input}:${VW_SHELL_INPUT_DIGEST}\n")
	endforeach()
	string(SHA256 vw_shell_digest "${VW_SHELL_DIGEST_INPUT}")
	string(SUBSTRING "${vw_shell_digest}" 0 12 VW_SHELL_ID)
	message(STATUS "殻の ID: ${VW_SHELL_ID}")

	# --- 殻の sources ------------------------------------------------------------
	# **Vectorworks が起動時に読み込むモジュールに入るもの。** メニュー 2 つと PIO 2 つの
	# 「登録」、自動アップデート、そして本体（ペイロード）の読み込み。**実処理は 1 行も
	# 入らない**——それが本体側にあることが、アップデートに Vectorworks の再起動を要らなく
	# している（src/PayloadAbi.h）。
	#
	# ここは SDK 非依存ライブラリ（MinNanoStructureCore）を**リンクしない**。殻は core/ も parse/
	# も呼ばないので、リンクしてしまうと「殻に入ってよいもの」の境界が曖昧になる。
	#
	# MCP ブリッジのパレットの登録と、それが頼まれる更新・再起動（M38）も殻に入る——
	# 入れ替えは殻でしか起きず（本体は自分をアンロードできない）、パレットの登録は
	# Vectorworks に番地を保持されるため（Extensions/ExtMcpPalette.h）。
	set(VW_SHELL_SOURCES
		src/ModuleMain.cpp
		src/PayloadHost.cpp
		src/PayloadSession.cpp
		src/Extensions/ExtMenu.cpp
		src/Extensions/ExtUpdateMenu.cpp
		src/Extensions/ExtMcpMenu.cpp
		src/Extensions/ExtColumnMark.cpp
		src/Extensions/ExtShearWall.cpp
		src/Extensions/ExtMcpPalette.cpp
		src/Updater.cpp
		src/UpdaterFlow.cpp)

	# --- 本体（ペイロード）の sources ----------------------------------------------
	# **殻が dlopen / LoadLibrary で読み込む側。** SDK 依存の draw/ フェーズがすべて
	# ここに入り、SDK 非依存の core/ + parse/ は MinNanoStructureCore として下でリンクする。
	# Vectorworks はこのモジュールの存在を知らないので、**入れ替えに再起動が要らない**。
	set(VW_PAYLOAD_SOURCES
		src/payload/PayloadMain.cpp
		src/draw/ImportCommand.cpp
		src/draw/ImportRun.cpp
		src/draw/Feedback.cpp
		src/draw/HostServices.cpp
		src/draw/McpBridge.cpp
		src/draw/ColumnMarkPio.cpp
		src/draw/ShearWallPio.cpp
		src/draw/DrawUtil.cpp
		src/draw/StructuralMember.cpp
		src/draw/ProgressDialog.cpp
		src/draw/ResultDialog.cpp
		src/draw/SectionPickDialog.cpp
		src/draw/SettingsDialog.cpp
		src/draw/ExecuteDocument.cpp
		src/draw/Grid.cpp
		src/draw/Story.cpp
		src/draw/Floor.cpp
		src/draw/Footing.cpp
		src/draw/Member.cpp
		src/draw/Column.cpp
		src/draw/ColumnMark.cpp
		src/draw/ShearWall.cpp
		src/draw/Rafter.cpp
		src/draw/Roof.cpp
		src/draw/Symbol.cpp
		src/draw/Section.cpp
		src/draw/Sheet.cpp
		src/draw/Tag.cpp
		src/draw/DrawingLabel.cpp
		src/draw/Dimension.cpp
		src/draw/Legend.cpp
		src/draw/TitleBlock.cpp)

	# 殻と本体は**同じ SDK 設定でビルドする**（本体も libVWSDK.a を自分でリンクし、
	# GS_InitializeVCOM を自分で呼ぶ。src/payload/PayloadMain.cpp）。設定を 2 か所へ
	# 重複して書くと片方だけ古くなるので、適用するところを 1 つにまとめてある。
	#
	#   vw_apply_sdk_module(<target> <sources...>)
	#
	# ここに入らないのは「殻か本体かで違うもの」だけ——出力の形（バンドル / .vlb /
	# .vwpayload）と、本体だけがリンクする MinNanoStructureCore。
	function(vw_apply_sdk_module target)
		set(VW_MODULE_SOURCES ${ARGN})

		set_target_properties(${target} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

		# Shared SDK include paths. The platform-specific "OnlyMac"/"OnlyWin" folder
		# is added in the per-platform blocks below.
		target_include_directories(
			${target}
			PRIVATE "${VW_SDK_INCLUDE}"
					"${VW_SDK_INCLUDE}/Kernel"
					"${VW_SDK_INCLUDE}/Interfaces"
					"${VW_SDK_INCLUDE}/VWMM"
					"${CMAKE_CURRENT_SOURCE_DIR}/src")

		# Precompiled header. Every SDK-dependent TU begins with PluginPrefix.h,
		# which pulls in the whole Vectorworks SDK umbrella header — by far the
		# largest thing each TU parses. Compiling it once as a PCH (per target,
		# per language) instead of re-parsing it in every TU is the single biggest
		# reduction in the SDK build's compile time. CMake generates the PCH in the
		# target's own language, so on macOS (where these sources are OBJCXX) it is
		# built as Objective-C++ and on Windows as C++ — matching how each TU is
		# compiled. This also cooperates with a compiler-cache launcher (ccache):
		# with the SDK header behind a stable PCH, unchanged TUs hit the cache.
		# Skipped for the clang-tidy compile database (see VW_ENABLE_PCH).
		if(VW_ENABLE_PCH)
			target_precompile_headers(${target} PRIVATE
									  "${CMAKE_CURRENT_SOURCE_DIR}/src/PluginPrefix.h")
		endif()

		# RELEASE_BLD: link against the Release SDK. VW_BUILD_VERSION/VW_BUILD_BRANCH:
		# build stamp (commit + branch), shown in the dev build picker and the
		# diagnostics log. VW_SHELL_ID: **本体だけの更新で済むかを決める鍵**
		# （src/UpdaterParse.h）。VW_TARGET_VERSION: 対象とする Vectorworks の版（2026 /
		# 2025）。版で SDK の API が違う箇所は `#if VW_TARGET_VERSION >= 2026` で分ける。
		#
		# **ビルドのたびに変わる値をここへ追加しないこと**（時刻など）。この定義は殻と本体の
		# 全 TU に適用されるので、configure ごとに変わる値を入れるとコンパイラキャッシュ
		# （ccache）が毎回すべてヒットしなくなり、CI が全体を再ビルドすることになる。
		target_compile_definitions(
			${target}
			PRIVATE RELEASE_BLD=1
					"VW_BUILD_VERSION=\"${VW_BUILD_VERSION}\""
					"VW_BUILD_BRANCH=\"${VW_BUILD_BRANCH}\""
					"VW_SHELL_ID=\"${VW_SHELL_ID}\""
					"VW_TARGET_VERSION=${VW_TARGET_VERSION}")

		if(APPLE)
			# Build the sources as Objective-C++ (see note on project() above). Set
			# per target so each object is compiled with that target's definitions.
			set_source_files_properties(${VW_MODULE_SOURCES} TARGET_DIRECTORY ${target}
										PROPERTIES LANGUAGE OBJCXX)

			target_include_directories(${target} PRIVATE "${VW_SDK_INCLUDE}/OnlyMac")

			set_target_properties(${target} PROPERTIES OBJCXX_STANDARD 20)
			set_target_properties(${target} PROPERTIES OBJCXX_STANDARD_REQUIRED ON)

			target_compile_options(${target} PRIVATE -stdlib=libc++ -Wno-deprecated-declarations)

			# Link the static SDK library plus the frameworks it depends on. VWMM is a
			# framework shipped inside the SDK; the others are system frameworks.
			target_link_libraries(
				${target}
				PRIVATE "${VW_SDK_LIB}/libVWSDK.a"
						"-F${VW_SDK_LIB}"
						"-framework VWMM"
						"-framework Carbon"
						"-framework Cocoa")
		else()
			target_include_directories(${target} PRIVATE "${VW_SDK_INCLUDE}/OnlyWin")

			set_target_properties(
				${target} PROPERTIES MSVC_RUNTIME_LIBRARY
									 "MultiThreadedDLL" # /MD, matches the SDK libs
			)

			# _WINDOWS switches the SDK headers into their GS_WIN configuration
			# (Config.h). MSVC does not define it on its own, so we must. The rest
			# mirror the SDK's own plug-in build settings (NNA_PluginBuild props).
			target_compile_definitions(
				${target}
				PRIVATE _WINDOWS
						WIN32
						_USRDLL
						_WINDLL
						_WIN_EXTERNAL_
						UNICODE
						_UNICODE
						NDEBUG
						_CRT_SECURE_NO_WARNINGS)

			# /bigobj: the template-heavy SDK headers overflow the default section
			# limit. /wd4996: silence deprecation warnings (parallels the mac flag).
			target_compile_options(${target} PRIVATE /EHsc /bigobj /wd4996)

			# /MP: compile this target's translation units in parallel (MSVC is
			# otherwise single-file-at-a-time within a target); the SDK-heavy TUs
			# dominate the build, so this is a large, free win on multi-core runners.
			# Only for the real MSVC build: CMake's MSVC variable is also true for
			# clang-cl (used by the clang-tidy compile database), where /MP is an
			# unused argument that warnings-as-errors would reject.
			if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
				target_compile_options(${target} PRIVATE /MP)
			endif()

			# The host Vectorworks.exe provides the actual SDK functions through the
			# callback pointer (GS_InitializeVCOM), so we link only the SDK's static
			# library, the VWMM import library, and the two Windows system libs the
			# SDK references.
			target_link_libraries(${target} PRIVATE "${VW_SDK_LIB}/VWSDK.lib"
													"${VW_SDK_LIB}/VWMM.lib" USP10.lib Rpcrt4.lib)
		endif()
	endfunction()

	# add_vw_plugin(<target> <output-name> <bundle-id> <channel> [DEV] [OUTPUT_DIR <dir>])
	#
	# Defines one loadable plug-in ("<output-name>.vwlibrary" bundle on macOS,
	# "<output-name>.vlb" module on Windows). The same sources and the same identity
	# build both kinds; passing DEV compiles them with VW_DEV_BUILD (the prerelease
	# build's extra features, not a different identity. src/BuildConfig.h). The
	# plug-in packages "<output-name>.vwr", whose base name must match the identifier
	# returned by DefaultPluginVWRIdentifier(). OUTPUT_DIR puts the module and its
	# side files in another folder (the dev build of a "both" build, whose file names
	# are the same as the stable build's).
	function(
		add_vw_plugin
		target
		output_name
		bundle_id
		channel)
		cmake_parse_arguments(
			ARG
			"DEV"
			"OUTPUT_DIR"
			""
			${ARGN})

		# --- 殻 ------------------------------------------------------------------
		# MODULE: a plug-in loaded at run time, not linked against. On macOS this
		# becomes the bundle; on Windows it becomes a DLL (renamed to .vlb below).
		add_library(${target} MODULE ${VW_SHELL_SOURCES})
		set_target_properties(${target} PROPERTIES OUTPUT_NAME "${output_name}")
		vw_apply_sdk_module(${target} ${VW_SHELL_SOURCES})

		# --- 本体（ペイロード）-----------------------------------------------------
		# **Vectorworks が読み込むのは上の殻だけで、こちらは殻が自分で dlopen /
		# LoadLibrary する**——だから Vectorworks を再起動せずに入れ替えられる
		# （src/PayloadAbi.h）。
		#
		# 置き場所は**殻の隣**（mac もバンドルの中ではない）。mac のバンドルは署名が
		# リソースまで封をするので、中のファイルを差し替えると署名が壊れる。隣に置けば、
		# 本体を何度置き換えても殻の署名に触れない。拡張子 .vwpayload は Vectorworks に
		# プラグインとして検出させないため（.vlb / .vwlibrary だと Plug-Ins の走査で
		# 検出され、殻と二重に読み込まれてしまう）。
		set(payload_target "${target}Payload")
		add_library(${payload_target} MODULE ${VW_PAYLOAD_SOURCES})
		#
		# ARCHIVE_OUTPUT_NAME: Windows では export を持つ DLL に**インポートライブラリ**が
		# 付いてくる。既定の名前は OUTPUT_NAME 由来なので、殻（`<name>.lib`）と本体で
		# **同じファイルを 2 つのターゲットが作る**ことになり衝突する。本体側だけ名前を
		# ずらす（実行時には使われないファイルで、配布物にも入らない）。
		set_target_properties(
			${payload_target}
			PROPERTIES OUTPUT_NAME "${output_name}"
					   ARCHIVE_OUTPUT_NAME "${output_name}Payload"
					   BUNDLE FALSE
					   PREFIX ""
					   SUFFIX ".vwpayload")
		if(ARG_OUTPUT_DIR)
			# 殻と本体の両方を OUTPUT_DIR へ（Windows のインポートライブラリも、stable の
			# ものと同じ名前なので同じく移す）。$<1:…> は複数構成のジェネレータ（Visual
			# Studio）が構成ごとのフォルダを足さないようにするため。
			set_target_properties(
				${target} ${payload_target}
				PROPERTIES LIBRARY_OUTPUT_DIRECTORY "$<1:${ARG_OUTPUT_DIR}>"
						   RUNTIME_OUTPUT_DIRECTORY "$<1:${ARG_OUTPUT_DIR}>"
						   ARCHIVE_OUTPUT_DIRECTORY "$<1:${ARG_OUTPUT_DIR}>")
		endif()
		vw_apply_sdk_module(${payload_target} ${VW_PAYLOAD_SOURCES})

		# The SDK-free Phase-1 code (core/ + parse/). **殻はこれをリンクしない**——
		# 解析も描画も本体の側にあるので、殻が core/ を引く理由が無い。
		target_link_libraries(${payload_target} PRIVATE MinNanoStructureCore)

		# 片方だけ作っても実機では動かない（殻は本体を隣から読む）。
		add_dependencies(${target} ${payload_target})

		if(ARG_DEV)
			target_compile_definitions(${target} PRIVATE VW_DEV_BUILD=1)
			target_compile_definitions(${payload_target} PRIVATE VW_DEV_BUILD=1)
		endif()

		if(APPLE)
			# Fill in a per-target Info.plist from the shared template. The channel
			# placeholder is deliberately NOT called VW_BUILD_CHANNEL: that name is
			# the cache option above, whose domain includes "both", while the plist
			# records the single build kind THIS target is ("stable"/"dev").
			set(VW_BUNDLE_NAME "${output_name}")
			set(VW_BUNDLE_ID "${bundle_id}")
			set(VW_PLUGIN_CHANNEL "${channel}")
			# VW_BUILD_BRANCH / VW_BUILD_VERSION / VW_SHELL_ID come from the parent scope.
			set(plist "${CMAKE_CURRENT_BINARY_DIR}/${target}-Info.plist")
			configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/Module-Info.plist.in" "${plist}" @ONLY)

			set_target_properties(
				${target}
				PROPERTIES BUNDLE TRUE
						   BUNDLE_EXTENSION "vwlibrary"
						   MACOSX_BUNDLE_INFO_PLIST "${plist}")
		else()
			# Windows: build a .vlb (a DLL) that self-exports plugin_module_main via
			# __declspec(dllexport) (see GS_EXTERNAL_ENTRY in the SDK's Config.h).
			set_target_properties(${target} PROPERTIES PREFIX "" SUFFIX ".vlb")
		endif()

		# --- Package "<output-name>.vwr" -----------------------------------------
		# The SDK's BuildVWR tool reads resources/<output-name>.vwr and, in Release
		# mode, writes a no-compression zip. On macOS it goes inside the bundle at
		# Contents/Resources; on Windows it sits next to the .vlb module.
		set(vwr_src "${CMAKE_CURRENT_SOURCE_DIR}/resources/${output_name}.vwr")
		# **登録の文字列と別に持つ中身は `resources/common.vwr` に置き**、包む前に
		# 作業用のコピーへ重ねる（MCP ブリッジのパレットの HTML。Extensions/ExtMcpPalette.h）。
		set(vwr_common "${CMAKE_CURRENT_SOURCE_DIR}/resources/common.vwr")
		# 作業用のコピーはターゲットごと（"both" では 2 つのターゲットが同じ名前の .vwr を包む）。
		set(vwr_stage "${CMAKE_CURRENT_BINARY_DIR}/vwr-stage/${target}/${output_name}.vwr")
		if(EXISTS "${VW_BUILDVWR}")
			if(APPLE)
				add_custom_command(
					TARGET ${target}
					POST_BUILD
					COMMAND "${CMAKE_COMMAND}" -E make_directory
							"$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources"
					COMMAND "${CMAKE_COMMAND}" -E remove_directory "${vwr_stage}"
					COMMAND "${CMAKE_COMMAND}" -E copy_directory "${vwr_src}" "${vwr_stage}"
					COMMAND "${CMAKE_COMMAND}" -E copy_directory "${vwr_common}" "${vwr_stage}"
					COMMAND
						"${CMAKE_COMMAND}" -E env "VWR_INPUT=${vwr_stage}"
						"VWR_OUTPUT=$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/${output_name}.vwr"
						"VWR_MODE=Release" "${VW_BUILDVWR}"
					VERBATIM
					COMMENT "Packaging ${output_name}.vwr resource into the bundle")
			else()
				add_custom_command(
					TARGET ${target}
					POST_BUILD
					COMMAND "${CMAKE_COMMAND}" -E remove_directory "${vwr_stage}"
					COMMAND "${CMAKE_COMMAND}" -E copy_directory "${vwr_src}" "${vwr_stage}"
					COMMAND "${CMAKE_COMMAND}" -E copy_directory "${vwr_common}" "${vwr_stage}"
					COMMAND
						"${CMAKE_COMMAND}" -E env "VWR_INPUT=${vwr_stage}"
						"VWR_OUTPUT=$<TARGET_FILE_DIR:${target}>/${output_name}.vwr"
						"VWR_MODE=Release" "VWR_7ZCMD=${VW_BUILDVWR_7Z}" "${VW_BUILDVWR}"
					VERBATIM
					COMMENT "Packaging ${output_name}.vwr resource next to the module")
			endif()
		endif()

		# --- Bundle the scripts the installed plug-in drives ----------------------
		# See src/Updater.cpp. macOS reads Contents/Resources/<name>.sh from inside
		# the bundle; Windows reads <name>.ps1 from next to the .vlb.
		#
		#   vw-update    自動アップデート（殻が入口から走らせる。MCP の vw_update も同じ）
		#   vw-token     トークンの在り処。**vw-update が source する**ので、片方だけ配ると
		#                認証が無効になる（認証なしのまま続くが、1 時間 60 回の制限に達する。
		#                scripts/vw-token.sh の冒頭。M27）
		if(APPLE)
			add_custom_command(
				TARGET ${target}
				POST_BUILD
				COMMAND "${CMAKE_COMMAND}" -E make_directory
						"$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources"
				COMMAND
					"${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/scripts/vw-update.sh"
					"$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/vw-update.sh"
				COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/scripts/vw-token.sh"
						"$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/vw-token.sh"
				VERBATIM
				COMMENT "Bundling vw-update.sh / vw-token.sh into ${output_name}")
		else()
			# Windows has no Info.plist, so stamp the build commit into a sidecar
			# "<name>.commit" file next to the module. The updater reads it to tell
			# which build is installed (the mac side reads VWBuildCommit from the
			# plist instead). Written at configure time from the parent-scope stamp.
			set(commit_file "${CMAKE_CURRENT_BINARY_DIR}/${target}.commit")
			file(WRITE "${commit_file}" "${VW_BUILD_VERSION}\n")
			# ブランチも同じやり方で控える（mac 側は Info.plist の VWBuildBranch）。
			# **別のブランチのビルドへ乗り換えたことを覚えている唯一の場所**で、殻に
			# コンパイルされた VW_BUILD_BRANCH は本体だけを入れ替えたあと前のブランチを
			# 名乗ったままになる（src/UpdaterParse.h の ResolveCurrentDevBuild と、
			# scripts/vw-update.ps1 の Get-InstalledBranch）。
			set(branch_file "${CMAKE_CURRENT_BINARY_DIR}/${target}.branch")
			file(WRITE "${branch_file}" "${VW_BUILD_BRANCH}\n")
			# 殻の ID も同じやり方で控える。**「本体だけ入れ替えれば済むか」をアップデータが
			# 判断する材料**で、mac 側は Info.plist の VWShellId から読む
			# （scripts/vw-update.ps1 の Get-InstalledShellId と対）。
			set(shell_id_file "${CMAKE_CURRENT_BINARY_DIR}/${target}.shell-id")
			file(WRITE "${shell_id_file}" "${VW_SHELL_ID}\n")
			add_custom_command(
				TARGET ${target}
				POST_BUILD
				COMMAND
					"${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/scripts/vw-update.ps1"
					"$<TARGET_FILE_DIR:${target}>/vw-update.ps1"
				COMMAND
					"${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/scripts/vw-token.ps1"
					"$<TARGET_FILE_DIR:${target}>/vw-token.ps1"
				COMMAND "${CMAKE_COMMAND}" -E copy "${commit_file}"
						"$<TARGET_FILE_DIR:${target}>/${output_name}.commit"
				COMMAND "${CMAKE_COMMAND}" -E copy "${branch_file}"
						"$<TARGET_FILE_DIR:${target}>/${output_name}.branch"
				COMMAND "${CMAKE_COMMAND}" -E copy "${shell_id_file}"
						"$<TARGET_FILE_DIR:${target}>/${output_name}.shell-id"
				VERBATIM
				COMMENT
					"Bundling vw-update.ps1 / vw-token.ps1 and build stamps next to ${output_name}")
		endif()
	endfunction()

	# The release build (from main) and the prerelease build (from pull requests) of
	# the one plug-in. VW_BUILD_CHANNEL selects which to build; CI narrows this to the
	# single kind it will publish (see the option's definition above), while a local
	# "both" builds the pair, the dev one in "dev/".
	if(NOT VW_BUILD_CHANNEL MATCHES "^(stable|dev|both)$")
		message(FATAL_ERROR "VW_BUILD_CHANNEL must be 'stable', 'dev' or 'both' "
							"(got '${VW_BUILD_CHANNEL}').")
	endif()

	if(VW_BUILD_CHANNEL STREQUAL "stable" OR VW_BUILD_CHANNEL STREQUAL "both")
		add_vw_plugin(MinNanoStructure "min-nano_structure" "io.github.min-nano.structure" "stable")
	endif()
	if(VW_BUILD_CHANNEL STREQUAL "dev" OR VW_BUILD_CHANNEL STREQUAL "both")
		set(_vw_dev_output_dir "")
		if(VW_BUILD_CHANNEL STREQUAL "both")
			set(_vw_dev_output_dir "${CMAKE_CURRENT_BINARY_DIR}/dev")
		endif()
		add_vw_plugin(
			MinNanoStructureDev
			"min-nano_structure"
			"io.github.min-nano.structure"
			"dev"
			DEV
			OUTPUT_DIR
			"${_vw_dev_output_dir}")
	endif()

endif() # VW_BUILD_PLUGIN

# --- Unit tests --------------------------------------------------------------
# SDK-free tests: the import's parse side (src/core/ + src/parse/, via the
# MinNanoStructureCore library) and the updater's parsing/quoting/path helpers. They
# build on any platform, so a fast Linux job can run them and measure coverage.
if(VW_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()

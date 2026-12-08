#!/usr/bin/env bash
#
#	vw-update.test.sh
#
#	Unit tests for the macOS updater back end (scripts/vw-update.sh). They cover
#	the machine-readable modes the plug-in actually drives — q-stable, q-dev and
#	do-install — plus the helpers they build on (asset_url,
#	installed_commit).
#
#	The script is SOURCED (its `main` is guarded, see the tail of vw-update.sh),
#	so the real functions run in-process and we override just their outermost
#	I/O leaves with fakes:
#
#	  * jval        the JSON boundary. Real jval shells out to `plutil`, which is
#	                macOS-only; here it is emulated with python3 so the REAL
#	                asset_url / q_stable / q_dev logic runs against JSON fixtures
#	                on a plain Linux runner. (This mirrors the C++ tests, which
#	                also run SDK-free on Linux — see tests/README.md.)
#	  * api_get     returns a fixture instead of hitting the GitHub REST API.
#	  * download    copies a local fixture zip instead of downloading one.
#	  * installed_commit  returns a canned commit (real one needs macOS
#	                      PlistBuddy); its "no bundle -> none" branch is still
#	                      exercised directly below.
#
#	This is the shell counterpart to the C++ IUpdaterHost fake in
#	tests/UpdaterFlowTests.cpp: the script is the unit, the stubs are the test
#	doubles. It is NOT an end-to-end test (that would run the real script on a
#	Mac against the live GitHub API).
#
#	The macOS-only surface — osascript dialogs, codesign/xattr re-signing,
#	PlistBuddy — is inherently unrunnable off a Mac and is left to manual /
#	end-to-end testing, exactly as the C++ side leaves the dladdr/gSDK glue.
#

set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="${HERE}/../scripts/vw-update.sh"

# ---------------------------------------------------------------------------
# Missing-tool policy. On a developer box a missing helper skips gracefully
# (exit 0) so `ctest` stays green without the macOS back-end deps installed.
# In CI, though, a silent skip would let the suite "pass" without ever running
# a single check — so when VW_REQUIRE_SCRIPT_TESTS is set (the Tests workflow
# sets it), a missing tool is a HARD FAILURE instead. Common falsy spellings
# count as unset so `VW_REQUIRE_SCRIPT_TESTS=0` still means "skip is OK".
# ---------------------------------------------------------------------------
REQUIRE_TOOLS="${VW_REQUIRE_SCRIPT_TESTS:-}"
case "$REQUIRE_TOOLS" in
	'' | 0 | off | OFF | false | FALSE | no | NO) REQUIRE_TOOLS="" ;;
esac

# skip_or_fail <reason> — SKIP (exit 0) locally, ERROR (exit 1) when tests are
# required, so a missing dependency can never masquerade as a passing run in CI.
skip_or_fail() {
	if [ -n "$REQUIRE_TOOLS" ]; then
		echo "ERROR vw-update.test.sh: $1 (VW_REQUIRE_SCRIPT_TESTS is set, refusing to skip)." >&2
		exit 1
	fi
	echo "SKIP vw-update.test.sh: $1."
	exit 0
}

for tool in python3 unzip zip; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		skip_or_fail "'$tool' not found (macOS updater back-end tests need it)"
	fi
done
if [ ! -f "$SCRIPT" ]; then
	skip_or_fail "$SCRIPT not found"
fi

# ---------------------------------------------------------------------------
# Tiny assertion harness, styled after tests/TestFramework.h (t / check_eq /
# check_contains, a summary line, non-zero exit on any failure).
# ---------------------------------------------------------------------------
TESTS_RUN=0
TESTS_FAILED=0
CURRENT="(none)"

t() { CURRENT="$1"; }

check_eq() { # actual expected [label]
	TESTS_RUN=$((TESTS_RUN + 1))
	if [ "$1" != "$2" ]; then
		TESTS_FAILED=$((TESTS_FAILED + 1))
		printf 'FAIL [%s] %s\n  expected: %s\n  actual:   %s\n' \
			"$CURRENT" "${3:-values differ}" "$2" "$1"
	fi
}

check_contains() { # haystack needle [label]
	TESTS_RUN=$((TESTS_RUN + 1))
	case "$1" in
		*"$2"*) : ;;
		*)
			TESTS_FAILED=$((TESTS_FAILED + 1))
			printf 'FAIL [%s] %s\n  missing:  %s\n  in:       %s\n' \
				"$CURRENT" "${3:-substring not found}" "$2" "$1"
			;;
	esac
}

check_not_contains() { # haystack needle [label]
	TESTS_RUN=$((TESTS_RUN + 1))
	case "$1" in
		*"$2"*)
			TESTS_FAILED=$((TESTS_FAILED + 1))
			printf 'FAIL [%s] %s\n  unexpected: %s\n  in:         %s\n' \
				"$CURRENT" "${3:-substring present}" "$2" "$1"
			;;
		*) : ;;
	esac
}

# ---------------------------------------------------------------------------
# Load the script under test, then install the fakes. Sourcing turns on the
# script's own `set -euo pipefail`; relax it here so a stubbed non-zero return
# cannot abort the harness. Each function under test is still invoked inside a
# `set -euo pipefail` subshell (RUN, below) so its real behaviour is preserved.
# ---------------------------------------------------------------------------
# shellcheck source=/dev/null
source "$SCRIPT"
set +e +u +o pipefail

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# --- Fakes ----------------------------------------------------------------
# jval: emulate `plutil -extract <keypath> raw -o - <file>` for the dotted,
# possibly-indexed keypaths the script uses (e.g. "assets.0.name"). Always
# exits 0 (prints nothing when the key is absent), exactly like the real jval's
# trailing `|| true`, so a missing key never trips the caller's `set -e`.
jval() { # json-file, keypath
	python3 - "$1" "$2" <<'PY' || true
import json, sys
path, keypath = sys.argv[1], sys.argv[2]
try:
    with open(path) as fh:
        node = json.load(fh)
    for part in keypath.split('.'):
        node = node[int(part)] if isinstance(node, list) else node[part]
    if isinstance(node, bool):
        print('true' if node else 'false')
    elif node is None:
        sys.exit(1)
    else:
        print(node)
except Exception:
    sys.exit(1)
PY
}

# api_get: copy the fixture selected for this endpoint into a fresh temp file and
# hand it back in VW_API_FILE — the real api_get leaves a temp file the caller
# then `rm`s, so we must NOT hand back the fixture itself.
#
# 失敗の作り分けは 2 つ。VW_TEST_API_FAIL が「取れなかった」（オフライン等）で、
# VW_TEST_API_REASON を添えると**実物が VW_API_ERROR へ入れる理由**を真似できる
# （API 制限のときの文面がそのまま error= の行に載ることを確かめる）。
api_get() { # api-subpath
	VW_API_FILE=""
	VW_API_ERROR="${VW_TEST_API_REASON:-}"
	[ -n "${VW_TEST_API_FAIL:-}" ] && return 1
	local fixture=""
	case "$1" in
		releases/latest) fixture="${VW_TEST_STABLE_JSON:-}" ;;
		*"&page=2") fixture="${VW_TEST_RELEASES_PAGE2_JSON:-}" ;;
		releases*) fixture="${VW_TEST_RELEASES_JSON:-}" ;;
	esac
	[ -n "$fixture" ] && [ -f "$fixture" ] || return 1
	local f
	f="$(mktemp)"
	cp "$fixture" "$f"
	VW_API_FILE="$f"
}

# download: copy a local fixture zip to the requested output path. VW_TEST_DL_FAIL
# simulates a failed download.
download() { # url, out-file
	[ -n "${VW_TEST_DL_FAIL:-}" ] && return 1
	[ -n "${VW_TEST_DL_ZIP:-}" ] && [ -f "$VW_TEST_DL_ZIP" ] || return 1
	cp "$VW_TEST_DL_ZIP" "$2"
}

# installed_commit: the real one reads Info.plist via macOS PlistBuddy; return a
# canned value here (VW_TEST_INSTALLED, default "none"). The genuine
# "no bundle -> none" branch is unstubbed and tested separately below.
installed_commit() { printf '%s\n' "${VW_TEST_INSTALLED:-none}"; }

# installed_branch: 同上（実物はインストール済みバンドルの Info.plist から VWBuildBranch を
# 読む）。既定は空＝「どのブランチのビルドが入っているか分からない」で、プラグイン側は
# ビルド一覧の sha 照合か、最後に殻の値へフォールバックする（src/UpdaterParse.h の
# ResolveCurrentDevBuild）。
installed_branch() { printf '%s\n' "${VW_TEST_INSTALLED_BRANCH:-}"; }

# installed_shell_id: 同上（実物はインストール済みバンドルの Info.plist から VWShellId を
# PlistBuddy で読む）。既定は空＝「殻の新旧を判断できない」で、do_install はその行を
# 出さない（src/UpdaterParse.h の NeedsRestartAfterInstall は安全側＝再起動へ倒れる）。
installed_shell_id() { printf '%s\n' "${VW_TEST_SHELL_ID:-}"; }

# codesign / xattr are macOS Gatekeeper tools do_install calls; no-op them so the
# install path runs cleanly (and quietly) on Linux.
codesign() { return 0; }
xattr() { return 0; }

# RUN: invoke a script function in a faithful `set -euo pipefail` subshell and
# capture its stdout. The subshell inherits the fakes defined above.
RUN() { ( set -euo pipefail; "$@" ); }

# --- Fixtures -------------------------------------------------------------
STABLE_JSON="$WORK/stable.json"
cat >"$STABLE_JSON" <<'JSON'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "min-nano-ifc-import.vwlibrary.zip",
      "browser_download_url": "https://example.test/dl/min-nano-ifc-import.vwlibrary.zip" },
    { "name": "notes.txt",
      "browser_download_url": "https://example.test/dl/notes.txt" }
  ]
}
JSON

RELEASES_JSON="$WORK/releases.json"
# 一覧は新しいものから並ぶ（GitHub の API と同じ）。feature/x には push 2 回分のプレリリースが
# あり、新しい方だけが並ぶべき。dev-feature-old は以前の転がりタグ（別の名前の開発版
# min-nano_structureDev を配っていた）で、開発版ビルドとして扱わない。
cat >"$RELEASES_JSON" <<'JSON'
[
  { "tag_name": "0.0.0-zzz9999", "name": "Stable (zzz9999)", "target_commitish": "zzz9999",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/stable.zip" } ] },
  { "tag_name": "dev-feature-x-12-aaa1111", "name": "Dev: feature/x (aaa1111)", "target_commitish": "aaa1111ccc",
    "body": "channel=dev\nbranch=feature/x\ncommit=aaa1111ccc\n",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/x.zip" } ] },
  { "tag_name": "dev-feature-y-13-bbb2222", "name": "Dev: feature/y (bbb2222)", "target_commitish": "bbb2222ddd",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/y.zip" } ] },
  { "tag_name": "dev-feature-x-12-0011111", "name": "Dev: feature/x (0011111)", "target_commitish": "0011111fff",
    "body": "channel=dev\nbranch=feature/x\ncommit=0011111fff\n",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/x-old.zip" } ] },
  { "tag_name": "dev-14-ccc3333", "name": "Dev: feature/z (ccc3333)", "target_commitish": "ccc3333eee",
    "assets": [ { "name": "unrelated.zip",
                  "browser_download_url": "https://example.test/dl/z.zip" } ] },
  { "tag_name": "dev-feature-old", "name": "Dev: feature/old (ddd4444)", "target_commitish": "ddd4444fff",
    "body": "channel=dev\nbranch=feature/old\n",
    "assets": [ { "name": "min-nano_structureDev.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/old.zip" } ] }
]
JSON

export VW_TEST_STABLE_JSON="$STABLE_JSON"
export VW_TEST_RELEASES_JSON="$RELEASES_JSON"

# Build a real "min-nano-ifc-import.vwlibrary.zip" for the do-install tests, and a
# malformed one whose top-level dir has the wrong name.
# 本体（"<name>.vwpayload"）も一緒に入れる——**実際のリリース zip と同じ形**にしないと、
# 殻だけ入れて本体を入れ漏らす退行を検出できない（src/PayloadAbi.h）。
build_zip() { # zip-path, bundle-dir-name
	local dir="$WORK/stage-$$-$RANDOM"
	local name="${2%.vwlibrary}"
	mkdir -p "$dir/$2/Contents"
	printf 'plist\n' >"$dir/$2/Contents/Info.plist"
	printf 'payload\n' >"$dir/$name.vwpayload"
	( cd "$dir" && zip -qr "$1" "$2" "$name.vwpayload" )
	rm -rf "$dir"
}
GOOD_ZIP="$WORK/good.zip"
BAD_ZIP="$WORK/bad.zip"
build_zip "$GOOD_ZIP" "min-nano-ifc-import.vwlibrary"
build_zip "$BAD_ZIP" "WrongName.vwlibrary"

# ===========================================================================
# asset_url — pick a browser_download_url out of an assets array by file name.
# ===========================================================================
t "asset_url finds the matching asset"
out="$(RUN asset_url "$STABLE_JSON" "assets" "min-nano-ifc-import.vwlibrary.zip")"
check_eq "$out" "https://example.test/dl/min-nano-ifc-import.vwlibrary.zip" "asset_url returns the URL"

t "asset_url returns nothing for an unknown asset"
out="$(RUN asset_url "$STABLE_JSON" "assets" "does-not-exist.zip" || true)"
check_eq "$out" "" "asset_url is empty when no asset matches"

# ===========================================================================
# installed_commit — the "no bundle installed -> none" branch (the PlistBuddy
# branch is macOS-only). Run the REAL function, not the canned fake.
# ===========================================================================
t "installed_commit is 'none' when the bundle is absent"
# Re-source the script inside the subshell to restore the REAL installed_commit
# (our fake shadows it in the parent), then call its no-bundle branch — that
# path needs no macOS tools, so it runs on Linux. The parent's fake is intact.
out="$( set -euo pipefail
	# shellcheck source=/dev/null
	source "$SCRIPT"
	installed_commit "$WORK/nope.vwlibrary" )"
check_eq "$out" "none" "absent bundle -> none"

# ===========================================================================
# q-stable — installed / latest / url lines, and the offline / incomplete paths.
# ===========================================================================
t "q_stable reports installed, 7-char latest and the asset url"
out="$(VW_TEST_INSTALLED=abc1234 RUN q_stable)"
check_contains "$out" "installed=abc1234" "installed line"
check_contains "$out" "latest=abc1234" "latest is the 7-char commit prefix"
check_contains "$out" "url=https://example.test/dl/min-nano-ifc-import.vwlibrary.zip" "url line"

t "q_stable reports installed=none when nothing is installed"
out="$(VW_TEST_INSTALLED=none RUN q_stable)"
check_contains "$out" "installed=none" "installed=none"
check_contains "$out" "latest=abc1234" "latest still present"

t "q_stable emits an error line when the API is unreachable"
out="$(VW_TEST_API_FAIL=1 RUN q_stable)"
check_contains "$out" "error=" "offline -> error= line"
check_not_contains "$out" "latest=" "no latest when offline"

# ===========================================================================
# q-dev — installed / installed-branch lines + one TSV row per branch: its newest
# prerelease tagged dev-<slug>-<PR>-<sha> that has a downloadable min-nano-ifc-import asset
# (the release, the asset-less dev build and the old rolling dev-<branch> tag are
# skipped). Each row ends with the branch read from the release body.
# ===========================================================================
t "q_dev lists only dev-* builds that have a downloadable asset"
out="$(VW_TEST_INSTALLED=run1234 VW_TEST_INSTALLED_BRANCH=feature/x RUN q_dev)"
check_contains "$out" "installed=run1234" "installed line first"
# **入っているビルドのブランチも出す。** 別のブランチのビルドへ乗り換えたことを記録して
# いるのはディスク上の刻印だけで、殻にコンパイルされた値は前のブランチを名乗ったままに
# なる（src/UpdaterParse.h の ResolveCurrentDevBuild）。
check_contains "$out" "installed-branch=feature/x" "installed-branch line"
# **5 列目はリリース本文（notes）の branch=。** 取り込みのついでの確認が「いま動いて
# いるのと同じブランチのビルド」だけを対象にするために要る（src/UpdaterFlow.cpp）。
check_contains "$out" $'build\taaa1111\tDev: feature/x (aaa1111)\thttps://example.test/dl/x.zip\tfeature/x' \
	"feature/x row carries the branch from the release body"
# **ブランチごとに最新の 1 つだけ。** タグは push ごとに新しく付くので、古い方も一覧に在る。
check_not_contains "$out" "x-old.zip" "the older prerelease of feature/x is not listed"
check_not_contains "$out" "old.zip" "the old rolling dev-<branch> tag is not a dev build"
# 本文に branch= が無いリリースでは空欄になる（プラグイン側は照合できず何もしない）。
check_contains "$out" $'build\tbbb2222\tDev: feature/y (bbb2222)\thttps://example.test/dl/y.zip\t' \
	"feature/y row (no body) leaves the branch empty"
check_not_contains "$out" "feature/z" "asset-less dev build is skipped"
check_not_contains "$out" $'build\tzzz9999' "the stable (non dev-*) release is skipped"

# **一覧は 1 ページ（100 件）で止めない。** main への push ごとのリリースと PR への push ごとの
# プレリリースが増えて消えないので、古いブランチのビルドは 2 ページ目以降へ押し出される。
# ブランチごとの「最新の 1 つ」はページを跨いで判定する。
t "q_dev reads every page of the release list"
python3 - "$WORK/page1.json" "$WORK/page2.json" <<'PY'
import json, sys
def dev(tag, branch, sha, url):
    return {"tag_name": tag, "name": "Dev: %s (%s)" % (branch, sha), "target_commitish": sha + "000",
            "body": "channel=dev\nbranch=%s\n" % branch,
            "assets": [{"name": "min-nano-ifc-import.vwlibrary.zip", "browser_download_url": url}]}
page1 = [dev("dev-feature-x-12-aaa1111", "feature/x", "aaa1111", "https://example.test/dl/x.zip")]
page1 += [{"tag_name": "0.0.0-%07x" % i, "name": "Stable", "target_commitish": "%07x" % i, "assets": []}
          for i in range(99)]
page2 = [dev("dev-feature-x-12-0011111", "feature/x", "0011111", "https://example.test/dl/x-old.zip"),
         dev("dev-feature-w-9-eee5555", "feature/w", "eee5555", "https://example.test/dl/w.zip")]
json.dump(page1, open(sys.argv[1], "w"))
json.dump(page2, open(sys.argv[2], "w"))
PY
out="$(VW_TEST_RELEASES_JSON="$WORK/page1.json" VW_TEST_RELEASES_PAGE2_JSON="$WORK/page2.json" \
	VW_TEST_INSTALLED=run1234 RUN q_dev)"
check_contains "$out" "https://example.test/dl/x.zip" "the newest feature/x build on page 1"
check_contains "$out" $'build\teee5555\tDev: feature/w (eee5555)\thttps://example.test/dl/w.zip\tfeature/w' \
	"a branch whose builds are only on page 2 is listed"
check_not_contains "$out" "x-old.zip" "an older build on page 2 does not repeat feature/x"

t "q_dev leaves installed-branch empty when the stamp cannot be read"
out="$(VW_TEST_INSTALLED=run1234 RUN q_dev)"
check_contains "$out" "installed-branch=" "installed-branch line is still present"
check_not_contains "$out" "installed-branch=feature" "…but carries no branch"

t "installed_branch is empty when the bundle is absent"
# installed_commit と同じ理屈で、実物の「バンドルが無い」分岐だけを呼ぶ（PlistBuddy の分岐は
# macOS 専用）。親のフェイクはそのまま。
out="$( set -euo pipefail
	# shellcheck source=/dev/null
	source "$SCRIPT"
	installed_branch "$WORK/nope.vwlibrary" )"
check_eq "$out" "" "absent bundle -> empty branch"

t "q_dev emits an error line when the API is unreachable"
out="$(VW_TEST_API_FAIL=1 RUN q_dev)"
check_contains "$out" "error=" "offline -> error= line"

# **理由を必ず添える。** 往復は無人で実行されるので、パレットに出るこの 1 行だけが手掛かりに
# なる（実機 M27: 1 分ごとの確認が GitHub の API 制限に達していたのに、「リリース一覧を
# 取得できませんでした。」としか出ず、ネットワークが切れたようにしか見えなかった）。
t "q_dev carries the reason api_get left behind"
out="$(VW_TEST_API_FAIL=1 VW_TEST_API_REASON="GitHub の API 制限に達しました（認証なしは 1 時間 60 回）。あと 37 分で戻ります。" \
	RUN q_dev)"
check_contains "$out" "リリース一覧を取得できませんでした。理由: GitHub の API 制限" \
	"the q-dev error line names the rate limit"
check_contains "$out" "あと 37 分で戻ります。" "…and when it comes back"
check_eq "$(printf '%s' "$out" | wc -l | tr -d ' ')" "0" "still a single line (no newline inside)"

t "q_stable carries the reason too"
out="$(VW_TEST_API_FAIL=1 VW_TEST_API_REASON="GitHub が HTTP 500 を返しました。" RUN q_stable)"
check_contains "$out" "error=最新のリリースを取得できませんでした。理由: GitHub が HTTP 500" \
	"the q-stable error line names the HTTP status"

# ===========================================================================
# api_get の理由づくり（curl_reason / header_value / http_reason）。**ここは SDK も
# ネットワークも要らない純粋な文字列**なので、Linux のランナーでそのまま走る。
# ===========================================================================
t "curl_reason names the common network failures"
check_contains "$(RUN curl_reason 6)" "DNS" "curl 6 -> DNS"
check_contains "$(RUN curl_reason 28)" "タイムアウト" "curl 28 -> timeout"
check_contains "$(RUN curl_reason 99)" "curl 終了コード 99" "unknown code -> the number"

t "header_value reads the last occurrence, case-insensitively"
HDR="$WORK/headers.txt"
printf 'HTTP/2 301\r\nX-RateLimit-Remaining: 42\r\n\r\nHTTP/2 403\r\nX-RateLimit-Remaining: 0\r\nx-ratelimit-reset: 1700000000\r\n\r\n' > "$HDR"
check_eq "$(RUN header_value "$HDR" x-ratelimit-remaining)" "0" "the last header block wins"
check_eq "$(RUN header_value "$HDR" x-ratelimit-reset)" "1700000000" "reset is read"
check_eq "$(RUN header_value "$HDR" x-nothing)" "" "a missing header is empty"

t "http_reason tells the rate limit apart from everything else"
printf 'HTTP/2 403\r\nx-ratelimit-remaining: 0\r\nx-ratelimit-reset: %s\r\n\r\n' "$(( $(date +%s) + 600 ))" > "$HDR"
out="$(RUN http_reason 403 "$HDR" "")"
check_contains "$out" "認証なしは 1 時間 60 回" "unauthenticated -> the 60/hour ceiling"
check_contains "$out" "あと 10 分で戻ります。" "…and the reset time"
out="$(RUN http_reason 403 "$HDR" "sometoken")"
check_contains "$out" "1 時間 5000 回" "with a token -> the 5000/hour ceiling"
printf 'HTTP/2 500\r\n\r\n' > "$HDR"
check_contains "$(RUN http_reason 500 "$HDR" "")" "HTTP 500" "anything else -> the status"
# 403 でも残りがあるなら制限ではない（二次制限など）。制限だと言い切らない。
printf 'HTTP/2 403\r\nx-ratelimit-remaining: 30\r\n\r\n' > "$HDR"
check_contains "$(RUN http_reason 403 "$HDR" "")" "HTTP 403" "403 with quota left is not the rate limit"

# ===========================================================================
# do-install — download + unzip + atomic swap into VW_PLUGINS_DIR, and its
# error paths. Uses the real unzip / cp / mv; only download + codesign/xattr are
# faked.
# ===========================================================================
t "do_install installs the bundle and prints ok"
dest="$WORK/plugins-ok"
mkdir -p "$dest"
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$GOOD_ZIP" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_eq "$out" "ok" "do_install prints ok"
# **プラグインは自分のフォルダを 1 つ持つ**（<Plug-Ins>/<name>/。scripts/vw-install.sh）。
# 予備の配置もそこへ入れる——読む側（installed_bundle）と食い違わせないため。
if [ -f "$dest/min-nano-ifc-import/min-nano-ifc-import.vwlibrary/Contents/Info.plist" ]; then installed=yes; else installed=no; fi
check_eq "$installed" "yes" "the .vwlibrary landed in the plug-in's own folder"
# **本体も入っていること。** 殻だけ入れて本体を入れ漏らすと、次の起動でプラグインは
# 何もできなくなる（src/PayloadHost.cpp が「本体が見つかりません」と言うだけ）。
if [ -f "$dest/min-nano-ifc-import/min-nano-ifc-import.vwpayload" ]; then installed=yes; else installed=no; fi
check_eq "$installed" "yes" "the .vwpayload landed next to the bundle"

t "do_install reports the installed shell id so the plug-in can skip the restart"
dest="$WORK/plugins-shellid"
mkdir -p "$dest"
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$GOOD_ZIP" VW_TEST_SHELL_ID="abc123def456" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_contains "$out" "installed-shell=abc123def456" "prints the installed shell id"
check_contains "$out" "ok" "still prints ok"

t "do_install omits the shell id line when it cannot be read"
dest="$WORK/plugins-noshellid"
mkdir -p "$dest"
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$GOOD_ZIP" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_eq "$out" "ok" "no shell id -> just ok (the plug-in then asks to restart)"

t "do_install reports a download failure"
dest="$WORK/plugins-dlfail"
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_FAIL=1 \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_contains "$out" "error=" "download failure -> error= line"

t "do_install reports a zip missing the expected bundle"
dest="$WORK/plugins-badzip"
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$BAD_ZIP" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_contains "$out" "error=" "wrong bundle name -> error= line"

t "do_install rejects missing arguments"
out="$(RUN do_install "" "")"
check_contains "$out" "error=" "empty args -> error= line"

# ===========================================================================
# plugin_dir / installed_bundle — **プラグインは自分のフォルダを 1 つ持つ**。ここが
# インストーラ（scripts/vw-install.sh の同名関数）とずれると、入れた場所と読む場所が
# 食い違い、「更新したのに古いままに見える」事故になる。**渡された先が既にその
# フォルダなら追加しない**のが要点で、これを守れないと更新のたびに入れ子が深くなる。
# ===========================================================================
t "plugin_dir appends the plug-in's own folder"
check_eq "$(RUN plugin_dir "/x/Plug-Ins" "min-nano-ifc-import")" "/x/Plug-Ins/min-nano-ifc-import" \
	"Plug-Ins -> Plug-Ins/<name>"

t "plugin_dir does not nest when it is already the plug-in's folder"
check_eq "$(RUN plugin_dir "/x/Plug-Ins/min-nano-ifc-import" "min-nano-ifc-import")" \
	"/x/Plug-Ins/min-nano-ifc-import" "already there -> unchanged"

t "installed_bundle points inside the plug-in's own folder"
check_eq "$(VW_PLUGINS_DIR=/x/Plug-Ins RUN installed_bundle "min-nano-ifc-import")" \
	"/x/Plug-Ins/min-nano-ifc-import/min-nano-ifc-import.vwlibrary" "bundle path"

# ===========================================================================
# plugin_zip_url — the distribution zip is found by exact name, and STILL found
# after the asset is renamed. **これが機能しないと、アセット名を変えた瞬間に
# インストール済みの古いアップデータからは何もダウンロードできなくなる**（利用者は
# 手動でダウンロードするしかなくなる）。
# ===========================================================================
RENAMED_JSON="$WORK/renamed.json"
cat >"$RENAMED_JSON" <<'JSON'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "notes.txt", "browser_download_url": "https://example.test/dl/notes.txt" },
    { "name": "SomethingElse.vwlibrary.zip",
      "browser_download_url": "https://example.test/dl/renamed.zip" }
  ]
}
JSON

t "plugin_zip_url prefers the exact asset name"
out="$(RUN plugin_zip_url "$STABLE_JSON" "assets" "min-nano-ifc-import")"
check_eq "$out" "https://example.test/dl/min-nano-ifc-import.vwlibrary.zip" "exact match wins"

t "plugin_zip_url still finds the zip after the asset was renamed"
out="$(RUN plugin_zip_url "$RENAMED_JSON" "assets" "min-nano-ifc-import")"
check_eq "$out" "https://example.test/dl/renamed.zip" "falls back to any *.vwlibrary.zip"

# ===========================================================================
# 版ごとのアセット — 1 つのリリースに 2026 用（版の印なし `<name>.vwlibrary.zip`）と
# 2025 用（`<name>.vwlibrary-vw2025.zip`）が並ぶ。**プラグインが渡した版（VW_TARGET_VERSION）
# のものだけを選び、無ければ別の版へ倒さない**——倒すと別の版の Plug-Ins へ入る
# （docs/development/auto-update/versions.md）。
# ===========================================================================
BOTH_JSON="$WORK/both-versions.json"
cat >"$BOTH_JSON" <<'JSON'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "min-nano-ifc-import.vwlibrary-vw2025.zip",
      "browser_download_url": "https://example.test/dl/vw2025.zip" },
    { "name": "min-nano-ifc-import.vwlibrary.zip",
      "browser_download_url": "https://example.test/dl/vw2026.zip" },
    { "name": "vw-install.sh", "browser_download_url": "https://example.test/dl/vw-install.sh" }
  ]
}
JSON
# 2025 用だけが載ったリリース（2026 の行の zip が欠けた、と想定する）。
ONLY2025_JSON="$WORK/only-2025.json"
cat >"$ONLY2025_JSON" <<'JSON'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "min-nano-ifc-import.vwlibrary-vw2025.zip",
      "browser_download_url": "https://example.test/dl/vw2025.zip" }
  ]
}
JSON

t "plugin_zip_url picks the untagged asset for 2026 even when a 2025 one is listed first"
check_eq "$(VW_TARGET_VERSION=2026 RUN plugin_zip_url "$BOTH_JSON" "assets" "min-nano-ifc-import")" \
	"https://example.test/dl/vw2026.zip" "2026 -> <name>.vwlibrary.zip"

t "plugin_zip_url picks the version-tagged asset for 2025"
check_eq "$(VW_TARGET_VERSION=2025 RUN plugin_zip_url "$BOTH_JSON" "assets" "min-nano-ifc-import")" \
	"https://example.test/dl/vw2025.zip" "2025 -> <name>.vwlibrary-vw2025.zip"

t "plugin_zip_url never falls back to the 2026 asset for 2025"
check_eq "$(VW_TARGET_VERSION=2025 RUN plugin_zip_url "$STABLE_JSON" "assets" "min-nano-ifc-import" || true)" \
	"" "release without a 2025 asset -> nothing"

t "plugin_zip_url never picks a 2025 asset for 2026"
check_eq "$(VW_TARGET_VERSION=2026 RUN plugin_zip_url "$ONLY2025_JSON" "assets" "min-nano-ifc-import" || true)" \
	"" "only a 2025 asset -> nothing"

# **この仕組みより前のアップデータの選び方**（完全一致 → 末尾 .vwlibrary.zip）を、今の
# find_asset_url でそのまま再現する。2025 用の名前がその末尾に掛からないことが、インストール
# 済みの古い 2026 用のアップデータが 2025 用を拾わない根拠である。
t "the pre-versioning fallback (any *.vwlibrary.zip) cannot match a 2025 asset"
check_eq "$(RUN find_asset_url "$ONLY2025_JSON" "assets" suffix ".vwlibrary.zip" || true)" \
	"" "old updater's suffix fallback -> nothing"
check_eq "$(RUN find_asset_url "$BOTH_JSON" "assets" exact "min-nano-ifc-import.vwlibrary.zip")" \
	"https://example.test/dl/vw2026.zip" "old updater's exact match -> the 2026 asset"

t "q_stable reports the 2025 url for 2025"
out="$(VW_TEST_STABLE_JSON="$BOTH_JSON" VW_TARGET_VERSION=2025 RUN q_stable)"
check_contains "$out" "url=https://example.test/dl/vw2025.zip" "2025 url"

t "q_stable says there is no build for 2025 instead of offering the 2026 one"
out="$(VW_TARGET_VERSION=2025 RUN q_stable)"
check_contains "$out" "error=" "no 2025 asset -> error= line"
check_contains "$out" "2025" "the message names the version"
check_not_contains "$out" "url=" "no url line"

RELEASES_2025_JSON="$WORK/releases-2025.json"
# 新しいものから並ぶ（GitHub の一覧の順）。feat は 2025 用を載せた新しいビルドと、載せる前の
# 古いビルドの 2 つ。old は 2025 用を載せる前のビルドだけ。
cat >"$RELEASES_2025_JSON" <<'JSON'
[
  { "tag_name": "dev-feat-9-bbb2222", "name": "Dev: feat (bbb2222)", "target_commitish": "bbb2222ddd",
    "body": "channel=dev\nbranch=feat\n",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/new-2026.zip" },
                { "name": "min-nano-ifc-import.vwlibrary-vw2025.zip",
                  "browser_download_url": "https://example.test/dl/new-2025.zip" } ] },
  { "tag_name": "dev-feat-9-aaa1111", "name": "Dev: feat (aaa1111)", "target_commitish": "aaa1111ccc",
    "body": "channel=dev\nbranch=feat\n",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/feat-old-2026.zip" } ] },
  { "tag_name": "dev-old-8-ccc3333", "name": "Dev: old (ccc3333)", "target_commitish": "ccc3333eee",
    "body": "channel=dev\nbranch=old\n",
    "assets": [ { "name": "min-nano-ifc-import.vwlibrary.zip",
                  "browser_download_url": "https://example.test/dl/old-2026.zip" } ] }
]
JSON

t "q_dev for 2025 lists only builds that carry a 2025 asset"
out="$(VW_TEST_RELEASES_JSON="$RELEASES_2025_JSON" VW_TARGET_VERSION=2025 RUN q_dev)"
check_contains "$out" $'build\tbbb2222\tDev: feat (bbb2222)\thttps://example.test/dl/new-2025.zip\tfeat' "2025 row"
check_not_contains "$out" "old-2026.zip" "a build without a 2025 asset is not offered"
check_not_contains "$out" "new-2026.zip" "the 2026 asset is not offered"

t "q_dev for 2026 is unchanged by the 2025 assets"
out="$(VW_TEST_RELEASES_JSON="$RELEASES_2025_JSON" VW_TARGET_VERSION=2026 RUN q_dev)"
check_contains "$out" $'build\tbbb2222\tDev: feat (bbb2222)\thttps://example.test/dl/new-2026.zip\tfeat' \
	"newest build of feat lists its 2026 asset"
check_contains "$out" "https://example.test/dl/old-2026.zip" "old build listed"
check_not_contains "$out" "feat-old-2026.zip" "only the newest build of a branch"
check_not_contains "$out" "new-2025.zip" "never the 2025 asset"

# 版の決め方（スクリプトの冒頭）。読み込み直す必要があるので、偽物を持たない部分殻で
# source し直す。
t "VW_TARGET_VERSION defaults to 2026 and sets the default Plug-Ins folder"
out="$( set -euo pipefail
	unset VW_TARGET_VERSION VW_PLUGINS_DIR
	HOME=/h
	# shellcheck source=/dev/null
	source "$SCRIPT"
	printf '%s|%s' "$VW_TARGET_VERSION" "$VW_PLUGINS_DIR" )"
check_eq "$out" "2026|/h/Library/Application Support/Vectorworks/2026/Plug-Ins" "unset -> 2026"

t "VW_TARGET_VERSION=2025 moves the default Plug-Ins folder to 2025"
out="$( set -euo pipefail
	unset VW_PLUGINS_DIR
	HOME=/h
	export VW_TARGET_VERSION=2025
	# shellcheck source=/dev/null
	source "$SCRIPT"
	printf '%s|%s' "$VW_TARGET_VERSION" "$VW_PLUGINS_DIR" )"
check_eq "$out" "2025|/h/Library/Application Support/Vectorworks/2025/Plug-Ins" "2025 -> 2025 folder"

t "an unreadable VW_TARGET_VERSION falls back to 2026"
out="$( set -euo pipefail
	export VW_TARGET_VERSION='../x'
	# shellcheck source=/dev/null
	source "$SCRIPT"
	printf '%s|%s' "$VW_TARGET_VERSION" "$(versioned_zip_suffix)" )"
check_eq "$out" "2026|.vwlibrary-vw2026.zip" "garbage -> 2026"

# ===========================================================================
# do-install の委譲 — **この変更の要点**。ダウンロードした zip に vw-install.sh が入っていたら、
# 配置はそちらへ渡し、その機械可読な出力をそのまま流す。自前の配置（下の予備）は
# 使わない。
#
# 偽インストーラは「自分が呼ばれた証拠」を残して ok を出すだけ。**自前の配置なら必ず
# 置かれるはずの .vwlibrary が置かれていないこと**を確認して、委譲が起きたと判定する。
# ===========================================================================
# build_zip_with_installer <zip> <bundle-dir-name> <installer-body>
build_zip_with_installer() {
	local dir="$WORK/stage-inst-$$-$RANDOM"
	local name="${2%.vwlibrary}"
	mkdir -p "$dir/$2/Contents"
	printf 'plist\n' >"$dir/$2/Contents/Info.plist"
	printf 'payload\n' >"$dir/$name.vwpayload"
	printf '%s\n' "$3" >"$dir/vw-install.sh"
	( cd "$dir" && zip -qr "$1" "$2" "$name.vwpayload" vw-install.sh )
	rm -rf "$dir"
}

t "do_install hands the placement to the installer that came with the zip"
dest="$WORK/plugins-delegated"
mkdir -p "$dest"
DELEGATED_ZIP="$WORK/delegated.zip"
build_zip_with_installer "$DELEGATED_ZIP" "min-nano-ifc-import.vwlibrary" \
	'printf "installed-shell=from-installer\nok\n"; : >"$VW_TEST_MARKER"'
marker="$WORK/installer-ran"
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$DELEGATED_ZIP" VW_TEST_MARKER="$marker" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_contains "$out" "installed-shell=from-installer" "the installer's lines are passed through"
check_contains "$out" "ok" "ok is passed through"
if [ -f "$marker" ]; then ran=yes; else ran=no; fi
check_eq "$ran" "yes" "the bundled installer actually ran"
if [ -e "$dest/min-nano-ifc-import/min-nano-ifc-import.vwlibrary" ]; then fellback=yes; else fellback=no; fi
check_eq "$fellback" "no" "the built-in placement was NOT used"

t "do_install passes an installer error through unchanged"
dest="$WORK/plugins-delegated-err"
mkdir -p "$dest"
ERR_ZIP="$WORK/delegated-err.zip"
build_zip_with_installer "$ERR_ZIP" "min-nano-ifc-import.vwlibrary" \
	'printf "error=インストーラからの理由\n"'
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$ERR_ZIP" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_contains "$out" "error=インストーラからの理由" "the installer's error reaches the plug-in"
check_not_contains "$out" "ok" "no ok line"

t "do_install falls back to its own placement when the installer says nothing"
dest="$WORK/plugins-mute"
mkdir -p "$dest"
MUTE_ZIP="$WORK/delegated-mute.zip"
build_zip_with_installer "$MUTE_ZIP" "min-nano-ifc-import.vwlibrary" 'exit 3'
out="$(VW_PLUGINS_DIR="$dest" VW_TEST_DL_ZIP="$MUTE_ZIP" \
	RUN do_install "https://example.test/dl/x.zip" "min-nano-ifc-import")"
check_eq "$out" "ok" "the built-in placement reported success"
if [ -f "$dest/min-nano-ifc-import/min-nano-ifc-import.vwpayload" ]; then fellback=yes; else fellback=no; fi
check_eq "$fellback" "yes" "a mute/broken installer never counts as done"

# ===========================================================================
echo "---------------------------------------------------------------"
if [ "$TESTS_FAILED" -eq 0 ]; then
	echo "PASS: all ${TESTS_RUN} checks passed."
	exit 0
fi
echo "FAIL: ${TESTS_FAILED} of ${TESTS_RUN} checks failed."
exit 1

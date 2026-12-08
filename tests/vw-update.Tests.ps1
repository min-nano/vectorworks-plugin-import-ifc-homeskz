#!/usr/bin/env pwsh
#
#   vw-update.Tests.ps1
#
#   Unit tests for the Windows updater back end (scripts/vw-update.ps1). The
#   PowerShell counterpart of tests/vw-update.test.sh: it DOT-SOURCEs the script
#   (its dispatch is guarded, see the tail of vw-update.ps1) so the real
#   functions run in-process, and overrides just their outermost I/O leaves.
#
#   Only two seams need faking — everything else runs for real on Linux pwsh:
#
#     * Invoke-GH          the GitHub REST boundary. Replaced with a stub that
#                          returns objects parsed from fixture JSON (exactly what
#                          the real Invoke-RestMethod would hand back), or throws
#                          to simulate an unreachable API.
#     * Invoke-WebRequest  the asset download. Replaced with a stub that copies a
#                          local fixture .zip to -OutFile (or throws to simulate a
#                          failed download).
#
#   Get-InstalledCommit / Get-InstalledBranch (plain "<name>.commit" / "<name>.branch"
#   sidecars — no OS tool),
#   Expand-Archive, Copy-Item and the atomic-swap logic all run REAL against
#   temp files, so this covers more of the script than a pure-parse test would.
#
#   Like the C++ IUpdaterHost fake and the bash harness, this is a unit test:
#   the script is the unit, the stubs are the test doubles. It is NOT end-to-end
#   (that would run the real script on Windows against the live GitHub API). Uses
#   no Pester — a tiny in-file harness keeps it dependency-free, matching
#   tests/TestFramework.h and tests/vw-update.test.sh.
#

Set-StrictMode -Version Latest

$Here   = Split-Path -Parent $MyInvocation.MyCommand.Path
$Script = Join-Path $Here '..' 'scripts' 'vw-update.ps1'

# Missing-dependency policy, matching vw-update.test.sh: a developer box skips
# gracefully (exit 0), but in CI a silent skip would let the suite "pass"
# without running a single check. When VW_REQUIRE_SCRIPT_TESTS is set (the Tests
# workflow sets it), a missing prerequisite is a HARD FAILURE instead. Common
# falsy spellings count as unset so VW_REQUIRE_SCRIPT_TESTS=0 still means
# "skip is OK".
$RequireTools = -not ([string]::IsNullOrEmpty($env:VW_REQUIRE_SCRIPT_TESTS) -or
    ($env:VW_REQUIRE_SCRIPT_TESTS -in @('0', 'off', 'OFF', 'false', 'FALSE', 'no', 'NO')))

function Skip-Or-Fail([string] $Reason) {
    if ($RequireTools) {
        Write-Error "vw-update.Tests.ps1: $Reason (VW_REQUIRE_SCRIPT_TESTS is set, refusing to skip)."
        exit 1
    }
    Write-Output "SKIP vw-update.Tests.ps1: $Reason."
    exit 0
}

if (-not (Test-Path -LiteralPath $Script)) {
    Skip-Or-Fail "$Script not found"
}

# Scratch plug-ins folder. Set VW_PLUGINS_DIR BEFORE dot-sourcing so the script's
# top-level default (which uses %APPDATA%, absent on a Linux CI runner) is never
# evaluated — the script reads this env var into its $VW_PLUGINS_DIR.
$Work = Join-Path ([System.IO.Path]::GetTempPath()) ("vwtest-" + [System.IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Force -Path $Work | Out-Null
$PluginsDir = Join-Path $Work 'plugins'
New-Item -ItemType Directory -Force -Path $PluginsDir | Out-Null
$env:VW_PLUGINS_DIR = $PluginsDir

# ---------------------------------------------------------------------------
# Load the script under test. Dot-sourcing brings its functions and top-level
# variables into THIS scope (so overriding a function is seen by the callers).
# The guarded dispatch does not run under dot-source. Relax the script's
# ErrorActionPreference='Stop' so an expected failure inside a stub cannot abort
# the harness; each function under test keeps its own try/catch.
# ---------------------------------------------------------------------------
. $Script

# **エラーの扱いはローカルと CI で変える。** これは「CI では緩めない」という
# VW_REQUIRE_SCRIPT_TESTS の方針（上記 $RequireTools）をそのまま延長したもの。
#
#   * ローカル（Continue）… 失敗した文があっても最後まで走り、失敗を一覧できる。
#   * CI（Stop）………………… 想定外のエラーでその場で終了し、exit 1 になる。
#
# Stop が要る理由: Continue だと**失敗した文の CheckXxx が呼ばれないまま**次へ進むので、
# 検査が実行されなかったのに「PASS: all N checks」と出る。実際に `Join-Path 'C:\x' …`
# （Linux の pwsh に C: ドライブは無い）で 2 件が通知なしに抜け、N だけが減っていた。
# ローカルを Continue のままにしてあるのは、直すときは失敗を一覧できたほうが速いから。
$ErrorActionPreference = if ($RequireTools) { 'Stop' } else { 'Continue' }

# ---------------------------------------------------------------------------
# Tiny assertion harness, styled after tests/TestFramework.h / vw-update.test.sh.
# ---------------------------------------------------------------------------
$script:TestsRun = 0
$script:TestsFailed = 0
$script:Current = '(none)'

function T([string] $name) { $script:Current = $name }

function Fail([string] $label, [string] $detail) {
    $script:TestsFailed++
    Write-Output ("FAIL [{0}] {1}" -f $script:Current, $label)
    if ($detail) { Write-Output $detail }
}

function CheckEq($actual, $expected, [string] $label = 'values differ') {
    $script:TestsRun++
    if ("$actual" -ne "$expected") {
        Fail $label ("  expected: {0}`n  actual:   {1}" -f $expected, $actual)
    }
}

function CheckContains([string] $haystack, [string] $needle, [string] $label = 'substring not found') {
    $script:TestsRun++
    if (-not $haystack.Contains($needle)) {
        Fail $label ("  missing:  {0}`n  in:       {1}" -f $needle, $haystack)
    }
}

function CheckNotContains([string] $haystack, [string] $needle, [string] $label = 'substring present') {
    $script:TestsRun++
    if ($haystack.Contains($needle)) {
        Fail $label ("  unexpected: {0}`n  in:         {1}" -f $needle, $haystack)
    }
}

# Join a function's Write-Output lines into one string for substring checks.
function AsText($lines) { return (@($lines) -join "`n") }

# ---------------------------------------------------------------------------
# Stubs. Control which fixture / failure each returns via $script:Fake* vars set
# per test. Overriding these names here shadows the script's Invoke-GH and the
# real Invoke-WebRequest cmdlet within this shared (dot-sourced) scope.
# ---------------------------------------------------------------------------
$script:FakeApiFail = $false
# 失敗したときに実物が $script:ApiError へ入れる「理由」を真似る（M27）。
$script:FakeApiReason = ''
$script:FakeStableJson = $null
$script:FakeReleasesJson = $null
# 2 ページ目（無ければ空の一覧）。
$script:FakeReleasesPage2Json = '[]'
$script:FakeDownloadZip = $null
$script:FakeDownloadFail = $false

function Invoke-GH([string] $subpath) {
    if ($script:FakeApiFail) { $script:ApiError = $script:FakeApiReason; throw 'offline' }
    $script:ApiError = ''
    if ($subpath -eq 'releases/latest') { return ($script:FakeStableJson | ConvertFrom-Json) }
    if ($subpath -like 'releases*&page=2') { return ($script:FakeReleasesPage2Json | ConvertFrom-Json) }
    if ($subpath -like 'releases*') { return ($script:FakeReleasesJson | ConvertFrom-Json) }
    throw "unexpected subpath: $subpath"
}

function Invoke-WebRequest {
    param(
        [string] $Uri,
        [string] $OutFile,
        [switch] $UseBasicParsing,
        $TimeoutSec,
        [Parameter(ValueFromRemainingArguments = $true)] $Rest
    )
    if ($script:FakeDownloadFail) { throw 'download failed' }
    Copy-Item -LiteralPath $script:FakeDownloadZip -Destination $OutFile -Force
}

# ---------------------------------------------------------------------------
# Fixtures. The JSON the stubbed API returns, and real .zip archives for the
# do-install path. ($Work / $PluginsDir were created above, before dot-source.)
# ---------------------------------------------------------------------------
$script:FakeStableJson = @'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "min-nano-ifc-import.vlb.zip",
      "browser_download_url": "https://example.test/dl/min-nano-ifc-import.vlb.zip" },
    { "name": "notes.txt",
      "browser_download_url": "https://example.test/dl/notes.txt" }
  ]
}
'@

# 一覧は新しいものから並ぶ（GitHub の API と同じ）。feature/x には push 2 回分のプレリリースが
# あり、新しい方だけが並ぶべき。dev-feature-old は以前の転がりタグ（別の名前の開発版
# min-nano_structureDev を配っていた）で、開発版ビルドとして扱わない。
$script:FakeReleasesJson = @'
[
  { "tag_name": "0.0.0-zzz9999", "name": "Stable (zzz9999)", "target_commitish": "zzz9999",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip",
                  "browser_download_url": "https://example.test/dl/stable.zip" } ] },
  { "tag_name": "dev-feature-x-12-aaa1111", "name": "Dev: feature/x (aaa1111)", "target_commitish": "aaa1111ccc",
    "body": "channel=dev\nbranch=feature/x\ncommit=aaa1111ccc\n",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip",
                  "browser_download_url": "https://example.test/dl/x.zip" } ] },
  { "tag_name": "dev-feature-y-13-bbb2222", "name": "Dev: feature/y (bbb2222)", "target_commitish": "bbb2222ddd",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip",
                  "browser_download_url": "https://example.test/dl/y.zip" } ] },
  { "tag_name": "dev-feature-x-12-0011111", "name": "Dev: feature/x (0011111)", "target_commitish": "0011111fff",
    "body": "channel=dev\nbranch=feature/x\ncommit=0011111fff\n",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip",
                  "browser_download_url": "https://example.test/dl/x-old.zip" } ] },
  { "tag_name": "dev-14-ccc3333", "name": "Dev: feature/z (ccc3333)", "target_commitish": "ccc3333eee",
    "assets": [ { "name": "unrelated.zip",
                  "browser_download_url": "https://example.test/dl/z.zip" } ] },
  { "tag_name": "dev-feature-old", "name": "Dev: feature/old (ddd4444)", "target_commitish": "ddd4444fff",
    "body": "channel=dev\nbranch=feature/old\n",
    "assets": [ { "name": "min-nano_structureDev.vlb.zip",
                  "browser_download_url": "https://example.test/dl/old.zip" } ] }
]
'@

# Build a real "<bundle>.vlb" zip for the do-install tests: a staging dir holding
# the flat files a real release ships, compressed at the archive root.
function New-BuildZip([string] $zipPath, [string] $vlbName) {
    $stage = Join-Path $Work ("stage-" + [System.IO.Path]::GetRandomFileName())
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.vlb") -Value 'dll' -NoNewline
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.commit") -Value 'newcommit' -NoNewline
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.branch") -Value 'feature/new' -NoNewline
    # 本体と殻の ID も、実際のリリース zip と同じように入れる。**殻だけ入れて本体を
    # 入れ漏らす退行**を検出するため（src/PayloadAbi.h）。
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.vwpayload") -Value 'payload' -NoNewline
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.shell-id") -Value 'abc123def456' -NoNewline
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zipPath -Force
    Remove-Item -LiteralPath $stage -Recurse -Force
}
$GoodZip = Join-Path $Work 'good.zip'
$BadZip  = Join-Path $Work 'bad.zip'
New-BuildZip $GoodZip 'min-nano-ifc-import'
New-BuildZip $BadZip  'WrongName'

# ===========================================================================
# Get-AssetUrl / Get-Short — the pure helpers.
# ===========================================================================
T 'Get-AssetUrl finds the matching asset'
$rel = $script:FakeStableJson | ConvertFrom-Json
CheckEq (Get-AssetUrl $rel 'min-nano-ifc-import.vlb.zip') 'https://example.test/dl/min-nano-ifc-import.vlb.zip' 'returns the URL'

T 'Get-AssetUrl returns null for an unknown asset'
CheckEq (Get-AssetUrl $rel 'does-not-exist.zip') $null 'null when no asset matches'

T 'Get-Short takes the first 7 chars'
CheckEq (Get-Short 'abc1234def5678') 'abc1234' '7-char prefix'
CheckEq (Get-Short '') '' 'empty stays empty'

# ===========================================================================
# Get-InstalledCommit — reads the real "<name>.commit" sidecar (no OS tool).
# ===========================================================================
T 'Get-InstalledCommit reads the sidecar commit from the plug-in folder'
$ownStable = Join-Path $VW_PLUGINS_DIR 'min-nano-ifc-import'
New-Item -ItemType Directory -Force -Path $ownStable | Out-Null
Set-Content -LiteralPath (Join-Path $ownStable 'min-nano-ifc-import.commit') -Value "abc1234`n"
CheckEq (Get-InstalledCommit 'min-nano-ifc-import') 'abc1234' 'trimmed sidecar value'

T 'Get-InstalledCommit is none when the sidecar is absent'
CheckEq (Get-InstalledCommit 'not-installed') 'none' 'absent sidecar -> none'

# ===========================================================================
# Get-InstalledBranch — reads the "<name>.branch" sidecar. **別のブランチのビルドへ
# 乗り換えたことを記録している唯一の場所**で、殻にコンパイルされた VW_BUILD_BRANCH は
# 本体だけを入れ替えたあと前のブランチを名乗ったままになる（src/UpdaterParse.h の
# ResolveCurrentDevBuild）。
# ===========================================================================
T 'Get-InstalledBranch reads the sidecar branch from the plug-in folder'
Set-Content -LiteralPath (Join-Path $ownStable 'min-nano-ifc-import.branch') -Value "main`n"
CheckEq (Get-InstalledBranch 'min-nano-ifc-import') 'main' 'trimmed sidecar value'

T 'Get-InstalledBranch is empty when the sidecar is absent'
CheckEq (Get-InstalledBranch 'not-installed') '' 'absent sidecar -> empty'

# ===========================================================================
# q-stable — installed / latest / url, and the offline / incomplete paths.
# ===========================================================================
T 'Invoke-QStable reports installed, 7-char latest and the asset url'
$script:FakeApiFail = $false
$out = AsText (Invoke-QStable)
CheckContains $out 'installed=abc1234' 'installed line (from sidecar)'
CheckContains $out 'latest=abc1234' 'latest is the 7-char commit prefix'
CheckContains $out 'url=https://example.test/dl/min-nano-ifc-import.vlb.zip' 'url line'

T 'Invoke-QStable emits an error line when the API is unreachable'
$script:FakeApiFail = $true
$out = AsText (Invoke-QStable)
CheckContains $out 'error=' 'offline -> error= line'
CheckNotContains $out 'latest=' 'no latest when offline'
$script:FakeApiFail = $false

# ===========================================================================
# q-dev — installed / installed-branch lines + one TSV row per branch: its newest
# prerelease tagged dev-<slug>-<PR>-<sha> that has a downloadable asset (the
# release, the asset-less dev build and the old rolling dev-<branch> tag are skipped).
# ===========================================================================
T 'Invoke-QDev lists only dev-* builds that have a downloadable asset'
$out = AsText (Invoke-QDev)
# **入っているビルドの commit とブランチを先に出す。** ここが無いと、別のブランチへ
# 乗り換えたあとプラグインは前のブランチを追い続ける（src/UpdaterParse.h）。
# 開発版も同じ名前（min-nano-ifc-import）なので、上で置いた刻印をそのまま読む。
CheckContains $out 'installed=abc1234' 'installed line (the same plug-in as the release)'
CheckContains $out 'installed-branch=main' 'installed-branch line'
# **5 列目はリリース本文（notes）の branch=。** 取り込みのついでの確認が「いま動いて
# いるのと同じブランチのビルド」だけを対象にするために要る（src/UpdaterFlow.cpp）。
CheckContains $out ("build`taaa1111`tDev: feature/x (aaa1111)`thttps://example.test/dl/x.zip`tfeature/x") `
    'feature/x row carries the branch from the release body'
# 本文に branch= が無いリリースでは空欄になる（プラグイン側は照合できず何もしない）。
CheckContains $out ("build`tbbb2222`tDev: feature/y (bbb2222)`thttps://example.test/dl/y.zip`t") `
    'feature/y row (no body) leaves the branch empty'
CheckNotContains $out 'x-old.zip' 'the older prerelease of feature/x is not listed'
CheckNotContains $out 'old.zip' 'the old rolling dev-<branch> tag is not a dev build'
CheckNotContains $out 'feature/z' 'asset-less dev build is skipped'
CheckNotContains $out ("build`tzzz9999") 'the stable (non dev-*) release is skipped'

# **一覧は 1 ページ（100 件）で止めない**（macOS 側の q_dev と同じ）。ブランチごとの
# 「最新の 1 つ」はページを跨いで判定する。
T 'Invoke-QDev reads every page of the release list'
$saved = $script:FakeReleasesJson
function New-DevRelease([string] $tag, [string] $branch, [string] $sha, [string] $url) {
    return [pscustomobject]@{
        tag_name = $tag; name = "Dev: $branch ($sha)"; target_commitish = "${sha}000"
        body = "channel=dev`nbranch=$branch`n"
        assets = @([pscustomobject]@{ name = 'min-nano-ifc-import.vlb.zip'; browser_download_url = $url })
    }
}
$page1 = @(New-DevRelease 'dev-feature-x-12-aaa1111' 'feature/x' 'aaa1111' 'https://example.test/dl/x.zip')
for ($i = 0; $i -lt 99; $i++) {
    $page1 += [pscustomobject]@{ tag_name = ('0.0.0-{0:x7}' -f $i); name = 'Stable'; target_commitish = ('{0:x7}' -f $i); assets = @() }
}
$page2 = @(
    (New-DevRelease 'dev-feature-x-12-0011111' 'feature/x' '0011111' 'https://example.test/dl/x-old.zip'),
    (New-DevRelease 'dev-feature-w-9-eee5555' 'feature/w' 'eee5555' 'https://example.test/dl/w.zip'))
$script:FakeReleasesJson = ConvertTo-Json -InputObject $page1 -Depth 5
$script:FakeReleasesPage2Json = ConvertTo-Json -InputObject $page2 -Depth 5
$out = AsText (Invoke-QDev)
CheckContains $out 'https://example.test/dl/x.zip' 'the newest feature/x build on page 1'
CheckContains $out ("build`teee5555`tDev: feature/w (eee5555)`thttps://example.test/dl/w.zip`tfeature/w") `
    'a branch whose builds are only on page 2 is listed'
CheckNotContains $out 'x-old.zip' 'an older build on page 2 does not repeat feature/x'
$script:FakeReleasesJson = $saved
$script:FakeReleasesPage2Json = '[]'

T 'Invoke-QDev emits an error line when the API is unreachable'
$script:FakeApiFail = $true
$out = AsText (Invoke-QDev)
CheckContains $out 'error=' 'offline -> error= line'
$script:FakeApiFail = $false

# **理由を必ず添える**（M27）。往復は無人で実行されるので、パレットに出るこの 1 行だけが
# 手掛かりになる——「取得できませんでした。」だけでは、回線が切れたようにしか見えない。
T 'the error line carries the reason Invoke-GH left behind'
$script:FakeApiFail = $true
$script:FakeApiReason = 'GitHub の API 制限に達しました（認証なしは 1 時間 60 回）。あと 37 分で戻ります。'
$out = AsText (Invoke-QDev)
CheckContains $out 'リリース一覧を取得できませんでした。理由: GitHub の API 制限' `
    'q-dev names the rate limit'
$out = AsText (Invoke-QStable)
CheckContains $out '最新のリリースを取得できませんでした。理由: GitHub の API 制限' `
    'q-stable names it too'
$script:FakeApiReason = ''
$script:FakeApiFail = $false

# ===========================================================================
# 理由づくり（Get-ApiFailureReason）。**ネットワークも Windows も要らない純粋な文字列**
# なので、Linux の pwsh でもそのまま走る。応答は形だけ揃えたもので作る（実物の
# HttpWebResponse は添字でヘッダを引ける）。
# ===========================================================================
function FakeResponse([int] $code, [hashtable] $headers) {
    return [pscustomobject]@{ StatusCode = $code; Headers = $headers }
}

function FakeError($response, [string] $message) {
    return [pscustomobject]@{ Exception = [pscustomobject]@{ Response = $response; Message = $message } }
}

T 'Get-ApiFailureReason tells the rate limit apart from everything else'
$reset = [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds() + 600
$limited = FakeError (FakeResponse 403 @{ 'X-RateLimit-Remaining' = '0'; 'X-RateLimit-Reset' = "$reset" }) 'forbidden'
$out = Get-ApiFailureReason $limited ''
CheckContains $out '認証なしは 1 時間 60 回' 'unauthenticated -> the 60/hour ceiling'
CheckContains $out 'あと 10 分で戻ります。' '...and the reset time'
CheckContains (Get-ApiFailureReason $limited 'sometoken') '1 時間 5000 回' `
    'with a token -> the 5000/hour ceiling'
# 403 でも残りがあるなら制限ではない（二次制限など）。制限だと言い切らない。
$other = FakeError (FakeResponse 403 @{ 'X-RateLimit-Remaining' = '30' }) 'forbidden'
CheckContains (Get-ApiFailureReason $other '') 'HTTP 403' '403 with quota left is not the rate limit'
$server = FakeError (FakeResponse 500 @{}) 'boom'
CheckContains (Get-ApiFailureReason $server '') 'HTTP 500' 'anything else -> the status'
# 応答そのものが無い（DNS・接続不能・タイムアウト）ときは例外の文言をそのまま添える。
$offline = FakeError $null 'The remote name could not be resolved'
CheckContains (Get-ApiFailureReason $offline '') 'could not be resolved' 'no response -> the exception message'

# ===========================================================================
# do-install — download + Expand-Archive + atomic swap into VW_PLUGINS_DIR, and
# its error paths. Uses the REAL Expand-Archive / Copy-Item; only the download is
# stubbed.
# ===========================================================================
T 'Invoke-DoInstall installs the .vlb and prints ok'
$script:FakeDownloadFail = $false
$script:FakeDownloadZip = $GoodZip
$out = AsText (Invoke-DoInstall 'https://example.test/dl/x.zip' 'min-nano-ifc-import')
CheckContains $out 'ok' 'prints ok'
# **プラグインは自分のフォルダを 1 つ持つ**（<Plug-Ins>\<name>\。scripts/vw-install.ps1）。
# 予備の配置もそこへ入れる——読む側（Get-InstalledCommit）と食い違わせないため。
$own = Join-Path $VW_PLUGINS_DIR 'min-nano-ifc-import'
CheckEq (Test-Path -LiteralPath (Join-Path $own 'min-nano-ifc-import.vlb')) $true 'the .vlb landed'
CheckEq (Test-Path -LiteralPath (Join-Path $own 'min-nano-ifc-import.commit')) $true 'the .commit sidecar landed'
CheckEq (Test-Path -LiteralPath (Join-Path $own 'min-nano-ifc-import.branch')) $true 'the .branch sidecar landed'
# **本体も入っていること。** 殻だけ入れて本体を入れ漏らすと、次の起動でプラグインは
# 何もできなくなる（src/PayloadHost.cpp が「本体が見つかりません」と言うだけ）。
CheckEq (Test-Path -LiteralPath (Join-Path $own 'min-nano-ifc-import.vwpayload')) $true 'the .vwpayload landed'
CheckEq (Test-Path -LiteralPath (Join-Path $own 'min-nano-ifc-import.shell-id')) $true 'the shell-id stamp landed'
# 入れた殻の ID を先に出す。プラグインはこれを自分の VW_SHELL_ID と照合して、
# **本体の再読み込みで済むなら再起動を尋ねない**（src/UpdaterParse.h）。
CheckContains $out 'installed-shell=abc123def456' 'prints the installed shell id'

T 'Invoke-DoInstall reports a download failure'
$script:FakeDownloadFail = $true
$out = AsText (Invoke-DoInstall 'https://example.test/dl/x.zip' 'min-nano-ifc-import')
CheckContains $out 'error=' 'download failure -> error= line'
$script:FakeDownloadFail = $false

T 'Invoke-DoInstall reports a zip missing the expected .vlb'
$script:FakeDownloadZip = $BadZip
$out = AsText (Invoke-DoInstall 'https://example.test/dl/x.zip' 'min-nano-ifc-import')
CheckContains $out 'error=' 'wrong .vlb name -> error= line'

T 'Invoke-DoInstall rejects missing arguments'
$out = AsText (Invoke-DoInstall '' '')
CheckContains $out 'error=' 'empty args -> error= line'

# ===========================================================================
# Get-PluginZipUrl — the distribution zip is found by exact name, and STILL found
# after the asset is renamed. **これが機能しないと、アセット名を変えた瞬間に
# インストール済みの古いアップデータからは何もダウンロードできなくなる**（利用者は
# 手動でダウンロードするしかなくなる）。
# ===========================================================================
# ===========================================================================
# Get-PluginDir — **インストーラと同じ規則**でなければならない（片方だけ変えると、
# 入れた場所と読む場所が食い違う）。
# ===========================================================================
T "Get-PluginDir appends the plug-in's own folder"
CheckEq (Get-PluginDir (Join-Path $Work 'Plug-Ins') 'min-nano-ifc-import') (Join-Path (Join-Path $Work 'Plug-Ins') 'min-nano-ifc-import') 'Plug-Ins -> Plug-Ins\<name>'

T "Get-PluginDir does not nest when it is already the plug-in's folder"
$alreadyThere = Join-Path (Join-Path $Work 'Plug-Ins') 'min-nano-ifc-import'
CheckEq (Get-PluginDir $alreadyThere 'min-nano-ifc-import') $alreadyThere 'already there -> unchanged'

T 'Get-PluginZipUrl prefers the exact asset name'
$relExact = $script:FakeStableJson | ConvertFrom-Json
CheckEq (Get-PluginZipUrl $relExact 'min-nano-ifc-import') 'https://example.test/dl/min-nano-ifc-import.vlb.zip' 'exact match wins'

T 'Get-PluginZipUrl still finds the zip after the asset was renamed'
$relRenamed = @'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "notes.txt", "browser_download_url": "https://example.test/dl/notes.txt" },
    { "name": "SomethingElse.vlb.zip",
      "browser_download_url": "https://example.test/dl/renamed.zip" }
  ]
}
'@ | ConvertFrom-Json
CheckEq (Get-PluginZipUrl $relRenamed 'min-nano-ifc-import') 'https://example.test/dl/renamed.zip' 'falls back to any *.vlb.zip'

# ===========================================================================
# 版ごとのアセット — 1 つのリリースに 2026 用（版の印なし `<name>.vlb.zip`）と 2025 用
# （`<name>.vlb-vw2025.zip`）が並ぶ。**プラグインが渡した版（VW_TARGET_VERSION）のものだけを
# 選び、無ければ別の版へ倒さない**——倒すと別の版の Plug-Ins へ入る
# （docs/development/auto-update/versions.md。sh 版は tests/vw-update.test.sh）。
# ===========================================================================
$relBoth = @'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "min-nano-ifc-import.vlb-vw2025.zip",
      "browser_download_url": "https://example.test/dl/vw2025.zip" },
    { "name": "min-nano-ifc-import.vlb.zip",
      "browser_download_url": "https://example.test/dl/vw2026.zip" }
  ]
}
'@
$relOnly2025 = @'
{
  "target_commitish": "abc1234def5678",
  "assets": [
    { "name": "min-nano-ifc-import.vlb-vw2025.zip",
      "browser_download_url": "https://example.test/dl/vw2025.zip" }
  ]
}
'@

T 'Get-PluginZipUrl picks the untagged asset for 2026 even when a 2025 one is listed first'
$VW_TARGET_VERSION = '2026'
CheckEq (Get-PluginZipUrl ($relBoth | ConvertFrom-Json) 'min-nano-ifc-import') 'https://example.test/dl/vw2026.zip' '2026 -> <name>.vlb.zip'
CheckEq (Get-PluginZipUrl ($relOnly2025 | ConvertFrom-Json) 'min-nano-ifc-import') $null '2026 never picks the 2025 asset'

T 'Get-PluginZipUrl picks the version-tagged asset for 2025 and never falls back to 2026'
$VW_TARGET_VERSION = '2025'
CheckEq (Get-PluginZipUrl ($relBoth | ConvertFrom-Json) 'min-nano-ifc-import') 'https://example.test/dl/vw2025.zip' '2025 -> <name>.vlb-vw2025.zip'
CheckEq (Get-PluginZipUrl ($script:FakeStableJson | ConvertFrom-Json) 'min-nano-ifc-import') $null 'release without a 2025 asset -> nothing'

T 'q-stable for 2025 reports the 2025 url, or says there is no 2025 build'
$script:FakeApiFail = $false
$savedStable = $script:FakeStableJson
$script:FakeStableJson = $relBoth
$out = AsText (Invoke-QStable)
CheckContains $out 'url=https://example.test/dl/vw2025.zip' '2025 url'
$script:FakeStableJson = $savedStable
$out = AsText (Invoke-QStable)
CheckContains $out 'error=' 'no 2025 asset -> error= line'
CheckContains $out '2025' 'the message names the version'
CheckNotContains $out 'url=' 'no url line'
$VW_TARGET_VERSION = '2026'

# 開発版の一覧も版ごと。feat は 2025 用を載せた新しいビルドと載せる前の古いビルド、old は
# 載せる前のビルドだけ（GitHub の一覧と同じく新しいものから並ぶ）。
$devRels = @'
[
  { "tag_name": "dev-feat-9-bbb2222", "name": "Dev: feat (bbb2222)", "target_commitish": "bbb2222ddd",
    "body": "channel=dev\nbranch=feat\n",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip", "browser_download_url": "https://example.test/dl/new-2026.zip" },
                { "name": "min-nano-ifc-import.vlb-vw2025.zip", "browser_download_url": "https://example.test/dl/new-2025.zip" } ] },
  { "tag_name": "dev-feat-9-aaa1111", "name": "Dev: feat (aaa1111)", "target_commitish": "aaa1111ccc",
    "body": "channel=dev\nbranch=feat\n",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip", "browser_download_url": "https://example.test/dl/feat-old-2026.zip" } ] },
  { "tag_name": "dev-old-8-ccc3333", "name": "Dev: old (ccc3333)", "target_commitish": "ccc3333eee",
    "body": "channel=dev\nbranch=old\n",
    "assets": [ { "name": "min-nano-ifc-import.vlb.zip", "browser_download_url": "https://example.test/dl/old-2026.zip" } ] }
]
'@ | ConvertFrom-Json

T 'Get-DevBuildList for 2025 lists only builds that carry a 2025 asset'
$VW_TARGET_VERSION = '2025'
$builds = Get-DevBuildList $devRels
CheckEq $builds.Count 1 'one build'
CheckEq $builds[0].Url 'https://example.test/dl/new-2025.zip' 'the 2025 asset of the newest feat build'
$VW_TARGET_VERSION = '2026'

T 'Get-DevBuildList for 2026 is unchanged by the 2025 assets'
$builds = Get-DevBuildList $devRels
CheckEq $builds.Count 2 'newest build of each branch'
CheckEq $builds[0].Url 'https://example.test/dl/new-2026.zip' 'feat -> its 2026 asset'
CheckEq $builds[1].Url 'https://example.test/dl/old-2026.zip' 'old -> its 2026 asset'

# **この仕組みより前のアップデータの選び方**（完全一致 → 末尾 .vlb.zip）では、2025 用の
# 名前に掛からない。インストール済みの古い 2026 用のアップデータが 2025 用を拾わない根拠。
T 'the pre-versioning fallback (any *.vlb.zip) cannot match a 2025 asset'
CheckEq ('min-nano-ifc-import.vlb-vw2025.zip'.EndsWith('.vlb.zip')) $false 'versioned name does not end in .vlb.zip'

# ===========================================================================
# do-install の委譲 — **この変更の要点**。ダウンロードした zip に vw-install.ps1 が入っていたら、
# 配置はそちらへ渡し、その機械可読な出力をそのまま流す。自前の配置（予備）は使わない。
#
# 偽インストーラは「自分が呼ばれた証拠」を残して ok を出すだけ。**自前の配置なら必ず
# 置かれるはずの .vlb が置かれていないこと**を確認して、委譲が起きたと判定する。
# ===========================================================================
function New-BuildZipWithInstaller([string] $zipPath, [string] $vlbName, [string] $installerBody) {
    $stage = Join-Path $Work ("stage-inst-" + [System.IO.Path]::GetRandomFileName())
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.vlb") -Value 'dll' -NoNewline
    Set-Content -LiteralPath (Join-Path $stage "$vlbName.vwpayload") -Value 'payload' -NoNewline
    # param() ブロックを持たない = 未知の名前付き引数も $args に入るだけで束縛エラーに
    # ならない（本物の vw-install.ps1 と同じ作法）。
    Set-Content -LiteralPath (Join-Path $stage 'vw-install.ps1') -Value $installerBody
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zipPath -Force
    Remove-Item -LiteralPath $stage -Recurse -Force
}

$SavedPluginsDir = $VW_PLUGINS_DIR

T 'Invoke-DoInstall hands the placement to the installer that came with the zip'
$VW_PLUGINS_DIR = Join-Path $Work 'plugins-delegated'
New-Item -ItemType Directory -Force -Path $VW_PLUGINS_DIR | Out-Null
$env:VW_TEST_MARKER = Join-Path $Work 'installer-ran.txt'
$DelegatedZip = Join-Path $Work 'delegated.zip'
New-BuildZipWithInstaller $DelegatedZip 'min-nano-ifc-import' @'
Set-Content -LiteralPath $env:VW_TEST_MARKER -Value 'ran' -NoNewline
Write-Output 'installed-shell=from-installer'
Write-Output 'ok'
'@
$script:FakeDownloadFail = $false
$script:FakeDownloadZip = $DelegatedZip
$out = AsText (Invoke-DoInstall 'https://example.test/dl/x.zip' 'min-nano-ifc-import')
CheckContains $out 'installed-shell=from-installer' "the installer's lines are passed through"
CheckContains $out 'ok' 'ok is passed through'
CheckEq (Test-Path -LiteralPath $env:VW_TEST_MARKER) $true 'the bundled installer actually ran'
CheckEq (Test-Path -LiteralPath (Join-Path (Join-Path $VW_PLUGINS_DIR 'min-nano-ifc-import') 'min-nano-ifc-import.vlb')) $false 'the built-in placement was NOT used'

T 'Invoke-DoInstall passes an installer error through unchanged'
$VW_PLUGINS_DIR = Join-Path $Work 'plugins-delegated-err'
New-Item -ItemType Directory -Force -Path $VW_PLUGINS_DIR | Out-Null
$ErrZip = Join-Path $Work 'delegated-err.zip'
New-BuildZipWithInstaller $ErrZip 'min-nano-ifc-import' "Write-Output 'error=インストーラからの理由'"
$script:FakeDownloadZip = $ErrZip
$out = AsText (Invoke-DoInstall 'https://example.test/dl/x.zip' 'min-nano-ifc-import')
CheckContains $out 'error=インストーラからの理由' "the installer's error reaches the plug-in"
CheckNotContains $out 'ok' 'no ok line'

T 'Invoke-DoInstall falls back to its own placement when the installer says nothing'
$VW_PLUGINS_DIR = Join-Path $Work 'plugins-mute'
New-Item -ItemType Directory -Force -Path $VW_PLUGINS_DIR | Out-Null
$MuteZip = Join-Path $Work 'delegated-mute.zip'
New-BuildZipWithInstaller $MuteZip 'min-nano-ifc-import' "Write-Output 'something unexpected'"
$script:FakeDownloadZip = $MuteZip
$out = AsText (Invoke-DoInstall 'https://example.test/dl/x.zip' 'min-nano-ifc-import')
CheckContains $out 'ok' 'the built-in placement reported success'
CheckEq (Test-Path -LiteralPath (Join-Path (Join-Path $VW_PLUGINS_DIR 'min-nano-ifc-import') 'min-nano-ifc-import.vwpayload')) $true 'a mute installer never counts as done'

$VW_PLUGINS_DIR = $SavedPluginsDir

# ===========================================================================
Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue
Write-Output '---------------------------------------------------------------'
if ($script:TestsFailed -eq 0) {
    Write-Output ("PASS: all {0} checks passed." -f $script:TestsRun)
    exit 0
}
Write-Output ("FAIL: {0} of {1} checks failed." -f $script:TestsFailed, $script:TestsRun)
exit 1

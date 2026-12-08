#!/usr/bin/env pwsh
#
#   vw-install.Tests.ps1
#
#   Unit tests for the Windows INSTALLER (scripts/vw-install.ps1) — the script
#   shipped inside every release zip (and published as a release asset), and to
#   which the installed updater hands the actual file placement.
#
#   中心の検査は 1 つ:
#
#       **zip の直下にあるものが、列挙されていなくても全部入ること。**
#
#   置き先が Plug-Ins 直下ではなく**プラグインのフォルダ**（<Plug-Ins>\<name>\）に
#   なったので、そこも同じ重みで確認する——入れ子にならないこと、そして入れる前に前の版が
#   取り除かれること。
#
#   ここを厚くテストする理由: **このスクリプトが「配置の手順」の唯一の担い手**に
#   なったから。ここで配置漏れがあると、利用者の Plug-Ins に半端なプラグインが残る
#   （M21 で本体 .vwpayload が増えたときに実際に起きた事故で、この仕組みはその再発を
#   止めるためにある）。
#
#   The script is DOT-SOURCEd (its dispatch is guarded, see its tail) so the real
#   functions run in-process. Only the GitHub REST boundary needs faking; the
#   placement itself (Copy-Item / Rename-Item / the rename-aside swap) runs for
#   real against temp directories, which is exactly the part worth testing.
#
#   The PowerShell counterpart of tests/vw-install.test.sh — same harness, same
#   policy on missing tools. No Pester.
#

Set-StrictMode -Version Latest

$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Script = Join-Path $Here '..' 'scripts' 'vw-install.ps1'

# Missing-dependency policy, matching the other script harnesses: skip locally,
# hard-fail in CI (VW_REQUIRE_SCRIPT_TESTS).
$RequireTools = -not ([string]::IsNullOrEmpty($env:VW_REQUIRE_SCRIPT_TESTS) -or
    ($env:VW_REQUIRE_SCRIPT_TESTS -in @('0', 'off', 'OFF', 'false', 'FALSE', 'no', 'NO')))

function Skip-Or-Fail([string] $Reason) {
    if ($RequireTools) {
        Write-Error "vw-install.Tests.ps1: $Reason (VW_REQUIRE_SCRIPT_TESTS is set, refusing to skip)."
        exit 1
    }
    Write-Output "SKIP vw-install.Tests.ps1: $Reason."
    exit 0
}

if (-not (Test-Path -LiteralPath $Script)) {
    Skip-Or-Fail "$Script not found"
}

# Scratch folders. VW_PLUGINS_DIR is set BEFORE dot-sourcing so the script's
# top-level default (%APPDATA%, absent on a Linux CI runner) is never evaluated.
$Work = Join-Path ([System.IO.Path]::GetTempPath()) ("vwinsttest-" + [System.IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Force -Path $Work | Out-Null
$env:VW_PLUGINS_DIR = Join-Path $Work 'plugins'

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
# Tiny assertion harness (same shape as tests/vw-update.Tests.ps1).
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

function CheckPath([string] $path, [string] $label) {
    $script:TestsRun++
    if (-not (Test-Path -LiteralPath $path)) {
        Fail $label ("  missing path: {0}" -f $path)
    }
}

function CheckNoPath([string] $path, [string] $label) {
    $script:TestsRun++
    if (Test-Path -LiteralPath $path) {
        Fail $label ("  unexpected path: {0}" -f $path)
    }
}

# ---------------------------------------------------------------------------
# Fixtures. New-Tree builds a realistic unpacked release layout:
#   <name>.vlb          the shell (a DLL)
#   <name>.vwpayload    the payload
#   <name>.brand-new    **a file no caller enumerates** — the point of this suite
#   vw-install.ps1      the installer itself (must NOT be installed)
# ---------------------------------------------------------------------------
function New-Tree([string] $dir, [string] $name) {
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Set-Content -LiteralPath (Join-Path $dir "$name.vlb") -Value 'dll' -NoNewline
    Set-Content -LiteralPath (Join-Path $dir "$name.vwpayload") -Value 'payload' -NoNewline
    Set-Content -LiteralPath (Join-Path $dir "$name.brand-new") -Value 'future' -NoNewline
    Set-Content -LiteralPath (Join-Path $dir 'vw-install.ps1') -Value '# installer' -NoNewline
    # 本物のアンインストーラを入れる。**前の版を取り除く段**（Uninstall-PreviousRelease）は
    # これを複製して走らせるので、偽物では意味が無い。
    Copy-Item -LiteralPath (Join-Path $Here '..' 'scripts' 'vw-uninstall.ps1') `
        -Destination (Join-Path $dir 'vw-uninstall.ps1') -Force
}

$Name = 'min-nano_structureDev'

# ===========================================================================
# Install-Tree — **the core promise: everything at the root goes in, listed or
# not; the installer itself does not.**
# ===========================================================================
T "Install-Tree installs every entry into the plug-in's own folder"
$src = Join-Path $Work 'tree-all'
New-Tree $src $Name
$script:PluginsDir = Join-Path $Work 'plugins-all'
$own = Join-Path $script:PluginsDir $Name
CheckEq (Install-Tree $src $Name) $true 'Install-Tree succeeds'
CheckPath (Join-Path $own "$Name.vlb") 'the shell landed'
CheckPath (Join-Path $own "$Name.vwpayload") 'the payload landed'
CheckPath (Join-Path $own "$Name.brand-new") 'a file nobody enumerated still landed'
CheckNoPath (Join-Path $script:PluginsDir "$Name.vlb") 'nothing is left directly in Plug-Ins'
CheckNoPath (Join-Path $own 'vw-install.ps1') 'the installer itself is not installed'
# **アンインストーラは置く。** 次のアップデートが「前の版を、その版自身の知識で
# 取り除く」ために要る（scripts/vw-uninstall.ps1 の冒頭）。
CheckPath (Join-Path $own 'vw-uninstall.ps1') 'the uninstaller travels with the install'

T "Install-Tree does not nest when handed the plug-in's own folder"
# 自動アップデートではプラグインが「いま自分が読み込まれたフォルダ」を渡してくる。
$script:PluginsDir = $own
CheckEq (Install-Tree $src $Name) $true 'Install-Tree succeeds again'
CheckPath (Join-Path $own "$Name.vwpayload") 'still installed in the same place'
CheckNoPath (Join-Path $own $Name) 'no <name>\<name> nesting'

T 'Install-Tree removes the previously installed release first'
Set-Content -LiteralPath (Join-Path $own "$Name.only-in-old") -Value 'old' -NoNewline
CheckEq (Install-Tree $src $Name) $true 'Install-Tree succeeds'
CheckNoPath (Join-Path $own "$Name.only-in-old") "the old release's leftovers are gone"
CheckPath (Join-Path $own "$Name.vwpayload") 'the new release is in place'

T 'Install-Tree refuses an archive without the expected shell'
$src = Join-Path $Work 'tree-wrong'
New-Tree $src 'SomethingElse'
$script:PluginsDir = Join-Path $Work 'plugins-wrong'
CheckEq (Install-Tree $src $Name) $false 'Install-Tree fails on a mismatched archive'
CheckNoPath (Join-Path $script:PluginsDir $Name) 'nothing is placed when the check fails'

T 'Install-Tree replaces what is already installed'
$src = Join-Path $Work 'tree-replace'
New-Tree $src $Name
$script:PluginsDir = Join-Path $Work 'plugins-replace'
$own = Join-Path $script:PluginsDir $Name
New-Item -ItemType Directory -Force -Path $own | Out-Null
Set-Content -LiteralPath (Join-Path $own "$Name.vlb") -Value 'OLD' -NoNewline
CheckEq (Install-Tree $src $Name) $true 'Install-Tree succeeds over an existing install'
CheckEq (Get-Content -LiteralPath (Join-Path $own "$Name.vlb") -Raw) 'dll' 'the shell was replaced'

# ===========================================================================
# Get-PluginDir — **アンインストーラと同じ規則**でなければならない
# （scripts/vw-uninstall.ps1 の同名関数）。
# ===========================================================================
T "Get-PluginDir appends the plug-in's own folder"
CheckEq (Get-PluginDir (Join-Path $Work 'Plug-Ins') $Name) (Join-Path (Join-Path $Work 'Plug-Ins') $Name) 'Plug-Ins -> Plug-Ins\<name>'

T "Get-PluginDir does not nest when it is already the plug-in's folder"
$already = Join-Path (Join-Path $Work 'Plug-Ins') $Name
CheckEq (Get-PluginDir $already $Name) $already 'already there -> unchanged'

# ===========================================================================
# Get-PluginName — the plug-in name is read from the archive, so -Name is
# optional for a manual install.
# ===========================================================================
T 'Get-PluginName reads the plug-in name off the shell module'
CheckEq (Get-PluginName (Join-Path $Work 'tree-all')) $Name 'name comes from <name>.vlb'

T 'Get-PluginName is empty when there is no shell in the directory'
$emptyDir = Join-Path $Work 'empty-dir'
New-Item -ItemType Directory -Force -Path $emptyDir | Out-Null
CheckEq (Get-PluginName $emptyDir) '' 'no module -> empty'

# ===========================================================================
# Get-InstalledShellId — the "nothing installed -> empty" branch.
# ===========================================================================
T 'Get-InstalledShellId is empty when nothing is installed'
$script:PluginsDir = Join-Path $Work 'nowhere'
CheckEq (Get-InstalledShellId $Name) '' 'absent stamp -> empty'

T 'Get-InstalledShellId reads the sidecar stamp from the plug-in folder'
$script:PluginsDir = Join-Path $Work 'plugins-stamp'
$own = Join-Path $script:PluginsDir $Name
New-Item -ItemType Directory -Force -Path $own | Out-Null
Set-Content -LiteralPath (Join-Path $own "$Name.shell-id") -Value "abc123def456`n"
CheckEq (Get-InstalledShellId $Name) 'abc123def456' 'trimmed sidecar value'

# ===========================================================================
# Get-ReleaseZip — resolve the distribution zip out of a release. Exact name
# first, then the "*.vlb.zip" fallback that keeps an OLD installed updater
# working after the asset is renamed.
# ===========================================================================
$Release = @'
{
  "assets": [
    { "name": "notes.txt", "browser_download_url": "https://example.test/dl/notes.txt" },
    { "name": "min-nano-ifc-import.vlb.zip",
      "browser_download_url": "https://example.test/dl/min-nano-ifc-import.vlb.zip" }
  ]
}
'@ | ConvertFrom-Json

T 'Get-ReleaseZip finds the asset by exact plug-in name'
$hit = Get-ReleaseZip $Release 'min-nano-ifc-import'
CheckEq $hit.Url 'https://example.test/dl/min-nano-ifc-import.vlb.zip' 'exact match wins'
CheckEq $hit.Name 'min-nano-ifc-import' 'reports the plug-in name'

T 'Get-ReleaseZip falls back to any *.vlb.zip and reports its plug-in name'
$hit = Get-ReleaseZip $Release ''
CheckEq $hit.Url 'https://example.test/dl/min-nano-ifc-import.vlb.zip' 'suffix match yields the url'
CheckEq $hit.Name 'min-nano-ifc-import' 'name comes off the asset name'

# 版ごとのアセット（docs/development/auto-update/versions.md）。2025 用は
# `<name>.vlb-vw2025.zip` で並び、**-Vw 2025 のときだけ**選ぶ。2025 のときに 2026 用へ倒さず、
# 2026 のときに 2025 用を拾わない（拾うと別の版の Plug-Ins へ入る）。
$ReleaseBoth = @'
{
  "assets": [
    { "name": "min-nano-ifc-import.vlb-vw2025.zip",
      "browser_download_url": "https://example.test/dl/vw2025.zip" },
    { "name": "min-nano-ifc-import.vlb.zip",
      "browser_download_url": "https://example.test/dl/vw2026.zip" }
  ]
}
'@ | ConvertFrom-Json
$ReleaseOnly2025 = '{ "assets": [ { "name": "min-nano-ifc-import.vlb-vw2025.zip", "browser_download_url": "https://example.test/dl/vw2025.zip" } ] }' | ConvertFrom-Json

T 'Get-ReleaseZip picks the untagged asset for 2026 and never the 2025 one'
$script:TargetVersion = '2026'
CheckEq (Get-ReleaseZip $ReleaseBoth '').Url 'https://example.test/dl/vw2026.zip' '2026 -> untagged'
CheckEq (Get-ReleaseZip $ReleaseOnly2025 '') $null '2026 never picks the 2025 asset'

T 'Get-ReleaseZip picks the version-tagged asset for 2025 and reports the plug-in name'
$script:TargetVersion = '2025'
$hit = Get-ReleaseZip $ReleaseBoth ''
CheckEq $hit.Url 'https://example.test/dl/vw2025.zip' 'suffix match, 2025'
CheckEq $hit.Name 'min-nano-ifc-import' 'name comes off the versioned asset name'
CheckEq (Get-ReleaseZip $ReleaseBoth 'min-nano-ifc-import').Url 'https://example.test/dl/vw2025.zip' 'exact match, 2025'
CheckEq (Get-ReleaseZip $Release '') $null '2025 never falls back to the 2026 asset'
$script:TargetVersion = '2026'

T 'Test-TargetVersion fills the default Plug-Ins folder from -Vw and rejects a malformed one'
$savedDir = $script:PluginsDir
# %APPDATA% は Linux の CI に無いので、この検査の間だけ作業フォルダを指させる。
$savedAppData = $env:APPDATA
$env:APPDATA = $Work
$script:PluginsDir = ''
$null = Read-Option @('-Vw', '2025')
CheckEq (Test-TargetVersion) $true '2025 is accepted'
CheckEq $script:PluginsDir (Join-Path $Work 'Nemetschek\Vectorworks\2025\Plug-Ins') 'default folder follows -Vw'
$env:APPDATA = $savedAppData
$script:PluginsDir = 'C:\p'
CheckEq (Test-TargetVersion) $true 'explicit folder is kept'
CheckEq $script:PluginsDir 'C:\p' 'explicit folder wins'
$script:TargetVersion = '20x5'
CheckEq (Test-TargetVersion) $false 'malformed version is rejected'
CheckEq ($script:LastError -like '*版が正しくありません*') $true 'the reason is recorded'
$script:TargetVersion = '2026'
$script:LastError = ''
$script:PluginsDir = $savedDir

T 'Get-ReleaseZip returns null when the release carries no distribution zip'
$noZip = '{ "assets": [ { "name": "notes.txt", "browser_download_url": "https://example.test/n" } ] }' | ConvertFrom-Json
CheckEq (Get-ReleaseZip $noZip '') $null 'no candidate -> null'

# ===========================================================================
# Read-Option — **unknown options must be ignored, not fatal.** A NEWER updater
# may hand an OLDER in-zip installer an option it has never heard of; refusing it
# would break exactly the update path this whole design exists to keep open.
# ===========================================================================
T 'Read-Option ignores unknown options and their values'
$script:Machine = $false
$opt = Read-Option @('-AFutureFlag', '-AFutureOption', 'value', '-Name', 'X', '-Machine')
CheckEq $opt.Name 'X' 'known options still bind after unknown ones'
CheckEq $script:Machine $true '-Machine was seen'

T 'Read-Option binds every documented option'
$script:Machine = $false
$opt = Read-Option @('-From', 'd', '-Zip', 'z', '-Url', 'u', '-Tag', 't')
CheckEq $opt.From 'd' '-From'
CheckEq $opt.Zip 'z' '-Zip'
CheckEq $opt.Url 'u' '-Url'
CheckEq $opt.Tag 't' '-Tag'

# ===========================================================================
# 改名（M47。min-nano_structure → min-nano-ifc-import）— **インストール済みの古い殻と
# アップデータは以前の名前しか知らない。** 古い殻は -Name min-nano_structure と、自分の
# 読み込まれたフォルダ（<Plug-Ins>\min-nano_structure）を渡してくる。新しい名前で入り、
# 以前の名前のフォルダは取り除かれなければならない（両方残ると同じ拡張が 2 つ読み込まれる）。
# ===========================================================================
$Legacy = 'min-nano_structure'
$New = 'min-nano-ifc-import'
$renameSrc = Join-Path $Work 'tree-renamed'
New-Tree $renameSrc $New

function New-Legacy([string] $plugins) {
    $dir = Join-Path $plugins $Legacy
    New-Tree $dir $Legacy
    Remove-Item -LiteralPath (Join-Path $dir 'vw-install.ps1') -Force
    return $dir
}

T "an old updater's call (legacy -Name and folder) installs under the new name"
$plugins = Join-Path $Work 'plugins-rename'
$legacyDir = New-Legacy $plugins
$script:PluginsDir = $legacyDir
$picked = Use-RenamedName $renameSrc $Legacy
CheckEq $picked $New 'the archive name is used'
CheckEq $script:PluginsDir $plugins 'the legacy folder is not used as the destination'
CheckEq (Install-Tree $renameSrc $picked) $true 'Install-Tree succeeds'
CheckPath (Join-Path (Join-Path $plugins $New) "$New.vlb") 'the new shell sits in its own folder'
CheckNoPath $legacyDir 'the legacy folder is gone'

T 'a manual install also removes a legacy folder left in Plug-Ins'
$plugins = Join-Path $Work 'plugins-rename-manual'
$legacyDir = New-Legacy $plugins
$script:PluginsDir = $plugins
$picked = Use-RenamedName $renameSrc $New
CheckEq $picked $New 'the new name stays'
CheckEq (Install-Tree $renameSrc $picked) $true 'Install-Tree succeeds'
CheckNoPath $legacyDir 'the legacy folder is gone'

T 'the install stops when the legacy release cannot be removed'
$plugins = Join-Path $Work 'plugins-rename-stuck'
$legacyDir = New-Legacy $plugins
# アンインストーラが無い版は取り除けない（削除の安全弁はアンインストーラに委ねる）。
Remove-Item -LiteralPath (Join-Path $legacyDir 'vw-uninstall.ps1') -Force
$script:PluginsDir = $legacyDir
$picked = Use-RenamedName $renameSrc $Legacy
CheckEq (Install-Tree $renameSrc $picked) $false 'Install-Tree fails'
CheckPath (Join-Path $legacyDir "$Legacy.vlb") 'the legacy release keeps working'
CheckNoPath (Join-Path $plugins $New) 'the new release is not placed next to it'

T 'leftovers of a legacy shell that Vectorworks held are cleaned up later'
# Vectorworks が読み込んでいた殻は、アンインストーラが退避（*.old-*）するだけで残る。
$plugins = Join-Path $Work 'plugins-rename-leftover'
$legacyDir = Join-Path $plugins $Legacy
New-Item -ItemType Directory -Force -Path $legacyDir | Out-Null
Set-Content -LiteralPath (Join-Path $legacyDir "$Legacy.vlb.old-abc123") -Value 'dll' -NoNewline
$script:PluginsDir = $plugins
CheckEq (Install-Tree $renameSrc $New) $true 'Install-Tree succeeds'
CheckNoPath $legacyDir 'the emptied legacy folder is gone'

T 'a legacy folder with other content is kept'
$plugins = Join-Path $Work 'plugins-rename-keep'
$legacyDir = Join-Path $plugins $Legacy
New-Item -ItemType Directory -Force -Path $legacyDir | Out-Null
Set-Content -LiteralPath (Join-Path $legacyDir 'notes.txt') -Value 'mine' -NoNewline
$script:PluginsDir = $plugins
CheckEq (Install-Tree $renameSrc $New) $true 'Install-Tree succeeds'
CheckPath (Join-Path $legacyDir 'notes.txt') 'a file that is not a leftover stays'

T 'a legacy-named archive (an older release) keeps its own name'
$legacySrc = Join-Path $Work 'tree-legacy'
New-Tree $legacySrc $Legacy
$script:PluginsDir = Join-Path $Work 'plugins-legacy-archive'
CheckEq (Use-RenamedName $legacySrc $Legacy) $Legacy 'the legacy name stays'

T 'a non-legacy -Name that the archive lacks is kept (Install-Tree refuses it)'
$script:PluginsDir = Join-Path $Work 'plugins-rename-wrong'
CheckEq (Use-RenamedName $renameSrc 'SomethingElse') 'SomethingElse' 'not renamed'

# ===========================================================================
Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue
Write-Output '---------------------------------------------------------------'
if ($script:TestsFailed -eq 0) {
    Write-Output ("PASS: all {0} checks passed." -f $script:TestsRun)
    exit 0
}
Write-Output ("FAIL: {0} of {1} checks failed." -f $script:TestsFailed, $script:TestsRun)
exit 1

<#
    vw-update.ps1 — download the latest CI build of the min-nano_structure Vectorworks
    plug-in and install it into your Vectorworks Plug-Ins folder (Windows; 2026, or
    2025 with VW_TARGET_VERSION=2025 — see "Overridable via environment" below).

    This is the Windows counterpart of scripts/vw-update.sh. On Windows a
    Vectorworks plug-in module is a "<name>.vlb" file (a DLL) with a sibling
    "<name>.vwr" resource, so this script installs those flat files rather than a
    macOS ".vwlibrary" bundle.

    Two channels, two separately-named plug-ins that can be installed at once:

      stable  -> "min-nano_structure.vlb"     from the rolling "stable" release (main).
      dev     -> "min-nano_structureDev.vlb"  from a per-branch "dev-<branch>" prerelease;
                 you pick which branch's build to install.

    The plug-in itself drives its own updates by invoking this same script (it is
    installed next to the .vlb, see src/Updater.cpp). The plug-in shows all of its
    own NATIVE Vectorworks dialogs, so this script exposes a small NON-INTERACTIVE,
    machine-readable back end for it — no dialogs of its own in those modes:

      q-stable            Print the stable channel status as key=value lines:
                          installed=<commit|none> / latest=<commit> / url=<zip url>
                          (or error=<message>).
      q-dev               Print installed=<commit|none> and installed-branch=<branch>,
                          then one TSV line per dev build:
                          "build<TAB>commit<TAB>name<TAB>url<TAB>branch"
                          (or error=<message>).
      do-install <url> <name>   Download+install "<name>.vlb"; print
                                [installed-shell=<id>] then "ok", or
                                error=<message>. No dialogs.
      q-pr-state <branch>...    For each branch, whether it still has an open PR:
                                "pr-state<TAB><open|closed|none|error><TAB><branch>"
                                (same contract as vw-update.sh). No dialogs.

    The interactive stable/dev modes are the manual, run-from-a-terminal fallback
    and prompt on the console. Like the macOS ones they always ask for a restart,
    although a payload-only change is picked up without one (src/PayloadSession.h).

    **ファイルの配置はこのスクリプトが決めない。** 走るのは常に**インストール済みの
    （＝古い）**この 1 本なので、ここに配置手順を持たせると「新しいビルドがどんな
    ファイルでできているか」を永遠に知らないままになる。実際 M21 で本体
    （.vwpayload）が増えたとき、古いアップデータはそれをコピーせず、利用者は zip を手動で
    ダウンロードして置き直す必要があった。

    そこで配置は**ダウンロードした zip の中の vw-install.ps1**（リリースのアセットとしても公開
    されている）へ委ねる。委ね先はそのビルドと同じ版なので、ファイル構成や手順が変わって
    も自動アップデートだけで追随できる。zip にインストーラが無い——この仕組みより前の
    リリース——ときだけ、下の自前の配置へ切り替わる。

    Usage:
      powershell -ExecutionPolicy Bypass -File vw-update.ps1            # ask which channel
      powershell -ExecutionPolicy Bypass -File vw-update.ps1 stable
      powershell -ExecutionPolicy Bypass -File vw-update.ps1 dev
      powershell -ExecutionPolicy Bypass -File vw-update.ps1 q-stable                 # (used by the plug-in)
      powershell -ExecutionPolicy Bypass -File vw-update.ps1 q-dev                    # (used by the plug-in)
      powershell -ExecutionPolicy Bypass -File vw-update.ps1 do-install <url> <name>  # (used by the plug-in)
      powershell -ExecutionPolicy Bypass -File vw-update.ps1 q-pr-state <branch>...   # (used by the plug-in)

    Requirements: Windows PowerShell 5.1+ (ships with Windows) or PowerShell 7.
    Uses only built-in cmdlets (Invoke-RestMethod / Invoke-WebRequest /
    Expand-Archive) — no extra tools, and because the repository is public, no
    authentication is required. A GitHub token is still sent when vw-token.ps1
    finds one (env / saved token / `gh`), to lift the API rate limit.

    Overridable via environment:
      VW_REPO            owner/repo             (default below)
      VW_TARGET_VERSION  Vectorworks の版（2026 / 2025。既定 2026）。どの版向けのアセットを
                         選ぶかと、VW_PLUGINS_DIR の既定を決める。プラグインは自分が
                         ビルドされた版を必ず渡す（src/Updater.cpp）
      VW_PLUGINS_DIR     Vectorworks Plug-Ins   (default: user folder for VW_TARGET_VERSION;
                         the plug-in always passes the folder it actually loaded from)
#>

#requires -version 5
$ErrorActionPreference = 'Stop'

# Prefer TLS 1.2 (older Windows PowerShell defaults can be lower) and emit UTF-8
# so the plug-in reads our Japanese error messages without mojibake.
try { [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12 } catch {}
try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false } catch {}

$VW_REPO = if ($env:VW_REPO) { $env:VW_REPO } else { 'min-nano/vectorworks-plugin-import-ifc-homeskz' }
$VW_API  = "https://api.github.com/repos/$VW_REPO"

# **アセットの名前に版の印を持たない版。** リリースの `<name>.vlb.zip` はこの版向けで、
# 版の印を持たない名前しか知らない**この仕組みより前のアップデータ**（すべて 2026 用）が
# 取りに来るのもこれ（Get-PluginZipUrl）。
$VW_UNTAGGED_VERSION = '2026'

# 対象の Vectorworks の版。プラグイン（殻）が自分にコンパイルされた版（CMake の
# VW_TARGET_VERSION）を環境変数で渡す。渡されない——手で実行した、またはこの仕組みより
# 前の殻が新しいこのスクリプトを呼んだ——ときは、版の印を持たない版（従来どおりの動き）。
# 4 桁の数字でなければ同じく既定へ倒す（アセット名に埋め込むので、任意の文字列は通さない）。
$VW_TARGET_VERSION = if ($env:VW_TARGET_VERSION -match '^20[0-9]{2}$') { $env:VW_TARGET_VERSION } else { $VW_UNTAGGED_VERSION }

$VW_PLUGINS_DIR = if ($env:VW_PLUGINS_DIR) { $env:VW_PLUGINS_DIR } else { Join-Path $env:APPDATA "Nemetschek\Vectorworks\$VW_TARGET_VERSION\Plug-Ins" }

# 配布 zip のアセット名の末尾。アセット名全体を固定せず末尾でも選べるように
# してあるのは、**将来アセット名（プラグイン名）が変わっても、インストール済みの古い
# このスクリプトが「見つかりません」で止まらない**ようにするため（Get-PluginZipUrl）。
# 版の印を持たない版（$VW_UNTAGGED_VERSION）のアセットの末尾である。
$VW_ZIP_SUFFIX = '.vlb.zip'
# 配置を委ねる先（ダウンロードした zip の直下にある）。冒頭のコメント参照。
$VW_INSTALLER = 'vw-install.ps1'

$script:LastError = ''
# 委ねたインストーラの機械可読な出力。委ねられなかったときは空のまま。
$script:InstallerOutput = ''

# ---------------------------------------------------------------------------
# GitHub REST + plug-in helpers.
#
# **公開リポジトリなのでトークンは要らない——が、あるなら必ず付ける。** 認証なしの
# GitHub API は **IP ごとに 1 時間 60 回**で、M24〜M37 の往復のパレットは 1 分ごとに
# q-dev を呼ぶ＝ちょうど上限。取り込みコマンドのついでの確認・「今すぐ確認」が
# 1 回でも加われば超え、以後その時間内はずっと 403 になる（実機 M27。macOS 側の
# scripts/vw-update.sh と同じ理由・同じ作り）。トークンを付ければ 1 時間 5000 回。
#
# トークンの在り処は同梱の vw-token.ps1 ただ 1 つ（CLAUDE.md「重複を作らない置き場所」）。
# **無くても止まらない**——読めなければ従来どおり認証なしで続ける。
# ---------------------------------------------------------------------------

$script:HaveTokenLib = $false
$tokenLib = Join-Path $PSScriptRoot 'vw-token.ps1'
if (Test-Path -LiteralPath $tokenLib) {
    . $tokenLib
    $script:HaveTokenLib = $true
}

# 直前の Invoke-GH が失敗した理由（1 行。日本語）。分からなければ空。
$script:ApiError = ''

# Get-ApiToken: トークン（無ければ空文字）。**探索そのものは vw-token.ps1 が持つ。**
function Get-ApiToken {
    if (-not $script:HaveTokenLib) { return '' }
    try {
        $t = Resolve-Token
        if ($t) { return [string]$t }
    } catch { }
    return ''
}

# Get-ResponseHeader: 応答ヘッダの値（無ければ空文字）。**読み方が 2 つある**——Windows
# PowerShell 5.1 の HttpWebResponse は添字で取得できるが、PowerShell 7 の HttpResponseMessage は
# GetValues で取得する。プラグインが起動するのは 5.1 だが、端末から 7 で走らせる人もいる。
function Get-ResponseHeader($response, [string] $name) {
    try {
        $value = $response.Headers[$name]
        if ($value) { return ([string]$value).Trim() }
    } catch { }
    try {
        $values = $response.Headers.GetValues($name)
        if ($values) { return ([string]@($values)[0]).Trim() }
    } catch { }
    return ''
}

# Get-ApiFailureReason: 例外を 1 行の日本語にする。**API 制限だけは別扱い**——いつ戻るかと
# 「認証の有無で上限が違う」ことまで言えば、待てばよいのか設定が要るのかが分かる。
# 「取得できませんでした」だけで終わらせないのは、MCP の vw_update が無人で回るから（M27）。
function Get-ApiFailureReason($err, [string] $token) {
    $response = $null
    try { $response = $err.Exception.Response } catch { }
    if (-not $response) {
        $message = ''
        try { $message = [string]$err.Exception.Message } catch { }
        if ($message) { return "GitHub へ届きませんでした（$message）。" }
        return 'GitHub へ届きませんでした。'
    }

    $code = 0
    try { $code = [int]$response.StatusCode } catch { }
    $remaining = Get-ResponseHeader $response 'X-RateLimit-Remaining'
    $reset = Get-ResponseHeader $response 'X-RateLimit-Reset'

    if (($code -eq 403 -or $code -eq 429) -and $remaining -eq '0') {
        $limit = if ($token) { '1 時間 5000 回' } else { '認証なしは 1 時間 60 回' }
        $mins = $null
        if ($reset -match '^[0-9]+$') {
            # **UFormat %s を使わない**——文化圏によっては小数点が変わり、解釈が一定しない。
            $now = [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
            $mins = [Math]::Ceiling(([int]$reset - $now) / 60.0)
            if ($mins -lt 0) { $mins = 0 }
        }
        if ($null -ne $mins) {
            return "GitHub の API 制限に達しました（$limit）。あと $mins 分で戻ります。"
        }
        return "GitHub の API 制限に達しました（$limit）。"
    }
    return "GitHub が HTTP $code を返しました。"
}

# Get-ApiError: error= の 1 行に添える本文。理由が分かっていれば追加する。**改行を入れない**
# ——プラグインは key=value の 1 行として読む（src/UpdaterParse.h の ValueOf）。
function Get-ApiError([string] $base) {
    if ($script:ApiError) { return ($base + '理由: ' + $script:ApiError) }
    return $base
}

# GET a GitHub API sub-path and return the parsed JSON. Throws on failure (the
# caller catches and reports $script:ApiError); the --max-time equivalent
# (-TimeoutSec) bounds it so the plug-in's periodic check can never hang
# Vectorworks on a slow/unreachable network.
function Invoke-GH([string] $subpath) {
    $script:ApiError = ''
    $token = Get-ApiToken
    $headers = @{ 'Accept' = 'application/vnd.github+json' }
    if ($token) { $headers['Authorization'] = "Bearer $token" }
    try {
        return Invoke-RestMethod -Uri "$VW_API/$subpath" -Headers $headers `
            -UserAgent 'vw-update' -TimeoutSec 20 -Method Get
    }
    catch {
        $script:ApiError = Get-ApiFailureReason $_ $token
        throw
    }
}

# browser_download_url of an asset by name, or $null.
function Get-AssetUrl($release, [string] $want) {
    foreach ($a in $release.assets) {
        if ($a.name -eq $want) { return $a.browser_download_url }
    }
    return $null
}

# 版の印を持つアセットの末尾（`<name>.vlb-vw2025.zip` の `.vlb-vw2025.zip`）。**末尾が
# $VW_ZIP_SUFFIX にならない形にしてある**のが要点——この仕組みより前のアップデータは
# 「末尾が .vlb.zip のもの」へ選び直すので、`-vw2025.vlb.zip` のような名前にすると、2026 用の
# アセットが見つからなかったときに 2025 用を拾いうる。
function Get-VersionedZipSuffix {
    return ".vlb-vw$VW_TARGET_VERSION.zip"
}

# 名前が完全一致するアセット、無ければ末尾が $suffix のアセットの URL。どちらも無ければ $null。
function Find-ZipUrl($release, [string] $name, [string] $suffix) {
    $url = Get-AssetUrl $release ($name + $suffix)
    if ($url) { return $url }
    foreach ($a in $release.assets) {
        if ($a.name -and $a.name.EndsWith($suffix)) { return $a.browser_download_url }
    }
    return $null
}

# 配布 zip の URL（このスクリプトが受け持つ版 $VW_TARGET_VERSION 向けのもの）。
#
# 1 つのリリースは、版の印を持たない `<name>.vlb.zip`（$VW_UNTAGGED_VERSION 向け）と、版の
# 印を持つ `<name>.vlb-vw<版>.zip`（それ以外の版向け）を並べて持つ。選ぶ順は:
#
#   1. 自分の版の印を持つアセット（名前の完全一致 → 末尾 Get-VersionedZipSuffix）。
#   2. **自分が $VW_UNTAGGED_VERSION のときだけ**、版の印を持たないアセット（完全一致 →
#      末尾 $VW_ZIP_SUFFIX）。
#
# **ほかの版は 2 へ進まない。** 進むと、その版向けのアセットが無いリリース（この仕組みより
# 前のもの・ビルドが失敗したもの）で 2026 用を拾い、別の版の Plug-Ins へ入れてしまう。
# 見つからなければ $null を返し、呼び出し側は「この版向けのビルドが無い」と扱う。
#
# 末尾での照合を残すのは、**名前が完全一致しなくても選び直す**ため。このスクリプトは
# インストール済みの（＝古い）ものが走るので、アセット名を固定すると名前（プラグイン名）が
# 変わった瞬間にアップデートの経路そのものが途切れる（利用者は手動でダウンロードするしか
# なくなる）。1 つのリリースが持つ配布 zip はチャンネルと版ごとに 1 つだけで、版ごとの末尾が
# 互いに他方の末尾にならない（Get-VersionedZipSuffix の注記）ので、取り違えは起きない。
function Get-PluginZipUrl($release, [string] $name) {
    $url = Find-ZipUrl -release $release -name $name -suffix (Get-VersionedZipSuffix)
    if ($url) { return $url }
    if ($VW_TARGET_VERSION -ne $VW_UNTAGGED_VERSION) { return $null }
    return (Find-ZipUrl -release $release -name $name -suffix $VW_ZIP_SUFFIX)
}

# Get-PluginDir: そのプラグインが持つフォルダ（<Plug-Ins>\<name>\）。**インストーラと
# 同じ規則**でなければならない（scripts/vw-install.ps1 の同名関数。片方だけ変えると、
# 入れた場所と読む場所が食い違う）。渡された先が既にそのフォルダなら追加しない——
# プラグインは「いま自分が読み込まれたフォルダ」を渡してくるので、そこが既に
# <Plug-Ins>\<name> である。
function Get-PluginDir([string] $root, [string] $name) {
    if ((Split-Path -Leaf $root) -eq $name) { return $root }
    return (Join-Path $root $name)
}

# First 7 chars of a commit-ish, or '' if empty/null.
function Get-Short($commitish) {
    if (-not $commitish) { return '' }
    $s = [string] $commitish
    return $s.Substring(0, [Math]::Min(7, $s.Length))
}

# Stamped commit of the installed build, read from the "<name>.commit" sidecar
# the build ships next to its .vlb, or "none". (The mac side reads VWBuildCommit
# from the bundle's Info.plist; Windows has no plist, hence the sidecar.)
function Get-InstalledCommit([string] $name) {
    $f = Join-Path (Get-PluginDir $VW_PLUGINS_DIR $name) "$name.commit"
    if (Test-Path -LiteralPath $f) {
        $c = Get-Content -LiteralPath $f -Raw -ErrorAction SilentlyContinue
        if ($c) { return $c.Trim() }
    }
    return 'none'
}

# インストール済みのビルドが出たブランチ。ビルドが .vlb の隣へ置く "<name>.branch" から
# 読む（mac 側は Info.plist の VWBuildBranch）。**乗り換え先のブランチを覚えている唯一の
# 場所**で、殻にコンパイルされた VW_BUILD_BRANCH は本体だけを入れ替えたあと前のブランチを
# 名乗ったままになる（src/UpdaterParse.h の ResolveCurrentDevBuild）。読めなければ空文字
# （プラグイン側はビルド一覧の sha 照合か、最後に殻の値を使う）。
function Get-InstalledBranch([string] $name) {
    $f = Join-Path (Get-PluginDir $VW_PLUGINS_DIR $name) "$name.branch"
    if (Test-Path -LiteralPath $f) {
        $c = Get-Content -LiteralPath $f -Raw -ErrorAction SilentlyContinue
        if ($c) { return $c.Trim() }
    }
    return ''
}

# 殻（.vlb）の ID。ビルドが .vlb の隣へ置く "<name>.shell-id" から読む。**「アップデートに
# Vectorworks の再起動が要るか」を決める鍵**で、プラグイン側は自分にコンパイルされた
# VW_SHELL_ID と突き合わせる——一致するなら本体（.vwpayload）を再読み込みするだけで反映される
# （src/PayloadAbi.h / src/UpdaterParse.h）。読めなければ空文字（＝判断できないので、
# プラグイン側は安全側＝「再起動が要る」へ倒す）。
function Get-InstalledShellId([string] $name) {
    $f = Join-Path (Get-PluginDir $VW_PLUGINS_DIR $name) "$name.shell-id"
    if (Test-Path -LiteralPath $f) {
        $c = Get-Content -LiteralPath $f -Raw -ErrorAction SilentlyContinue
        if ($c) { return $c.Trim() }
    }
    return ''
}

# Install $src at $dst, replacing whatever is there. A currently-loaded .vlb
# cannot be deleted on Windows, but it CAN be renamed out of the way — so move any
# existing file aside (best effort) before copying the new one in. Leftover
# ".old-*" files are swept on the next install, once Vectorworks has unmapped
# them. (Named with the approved "Install" verb, like Install-Build, so
# PSScriptAnalyzer's PSUseApprovedVerbs rule stays satisfied.)
function Install-File([string] $src, [string] $dst) {
    if (Test-Path -LiteralPath $dst) {
        $bak = "$([System.IO.Path]::GetFileName($dst)).old-$([System.IO.Path]::GetRandomFileName())"
        try { Rename-Item -LiteralPath $dst -NewName $bak -ErrorAction Stop }
        catch { try { Remove-Item -LiteralPath $dst -Force -ErrorAction Stop } catch {} }
    }
    Copy-Item -LiteralPath $src -Destination $dst -Force
}

# ---------------------------------------------------------------------------
# 配置は zip の中のインストーラへ委ねる（冒頭のコメント参照）。ここから下の自前の配置は
# **この仕組みより前のリリースが対象のときだけ**使う予備。
# ---------------------------------------------------------------------------

# Invoke-ZipInstaller: 展開済みの zip に入っている vw-install.ps1 へ配置を委ねる。委ね
# られたら、その機械可読な出力（installed-shell= / ok / error=）を 1 つの文字列で返す。
# 委ねられなければ $null（呼び出し側は自前の配置へ切り替える）。
#
# 「委ねられた」の判定は**結末の行が返ってきたか**で行う——インストーラが古い／壊れて
# いて何も出力しないときに、成功したと取り違えないため。
function Invoke-ZipInstaller([string] $work, [string] $name) {
    $inst = Join-Path $work $VW_INSTALLER
    if (-not (Test-Path -LiteralPath $inst)) { return $null }
    # ダウンロード由来の「ブロック」印（Zone.Identifier）を除去する。-ExecutionPolicy
    # Bypass でも走るが、除去しておくほうが確実で副作用が無い。
    try { Unblock-File -LiteralPath $inst -ErrorAction SilentlyContinue } catch {}
    try {
        # 子スクリプトとして呼ぶ（& なので exit してもこちらは終了しない）。
        $lines = & $inst -Machine -From $work -Name $name -PluginsDir $VW_PLUGINS_DIR
    }
    catch { return $null }
    if (-not $lines) { return $null }
    $out = @($lines | ForEach-Object { [string] $_ })
    if (-not ($out | Where-Object { $_ -eq 'ok' -or $_ -like 'error=*' })) { return $null }
    return ($out -join "`n")
}

# Download <url> and install "<name>.vlb" (plus its .vwpayload, .vwr, .commit,
# .branch, .shell-id and the updater script) into the plug-in's own folder under
# $VW_PLUGINS_DIR. Returns $true on success; sets $script:LastError
# on failure. Shows no UI (callers decide what, if anything, to display).
#
# 委ねられたときは、その出力を $script:InstallerOutput にそのまま入れて返す
# （Invoke-DoInstall がプラグインへそのまま渡す。増えたキーを途中で失わないため）。
function Install-Build([string] $url, [string] $name) {
    $script:LastError = ''
    $script:InstallerOutput = ''
    if (-not $url -or -not $name) { $script:LastError = '引数が不足しています。'; return $false }

    $tmp = New-Item -ItemType Directory -Force -Path (Join-Path ([System.IO.Path]::GetTempPath()) ("vwup-" + [System.IO.Path]::GetRandomFileName()))
    try {
        $zip = Join-Path $tmp.FullName "$name.vlb.zip"
        try { Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing -TimeoutSec 120 }
        catch { $script:LastError = 'ダウンロードに失敗しました。'; return $false }

        $work = Join-Path $tmp.FullName 'x'
        try { Expand-Archive -LiteralPath $zip -DestinationPath $work -Force }
        catch { $script:LastError = 'アーカイブの展開に失敗しました。'; return $false }

        # **配置はダウンロードした zip の中のインストーラへ委ねる**（上の Invoke-ZipInstaller）。
        $delegated = Invoke-ZipInstaller $work $name
        if ($delegated) {
            $script:InstallerOutput = $delegated
            if ($delegated -split "`n" | Where-Object { $_ -eq 'ok' }) { return $true }
            $err = ($delegated -split "`n" | Where-Object { $_ -like 'error=*' } | Select-Object -First 1)
            $script:LastError = if ($err) { $err.Substring(6) } else { 'インストールに失敗しました。' }
            return $false
        }

        # ここから下は予備——zip にインストーラが無い（この仕組みより前のリリース）
        # ときだけ通る。
        if (-not (Test-Path -LiteralPath (Join-Path $work "$name.vlb"))) {
            $script:LastError = "$name.vlb が zip 内に見つかりません。"; return $false
        }

        # 予備の配置も**プラグインのフォルダへ**入れる（上の Get-PluginDir）。読む側
        # （Get-InstalledCommit / Get-InstalledShellId）と食い違わせないため。
        $dest = Get-PluginDir $VW_PLUGINS_DIR $name
        if (-not (Test-Path -LiteralPath $dest)) {
            New-Item -ItemType Directory -Force -Path $dest | Out-Null
        }

        # Sweep backups left by a previous update (now that VW has released them).
        Get-ChildItem -LiteralPath $dest -Filter '*.old-*' -ErrorAction SilentlyContinue |
            ForEach-Object { try { Remove-Item -LiteralPath $_.FullName -Recurse -Force -ErrorAction Stop } catch {} }

        # "$name.vwpayload" が**本体**（殻が自分で読み込むモジュール）。これが入れ替われば
        # Vectorworks を再起動しなくても次の操作から新しいコードが動く（src/PayloadAbi.h）。
        # "$name.shell-id" は「殻まで変わったか」を次回の判断に使う控え。
        foreach ($f in @("$name.vlb", "$name.vwpayload", "$name.vwr", "$name.commit",
                         "$name.branch", "$name.shell-id", 'vw-update.ps1')) {
            $s = Join-Path $work $f
            if (Test-Path -LiteralPath $s) {
                try { Install-File $s (Join-Path $dest $f) }
                catch { $script:LastError = 'インストール先へのコピーに失敗しました。'; return $false }
            }
        }
        return $true
    }
    finally {
        try { Remove-Item -LiteralPath $tmp.FullName -Recurse -Force -ErrorAction SilentlyContinue } catch {}
    }
}

# ---------------------------------------------------------------------------
# Non-interactive, machine-readable back end for the plug-in. These print simple
# key=value / TSV lines to stdout and NEVER prompt — the plug-in parses them and
# shows its own native Vectorworks dialogs. Transient failures are reported as an
# "error=<message>" line so the plug-in stays in control of what the user sees.
# ---------------------------------------------------------------------------

# Get-ReleaseBranch: リリース本文（notes）の "branch=<name>" 行を読む。公開時に CI が
# 必ず書いている（.github/workflows/build.yml）。
#
# **なぜ表示名では駄目か。** dev プレリリースの name は "Dev: <branch> (<sha>)" なので、
# 「いま動いているのと同じブランチか」の照合には使えない。取り込みコマンドのついでに
# 走る確認は、**同じブランチの新しいビルドだけ**を抽出してブランチ選択のダイアログを
# 出さずに済ませる（src/UpdaterFlow.cpp の RunDevUpdateCheckWith）ので、そのままのブランチ名が
# 要る。読めなければ空——プラグイン側はそのとき何もしない側へ倒れる。
#
# **`body` は無いことがある**ので、直接 `$rel.body` と書かない。GitHub の API は本文の
# 無いリリースでもキー自体は返すが、テストの合成 JSON にはキーごと無い場合があり、
# `Set-StrictMode -Version Latest` の下では「存在しないプロパティ」が例外になる
# （tests/vw-update.Tests.ps1）。PSObject.Properties で有無を確かめてから読む。
function Get-ReleaseBranch($rel) {
    $prop = $rel.PSObject.Properties['body']
    if (-not $prop -or -not $prop.Value) { return '' }
    foreach ($line in ($prop.Value -split "`r?`n")) {
        if ($line -like 'branch=*') { return $line.Substring(7).Trim() }
    }
    return ''
}

function Invoke-QStable {
    try { $rel = Invoke-GH 'releases/tags/stable' }
    catch { Write-Output ('error=' + (Get-ApiError 'stable リリースを取得できませんでした。')); return }

    $latestFull = $rel.target_commitish
    $url = Get-PluginZipUrl $rel 'min-nano_structure'
    if (-not $latestFull) { Write-Output 'error=stable リリースの情報が不完全です。'; return }
    # 自分の版向けのアセットが無い（2025 用を載せる前のリリースなど）。別の版のものは
    # 選ばない（Get-PluginZipUrl）ので、ここで止めて理由を伝える。
    if (-not $url) {
        Write-Output "error=stable リリースに Vectorworks $VW_TARGET_VERSION 向けのビルドがありません。"
        return
    }

    Write-Output ("installed=" + (Get-InstalledCommit 'min-nano_structure'))
    Write-Output ("latest=" + (Get-Short $latestFull))
    Write-Output ("url=" + $url)
}

function Invoke-QDev {
    try { $rels = Invoke-GH 'releases?per_page=100' }
    catch { Write-Output ('error=' + (Get-ApiError 'リリース一覧を取得できませんでした。')); return }

    Write-Output ("installed=" + (Get-InstalledCommit 'min-nano_structureDev'))
    Write-Output ("installed-branch=" + (Get-InstalledBranch 'min-nano_structureDev'))

    foreach ($rel in $rels) {
        if ($rel.tag_name -like 'dev-*') {
            $url = Get-PluginZipUrl $rel 'min-nano_structureDev'
            if ($url) {
                $name = if ($rel.name) { $rel.name } else { $rel.tag_name }
                # Only list builds that actually have a downloadable asset（自分の版向けの
                # アセットが無いビルド——2025 用を載せる前のもの——も並べない）。
                Write-Output ("build`t" + (Get-Short $rel.target_commitish) + "`t" + $name + "`t" +
                              $url + "`t" + (Get-ReleaseBranch $rel))
            }
        }
    }
}

# q-pr-state <branch>...: ブランチごとに、PR が開いているかを 1 行で答える（macOS 側の
# scripts/vw-update.sh の q_pr_state と同じ形）。
#   pr-state<TAB><open|closed|none|error><TAB><branch>
# **プラグインは closed のものだけを片付ける**（src/core/FeedbackScratch.h）。迷ったら
# error へ倒す——消さない側である。
function Invoke-QPrState([string[]] $branches) {
    $owner = ($VW_REPO -split '/')[0]
    foreach ($branch in $branches) {
        if (-not $branch) { continue }
        $head = [uri]::EscapeDataString("${owner}:$branch")
        try { $prs = Invoke-GH "pulls?state=all&per_page=100&head=$head" }
        catch { Write-Output ("pr-state`terror`t" + $branch); continue }
        $any = $false
        $open = $false
        # **foreach 文で回す。** Windows PowerShell 5.1 の Invoke-RestMethod は JSON の配列を
        # 1 つの Object[] のまま返すことがあり、@() で包むと 1 要素にまとまってしまう。foreach 文は
        # どちらの形でも中身を 1 つずつ回し、$null（空の配列）なら 1 度も回らない。
        foreach ($pr in $prs) {
            $any = $true
            if ([string] $pr.state -eq 'open') { $open = $true }
        }
        $word = if ($open) { 'open' } elseif ($any) { 'closed' } else { 'none' }
        Write-Output ("pr-state`t" + $word + "`t" + $branch)
    }
}

function Invoke-DoInstall([string] $url, [string] $name) {
    $installed = Install-Build $url $name
    # 委ねたときは**その出力をそのまま出力する**。プラグインが読む契約
    # （installed-shell= / ok / error=）はインストーラ側が満たすので、ここで組み直すと
    # 将来キーが増えたときに失ってしまう。
    if ($script:InstallerOutput) { Write-Output $script:InstallerOutput; return }
    if ($installed) {
        # **いま入れた殻の ID を先に出す。** プラグインはこれを自分の VW_SHELL_ID と
        # 突き合わせて「再起動が要るか／本体の再読み込みで済むか」を決める
        # （src/UpdaterParse.h の NeedsRestartAfterInstall）。読めなければ行を出さない
        # ＝プラグインは安全側へ倒す。
        $shell = Get-InstalledShellId $name
        if ($shell) { Write-Output "installed-shell=$shell" }
        Write-Output 'ok'
    }
    else {
        $e = if ($script:LastError) { $script:LastError } else { 'インストールに失敗しました。' }
        Write-Output "error=$e"
    }
}

# ---------------------------------------------------------------------------
# Interactive, console-based fallback (manual runs from a terminal).
# ---------------------------------------------------------------------------

function Invoke-Stable {
    try { $rel = Invoke-GH 'releases/tags/stable' }
    catch { Write-Host ('エラー: ' + (Get-ApiError '安定版リリース (stable) を取得できませんでした。')) -ForegroundColor Red; return }

    $url = Get-PluginZipUrl $rel 'min-nano_structure'
    $latest = Get-Short $rel.target_commitish
    if (-not $latest) { Write-Host 'エラー: 安定版リリースの情報が不完全です。' -ForegroundColor Red; return }
    if (-not $url) { Write-Host "エラー: 安定版リリースに Vectorworks $VW_TARGET_VERSION 向けのビルドがありません。" -ForegroundColor Red; return }

    $installed = Get-InstalledCommit 'min-nano_structure'
    if ($installed -eq $latest) { Write-Host "既に最新です（build $installed）。"; return }

    Write-Host '新しい安定版ビルドがあります。'
    Write-Host "  インストール済み: $installed"
    Write-Host "  最新: $latest"
    if ((Read-Host 'インストールしますか？ [y/N]') -notmatch '^[yY]') { Write-Host 'スキップしました。'; return }

    if (Install-Build $url 'min-nano_structure') {
        Write-Host '更新しました。反映するには Vectorworks を再起動してください。' -ForegroundColor Green
    }
    else { Write-Host ("更新に失敗しました: " + $script:LastError) -ForegroundColor Red }
}

function Invoke-Dev {
    try { $rels = Invoke-GH 'releases?per_page=100' }
    catch { Write-Host ('エラー: ' + (Get-ApiError 'リリース一覧を取得できませんでした。')) -ForegroundColor Red; return }

    $builds = @()
    foreach ($rel in $rels) {
        if ($rel.tag_name -like 'dev-*') {
            $url = Get-PluginZipUrl $rel 'min-nano_structureDev'
            if ($url) {
                $builds += [pscustomobject]@{
                    Name   = if ($rel.name) { $rel.name } else { $rel.tag_name }
                    Commit = Get-Short $rel.target_commitish
                    Url    = $url
                }
            }
        }
    }
    if ($builds.Count -eq 0) { Write-Host '開発版ビルド (dev-*) がまだありません。対象ブランチを push してビルドを走らせてください。'; return }

    Write-Host ("インストール済み: " + (Get-InstalledCommit 'min-nano_structureDev'))
    Write-Host '利用可能な開発版ビルド:'
    for ($i = 0; $i -lt $builds.Count; $i++) {
        Write-Host ("  [{0}] {1} ({2})" -f ($i + 1), $builds[$i].Name, $builds[$i].Commit)
    }

    $sel = Read-Host 'インストールするビルド番号（Enter でキャンセル）'
    if (-not $sel) { Write-Host 'キャンセルしました。'; return }
    $n = 0
    if (-not [int]::TryParse($sel, [ref] $n) -or $n -lt 1 -or $n -gt $builds.Count) {
        Write-Host '無効な選択です。'; return
    }

    $b = $builds[$n - 1]
    if (Install-Build $b.Url 'min-nano_structureDev') {
        Write-Host 'インストールしました。反映するには Vectorworks を再起動してください。' -ForegroundColor Green
    }
    else { Write-Host ("インストールに失敗しました: " + $script:LastError) -ForegroundColor Red }
}

# ---------------------------------------------------------------------------
# Dispatch only when this file is EXECUTED (the plug-in runs it with -File; a
# manual run is the same), NOT when it is dot-sourced. The unit tests
# (tests/vw-update.Tests.ps1) dot-source the script to call its back-end
# functions (Get-AssetUrl / Invoke-QStable / Invoke-QDev / Invoke-QPrState /
# Invoke-DoInstall and their helpers) with Invoke-GH / Invoke-WebRequest stubbed
# out — there $MyInvocation.InvocationName is '.', so the switch below does not
# run. This is the PowerShell analogue of the BASH_SOURCE guard in vw-update.sh,
# and of the IUpdaterHost seam that makes UpdaterFlow.cpp testable.
if ($MyInvocation.InvocationName -ne '.') {
    $mode = if ($args.Count -ge 1) { [string] $args[0] } else { '' }

    switch ($mode) {
        'q-stable'   { Invoke-QStable }
        'q-dev'      { Invoke-QDev }
        'do-install' { Invoke-DoInstall ([string] $args[1]) ([string] $args[2]) }
        'q-pr-state' { Invoke-QPrState ([string[]] @($args | Select-Object -Skip 1)) }
        'stable'     { Invoke-Stable }
        'dev'        { Invoke-Dev }
        '' {
            Write-Host 'どのビルドを確認しますか？'
            Write-Host '  [1] stable（安定版 / main）'
            Write-Host '  [2] dev（開発版 / ブランチ選択）'
            switch (Read-Host '番号') {
                '1' { Invoke-Stable }
                '2' { Invoke-Dev }
                default { Write-Host 'キャンセルしました。' }
            }
        }
        default { Write-Output "error=不明なチャンネル: '$mode'（stable / dev / q-stable / q-dev / do-install / q-pr-state）。" }
    }
}

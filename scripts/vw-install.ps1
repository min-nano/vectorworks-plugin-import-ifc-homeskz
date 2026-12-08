<#
    vw-install.ps1 — install ONE build of the min-nano-ifc-import Vectorworks plug-in
    into a Vectorworks Plug-Ins folder (Windows; 2026 by default, 2025 with -Vw 2025).

    This is the Windows counterpart of scripts/vw-install.sh; see that file's
    header for the full rationale. In short:

    **このスクリプトは「配置の手順」そのもので、リリースと一緒に配られる。**
    配布 zip の直下に同梱され、リリースのアセットとしても単独で公開される。走るのは
    常に**インストール済みの（＝古い）** vw-update.ps1 なので、配置の知識をそちらに
    置くと「新しいビルドがどんなファイルでできているか」を永遠に知らないままになる
    ——実際 M21 で本体（.vwpayload）が増えたとき、古いアップデータはそれをコピーせず、
    利用者は zip を手動でダウンロードして置き直す必要があった。そこで vw-update.ps1 は
    **ダウンロードした zip の中のこのスクリプトへ配置を委ねる**。

    配置の規則はひとつ: **zip の直下にあるものを、そのまま置く。**
    ファイル名を列挙しない——列挙した瞬間に「増えたファイルを漏らす」という、いま
    直している不具合がそのまま再発する。除くのはインストーラ自身（.ps1 / .sh）と
    __MACOSX だけ（$VW_NOT_INSTALLED）。

    置き先は **Plug-Ins の直下ではなく、プラグインが自分で持つフォルダ**である:

        <Plug-Ins>\min-nano-ifc-import\min-nano-ifc-import.vlb
        <Plug-Ins>\min-nano-ifc-import\min-nano-ifc-import.vwpayload
        <Plug-Ins>\min-nano-ifc-import\vw-uninstall.ps1  ほか

    こうしておくとそのプラグインのものが 1 か所に閉じるので、取り除くのが「フォルダを
    1 つ消す」で済む（vw-uninstall.ps1）。

    入れる前に、**いま入っている版を、その版自身のアンインストーラで取り除く**
    （下記 Uninstall-PreviousRelease）。

    Usage:
      powershell -ExecutionPolicy Bypass -File vw-install.ps1                     # stable
      powershell -ExecutionPolicy Bypass -File vw-install.ps1 -Tag dev-feature-x-12-abc1234
      powershell -ExecutionPolicy Bypass -File vw-install.ps1 -Vw 2025           # VW 2025 向けの最新のリリース
      powershell -ExecutionPolicy Bypass -File vw-install.ps1 -Zip <file>
      powershell -ExecutionPolicy Bypass -File vw-install.ps1 -From <dir> -Machine

    Options:
      -Name <plugin>      min-nano-ifc-import（以前の名前 min-nano_structure は新しい名前で入れる。以前の開発版は min-nano_structureDev。既定は自動判定）
      -PluginsDir <dir>   Plug-Ins（またはプラグインのフォルダそのもの）。既定は
                          VW_PLUGINS_DIR、無ければ -Vw の版のユーザフォルダ
      -Vw <version>       対象の Vectorworks の版（2026 / 2025。既定は VW_TARGET_VERSION、
                          無ければ 2026）。リリースからどの版向けのアセットを取るかと、
                          -PluginsDir の既定を決める（-Zip / -Url / -From では
                          インストール先の既定だけに効く）
      -From <dir>         展開済みのディレクトリから入れる（ダウンロードしない）
      -Zip <file>         手元の zip から入れる
      -Url <url>          この zip をダウンロードして入れる
      -Tag <tag>          このリリース（既定は最新のリリース）からダウンロードして入れる
      -Machine            機械可読な出力にする（installed-shell= / ok / error=）。
                          プラグイン側の vw-update.ps1 do-install が使う
      -Help               使い方

    **知らないオプションはエラーにせず読み飛ばす。** 新しい vw-update.ps1 が古いリリースの zip
    に入ったこのスクリプトを呼ぶ、という向きが起こりうるので、増えた引数で失敗しないように
    しておく（そのために param() ブロックを使わず $args を自分で読む——param() だと未知の
    名前付き引数が束縛エラーになる）。

    Requirements: Windows PowerShell 5.1+ (ships with Windows) or PowerShell 7.
    Uses only built-in cmdlets — no extra tools, and because the repository is
    public, no authentication.

    Overridable via environment:
      VW_REPO            owner/repo             (default below)
      VW_TARGET_VERSION  Vectorworks の版        (default: 2026。-Vw が優先する)
      VW_PLUGINS_DIR     Vectorworks Plug-Ins   (default: user folder for that version)
#>

#requires -version 5
$ErrorActionPreference = 'Stop'

# Prefer TLS 1.2 (older Windows PowerShell defaults can be lower) and emit UTF-8
# so the plug-in reads our Japanese messages without mojibake. Both are optional
# niceties older hosts may reject, hence the empty catches.
try { [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12 } catch {}
try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false } catch {}

$VW_REPO = if ($env:VW_REPO) { $env:VW_REPO } else { 'min-nano/vectorworks-plugin-import-ifc-homeskz' }
$VW_API = "https://api.github.com/repos/$VW_REPO"

# 殻の拡張子（Windows のプラグインモジュールは "<name>.vlb" という DLL）。zip の
# 取り違えを検出するのと、アーカイブからプラグイン名を読み取るのに使う。
$VW_SHELL_EXT = '.vlb'
# 配布 zip のアセット名の末尾。**プラグイン名が変わっても機能する**ようにアセット名そのもの
# ではなく末尾で照合する。版の印を持たない版（$VW_UNTAGGED_VERSION）のアセットの末尾である。
$VW_ZIP_SUFFIX = '.vlb.zip'
# **アセットの名前に版の印を持たない版。** それ以外の版のアセットは `<name>.vlb-vw<版>.zip`
# ——末尾が $VW_ZIP_SUFFIX にならない形——で並ぶ（理由は scripts/vw-update.ps1 の
# Get-VersionedZipSuffix。選び方の規則も同じ）。
$VW_UNTAGGED_VERSION = '2026'
# 置かないもの（インストーラ自身。プラグインの一部ではない）。**アンインストーラは
# 置く**——次のアップデートがこれを使う（Uninstall-PreviousRelease）。
$VW_NOT_INSTALLED = @('vw-install.ps1', 'vw-install.sh', '__MACOSX')
# インストール先へ一緒に置くアンインストーラ（scripts/vw-uninstall.ps1 の冒頭）。
$VW_UNINSTALLER = 'vw-uninstall.ps1'
# **以前の名前**（M23〜M46 の `min-nano_structure`）。M47 で `min-nano-ifc-import` へ改名した。
# インストール済みの（＝古い）殻とアップデータは以前の名前しか知らないので、-Name に以前の
# 名前を、-PluginsDir に以前の名前のフォルダそのものを渡してくる。そこで渡された名前の殻が
# アーカイブに無く、それが以前の名前なら**アーカイブの名前で入れ**（Use-RenamedName）、入れる
# 前に**以前の名前のフォルダを、その版自身のアンインストーラで取り除く**（Uninstall-LegacyRelease）。
# 両方が残ると、同じ UUID・ユニバーサル名を持つ殻が 2 つ読み込まれる（scripts/vw-install.sh と同じ）。
$VW_LEGACY_NAMES = @('min-nano_structure')

$script:LastError = ''
$script:Machine = $false
$script:ExitCode = 0
# 対象の版（-Vw。既定は VW_TARGET_VERSION、無ければ版の印を持たない版）。環境変数は 4 桁の
# 数字のときだけ使う——アップデータから呼ばれるとき（-From）はプラグインが渡した値を
# 受け継ぐので、読めない値で配置まで失敗させない。-Vw で渡された値は Test-TargetVersion が
# 検証する。
$script:TargetVersion = if ($env:VW_TARGET_VERSION -match '^20[0-9]{2}$') { $env:VW_TARGET_VERSION } else { $VW_UNTAGGED_VERSION }
# インストール先。空なら Test-TargetVersion が $script:TargetVersion のユーザフォルダで埋める
# （-Vw を読んだあとでなければ既定を決められない）。
$script:PluginsDir = if ($env:VW_PLUGINS_DIR) { $env:VW_PLUGINS_DIR } else { '' }

# 人が実行したときだけ進捗を出す（machine モードは機械可読な行しか出さない）。
function Write-Note([string] $message) {
    if (-not $script:Machine) { Write-Host $message }
}

function Show-Usage {
    Write-Host 'vw-install.ps1 — min-nano-ifc-import を Vectorworks の Plug-Ins へ入れる'
    Write-Host '  -Name <plugin>     min-nano-ifc-import（以前の開発版は min-nano_structureDev。既定は自動判定）'
    Write-Host '  -Vw <version>      対象の Vectorworks の版（2026 / 2025。既定: 2026）'
    Write-Host '  -PluginsDir <dir>  インストール先（既定: -Vw の版のユーザフォルダ）'
    Write-Host '  -From <dir>        展開済みのディレクトリから入れる'
    Write-Host '  -Zip <file>        手元の zip から入れる'
    Write-Host '  -Url <url>         この zip を落として入れる'
    Write-Host '  -Tag <tag>         このリリースから落として入れる（既定: 最新のリリース）'
    Write-Host '  -Machine           機械可読な出力（installed-shell= / ok / error=）'
}

# ---------------------------------------------------------------------------
# GitHub REST helpers. **vw-update.ps1 と似たものがコピーされているのは意図的**で、この
# ファイルは**単独で配られて単独で走る**（リリースからダウンロードした 1 ファイルだけが
# 手元にある）から、他のスクリプトをドットソースできない。コピーは簡略版で、トークン
# （vw-token.ps1）も失敗理由の組み立ても持たない（API を呼び出すのは手動でリリースから
# 入れるときだけ）。
# ---------------------------------------------------------------------------
function Invoke-GH([string] $subpath) {
    return Invoke-RestMethod -Uri "$VW_API/$subpath" `
        -Headers @{ 'Accept' = 'application/vnd.github+json' } `
        -UserAgent 'vw-install' -TimeoutSec 20 -Method Get
}

# $script:TargetVersion 向けの配布 zip の末尾を、優先する順に返す。自分の版の印を持つもの、
# 次に（自分が版の印を持たない版のときだけ）印の無いもの。**ほかの版は印の無いもの
# （＝2026 用）へ進まない**——進むと、その版向けのアセットが無いリリースで別の版のビルドを
# 入れてしまう（scripts/vw-update.ps1 の Get-PluginZipUrl と同じ規則）。
function Get-ZipSuffixList {
    $list = @("$VW_SHELL_EXT-vw$($script:TargetVersion).zip")
    if ($script:TargetVersion -eq $VW_UNTAGGED_VERSION) { $list += $VW_ZIP_SUFFIX }
    return $list
}

# リリースの JSON から $script:TargetVersion 向けの配布 zip を 1 つ選ぶ。末尾ごとに
# （Get-ZipSuffixList の順に）、`want` が与えられていればその名前で厳密に、そうでなければ
# **その末尾のアセット**を選ぶ（アセット名が将来変わっても追随できる）。戻りは
# @{ Url; Name } か $null。
function Get-ReleaseZip($release, [string] $want) {
    foreach ($sfx in (Get-ZipSuffixList)) {
        foreach ($a in $release.assets) {
            if ($want) {
                if ($a.name -eq ($want + $sfx)) {
                    return [pscustomobject]@{ Url = $a.browser_download_url; Name = $want }
                }
            }
            elseif ($a.name -and $a.name.EndsWith($sfx)) {
                $n = $a.name.Substring(0, $a.name.Length - $sfx.Length)
                return [pscustomobject]@{ Url = $a.browser_download_url; Name = $n }
            }
        }
    }
    return $null
}

# 展開済みディレクトリから殻を探し、その名前をプラグイン名として返す（-Name 省略時）。
# -Filter ではなく Where-Object で絞るのは、Windows の -Filter が 8.3 名まで照合して
# "*.vlb" が ".vlb 以外で始まる長い拡張子" にも一致することがあるため。
function Get-PluginName([string] $dir) {
    $hit = Get-ChildItem -LiteralPath $dir -ErrorAction SilentlyContinue |
        Where-Object { $_.Name.EndsWith($VW_SHELL_EXT) } | Select-Object -First 1
    if ($hit) { return $hit.BaseName }
    return ''
}

# 殻の ID（ビルドが .vlb の隣へ置く "<name>.shell-id"）。**「アップデートに Vectorworks の
# 再起動が要るか」を決める鍵**で、プラグインは自分にコンパイルされた VW_SHELL_ID と
# 突き合わせる——一致するなら本体（.vwpayload）を再読み込みするだけで反映される
# （src/PayloadAbi.h / src/UpdaterParse.h）。読めなければ空＝プラグインは安全側
# （再起動が要る）へ倒す。
function Get-InstalledShellId([string] $name) {
    $f = Join-Path (Get-PluginDir $script:PluginsDir $name) "$name.shell-id"
    if (Test-Path -LiteralPath $f) {
        $c = Get-Content -LiteralPath $f -Raw -ErrorAction SilentlyContinue
        if ($c) { return $c.Trim() }
    }
    return ''
}

# ---------------------------------------------------------------------------
# 配置。**このスクリプトの中心部分で、ここだけが「プラグインがどんなファイルでできているか」を
# 知っている。**
# ---------------------------------------------------------------------------

# Install-File: $src を $dst へ置く。**読み込み中の .vlb は削除できないが、退避することは
# できる**ので、既にあるものは best-effort で改名して退避してからコピーする。残った ".old-*" は
# 次のインストールで（Vectorworks がファイルを解放したあとに）削除する。ロック中のファイルが消せない
# のは想定内なので、catch は空でよい。
function Install-File([string] $src, [string] $dst) {
    if (Test-Path -LiteralPath $dst) {
        $bak = "$([System.IO.Path]::GetFileName($dst)).old-$([System.IO.Path]::GetRandomFileName())"
        try { Rename-Item -LiteralPath $dst -NewName $bak -ErrorAction Stop }
        catch { try { Remove-Item -LiteralPath $dst -Recurse -Force -ErrorAction Stop } catch {} }
    }
    Copy-Item -LiteralPath $src -Destination $dst -Recurse -Force
}

# Get-PluginDir: 実際に置くフォルダ。**プラグインは自分のフォルダを 1 つ持つ**
# （<Plug-Ins>\<name>\。冒頭のコメント参照）。
#
# **渡された先が既にそのフォルダなら追加しない。** 自動アップデートのとき、プラグインは
# 「いま自分が読み込まれたフォルダ」を渡してくる——サブフォルダ化のあとはそれ自身が
# <Plug-Ins>\<name> なので、無条件に追加すると更新のたびに <name>\<name>\… と際限なく
# 深くなる。vw-uninstall.ps1 の同名関数と**同じ規則**でなければならない。
function Get-PluginDir([string] $root, [string] $name) {
    if ((Split-Path -Leaf $root) -eq $name) { return $root }
    return (Join-Path $root $name)
}

# Uninstall-PreviousRelease: **いま入っている版を、その版自身が置いていったアンインストーラで
# 取り除く。** 置く側が「新しい版」の知識を持つのと対で、取り除く側は「いま入っている
# 版」の知識を持つ（scripts/vw-uninstall.ps1 の冒頭）。
#
# 見つからなければ何もしない（初回インストール、あるいはこの仕組みより前の版）。失敗
# しても続行する——このあとどのみち上書きするので、取り除けなかったことを理由に
# インストールごと失敗させるのは得策ではない。
#
# **一時ディレクトリへコピーしてから走らせる。** アンインストーラは自分が消すフォルダの中に
# あるためで、コピーしておけば元が消えても最後まで実行できる。
# 動詞が "Uninstall" なのは意図的（"Remove" だと PSScriptAnalyzer が ShouldProcess の
# 実装を要求する。scripts/vw-uninstall.ps1 の Uninstall-PluginDir と同じ理由）。
function Uninstall-PreviousRelease([string] $dest, [string] $name) {
    $src = Join-Path $dest $VW_UNINSTALLER
    if (-not (Test-Path -LiteralPath $src)) { return }
    # コピー先は**この関数が自分で作る**——呼び出し側から受け取ると、渡し忘れたときに想定外の
    # 場所へ書きに行く（bash 版で実際にそれをやり、root では成功してしまってテストと
    # CI の結果が食い違った）。
    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) ('vwunin-' + [System.IO.Path]::GetRandomFileName())
    try {
        New-Item -ItemType Directory -Force -Path $tmp | Out-Null
        $copy = Join-Path $tmp $VW_UNINSTALLER
        Copy-Item -LiteralPath $src -Destination $copy -Force
        try { Unblock-File -LiteralPath $copy -ErrorAction SilentlyContinue } catch {}
        Write-Note 'いま入っている版を取り除きます…'
        try { & $copy -Machine -Name $name -PluginsDir $dest | Out-Null } catch {}
    }
    catch {}
    finally {
        try { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue } catch {}
    }
}

# Use-RenamedName: 改名の前の殻とアップデータから呼ばれたときに、入れる名前と置き先を新しい
# 名前へ直す（$VW_LEGACY_NAMES の注記）。戻りは入れる名前で、置き先は $script:PluginsDir へ
# 書き戻す。
#
#   * 名前 … 渡された名前の殻がアーカイブに無く、それが以前の名前なら、アーカイブにある殻の
#     名前を使う。以前の名前でなければそのまま返す（取り違えた zip は Install-Tree が従来どおり
#     検出する）。
#   * 置き先 … -PluginsDir が以前の名前のフォルダそのもの（古い殻は自分の読み込まれた
#     フォルダを渡す）なら、その親（Plug-Ins）にする。
function Use-RenamedName([string] $work, [string] $name) {
    if (-not (Test-Path -LiteralPath (Join-Path $work "$name$VW_SHELL_EXT")) -and
        ($VW_LEGACY_NAMES -contains $name)) {
        $guessed = Get-PluginName $work
        if ($guessed -and -not ($VW_LEGACY_NAMES -contains $guessed)) {
            Write-Note "$name は $guessed へ改名しました。$guessed として入れます。"
            $name = $guessed
        }
    }
    $leaf = Split-Path -Leaf $script:PluginsDir
    if ($leaf -ne $name -and ($VW_LEGACY_NAMES -contains $leaf)) {
        $script:PluginsDir = Split-Path -Parent $script:PluginsDir
    }
    return $name
}

# Uninstall-LegacyRelease: 以前の名前のフォルダを、**その版自身のアンインストーラで**取り除く
# （Uninstall-PreviousRelease と同じ道。削除の安全弁はアンインストーラが持つ）。取り除けずに
# 殻が残ったら失敗にする——新しい版を入れると同じ拡張が 2 つ読み込まれるため、以前の版を
# 動くまま残すほうがよい。
#
# Vectorworks が以前の殻を読み込んでいると、アンインストーラは殻を退避（*.old-*）するだけで
# 消せない。退避したものは拡張子が変わってもう読み込まれないので成功とし、ここで消せる
# ものを消す（**以前の名前のフォルダの直下の *.old-* だけ**。Install-Tree が自分のフォルダで
# 行う掃除と同じ範囲）。残ったものは次のインストールがまたここで消し、空になればフォルダも消す。
function Uninstall-LegacyRelease([string] $name) {
    $root = $script:PluginsDir
    if ((Split-Path -Leaf $root) -eq $name) { $root = Split-Path -Parent $root }
    foreach ($legacy in $VW_LEGACY_NAMES) {
        if ($legacy -eq $name) { continue }
        $dir = Join-Path $root $legacy
        if (-not (Test-Path -LiteralPath $dir -PathType Container)) { continue }
        Write-Note "以前の名前（$legacy）の版を取り除きます…"
        Uninstall-PreviousRelease -dest $dir -name $legacy
        if (Test-Path -LiteralPath (Join-Path $dir "$legacy$VW_SHELL_EXT")) {
            $script:LastError = "以前の名前の版（$dir）を取り除けませんでした。"
            return $false
        }
        Get-ChildItem -LiteralPath $dir -Filter '*.old-*' -Force -ErrorAction SilentlyContinue |
            ForEach-Object { try { Remove-Item -LiteralPath $_.FullName -Recurse -Force -ErrorAction Stop } catch {} }
        # 空のときだけ消す（-Recurse を付けないので、中身があれば失敗して何も消さない）。
        if (-not (Get-ChildItem -LiteralPath $dir -Force -ErrorAction SilentlyContinue)) {
            try { Remove-Item -LiteralPath $dir -Force -ErrorAction Stop } catch {}
        }
    }
    return $true
}

# Install-Tree: 展開済みディレクトリの直下にあるものを、そのままプラグインのフォルダへ
# 置く。**列挙しない**のが要点（冒頭のコメント参照）。
function Install-Tree([string] $work, [string] $name) {
    # 取り違えた zip をそのまま配置しないための最低限の確認。**取り除くより先に確かめる**
    # ——ここで検出できなかったら、消しただけで入れられない状態になる。
    if (-not (Test-Path -LiteralPath (Join-Path $work "$name$VW_SHELL_EXT"))) {
        $script:LastError = "$name$VW_SHELL_EXT がアーカイブ内に見つかりません。"
        return $false
    }

    $dest = Get-PluginDir $script:PluginsDir $name

    # 改名の前の版が残っていれば先に取り除く（Uninstall-LegacyRelease）。
    if (-not (Uninstall-LegacyRelease $name)) { return $false }

    # 入れる前に前の版を取り除く（上記）。
    Uninstall-PreviousRelease -dest $dest -name $name

    if (-not (Test-Path -LiteralPath $dest)) {
        New-Item -ItemType Directory -Force -Path $dest | Out-Null
    }

    # 退避（*.old-*）の掃除。アンインストールが退避したものと、前回の更新が残したもの
    # の両方が対象で、Vectorworks がファイルを解放していれば消える。
    Get-ChildItem -LiteralPath $dest -Filter '*.old-*' -ErrorAction SilentlyContinue |
        ForEach-Object { try { Remove-Item -LiteralPath $_.FullName -Recurse -Force -ErrorAction Stop } catch {} }

    foreach ($item in Get-ChildItem -LiteralPath $work -Force -ErrorAction SilentlyContinue) {
        if ($VW_NOT_INSTALLED -contains $item.Name) { continue }
        try { Install-File $item.FullName (Join-Path $dest $item.Name) }
        catch {
            $script:LastError = "インストール先へのコピーに失敗しました（$($item.Name)）。"
            return $false
        }
        Write-Note "  置きました: $($item.Name)"
    }
    return $true
}

# ---------------------------------------------------------------------------
# 取得する → 展開する。戻りは @{ Dir; Name } か $null（理由は $script:LastError）。
# ---------------------------------------------------------------------------
function Resolve-Source([hashtable] $opt, [string] $tmp) {
    $name = $opt.Name

    # 1) 展開済みを渡された（アップデータからの呼び出し）。
    if ($opt.From) {
        if (-not (Test-Path -LiteralPath $opt.From)) {
            $script:LastError = "指定されたディレクトリがありません: $($opt.From)"
            return $null
        }
        if (-not $name) { $name = Get-PluginName $opt.From }
        if (-not $name) { $script:LastError = 'アーカイブ内にプラグインが見つかりません。'; return $null }
        return [pscustomobject]@{ Dir = $opt.From; Name = $name }
    }

    # 2) zip / URL / リリースのいずれかから zip を得る。
    $zip = $opt.Zip
    if (-not $zip) {
        $url = $opt.Url
        if (-not $url) {
            # タグを指定しなければ最新のリリース（main の最新のビルド。GitHub の latest）。
            $tag = if ($opt.Tag) { $opt.Tag } else { 'latest' }
            $path = if ($opt.Tag) { "releases/tags/$($opt.Tag)" } else { 'releases/latest' }
            try { $rel = Invoke-GH $path }
            catch { $script:LastError = "リリース '$tag' を取得できませんでした。"; return $null }
            $found = Get-ReleaseZip $rel $name
            if (-not $found) {
                $script:LastError = "リリース '$tag' に Vectorworks $($script:TargetVersion) 向けの配布 zip が見つかりません。"
                return $null
            }
            $url = $found.Url
            if (-not $name) { $name = $found.Name }
            Write-Note "リリース '$tag' から $name を取得します。"
        }
        $zip = Join-Path $tmp 'download.zip'
        try { Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing -TimeoutSec 300 }
        catch { $script:LastError = 'ダウンロードに失敗しました。'; return $null }
    }

    $work = Join-Path $tmp 'unpacked'
    try { Expand-Archive -LiteralPath $zip -DestinationPath $work -Force }
    catch { $script:LastError = 'アーカイブの展開に失敗しました。'; return $null }

    if (-not $name) { $name = Get-PluginName $work }
    if (-not $name) { $script:LastError = 'アーカイブ内にプラグインが見つかりません。'; return $null }
    return [pscustomobject]@{ Dir = $work; Name = $name }
}

# 対象の版を確かめ、インストール先の既定を埋める。版はアセット名とパスに埋め込むので、
# 4 桁の数字以外は通さない。
function Test-TargetVersion {
    if ($script:TargetVersion -notmatch '^20[0-9]{2}$') {
        $script:LastError = "Vectorworks の版が正しくありません: '$($script:TargetVersion)'（例: 2026 / 2025）"
        return $false
    }
    if (-not $script:PluginsDir) {
        $script:PluginsDir = Join-Path $env:APPDATA "Nemetschek\Vectorworks\$($script:TargetVersion)\Plug-Ins"
    }
    return $true
}

# 引数を読む。**知らないオプションは読み飛ばす**（冒頭のコメント参照）。値らしき次の
# 引数も一緒に捨てる。
function Read-Option([string[]] $argv) {
    $opt = @{ Name = ''; From = ''; Zip = ''; Url = ''; Tag = ''; Help = $false }
    if (-not $argv) { return $opt }
    $i = 0
    while ($i -lt $argv.Count) {
        $a = [string] $argv[$i]
        $next = if ($i + 1 -lt $argv.Count) { [string] $argv[$i + 1] } else { '' }
        # switch -regex は**一致した節をすべて**実行するので、各節を break で閉じる
        # （閉じないと "-machine" が最後の "^-" にも一致して二重に走る）。
        switch -regex ($a) {
            '^-(?i:machine)$' { $script:Machine = $true; break }
            '^-(?i:name)$' { $opt.Name = $next; $i++; break }
            '^-(?i:pluginsdir)$' { $script:PluginsDir = $next; $i++; break }
            '^-(?i:vw)$' { $script:TargetVersion = $next; $i++; break }
            '^-(?i:from)$' { $opt.From = $next; $i++; break }
            '^-(?i:zip)$' { $opt.Zip = $next; $i++; break }
            '^-(?i:url)$' { $opt.Url = $next; $i++; break }
            '^-(?i:tag)$' { $opt.Tag = $next; $i++; break }
            '^-(?i:h|help|\?)$' { $opt.Help = $true; break }
            '^-' {
                # 知らないオプション。次が値らしければそれも捨てる。
                if ($next -and -not $next.StartsWith('-')) { $i++ }
                break
            }
            default { break } # 位置引数は使わない
        }
        $i++
    }
    return $opt
}

# ---------------------------------------------------------------------------
# 結末は **$script:ExitCode** で返す。戻り値（return）にすると、機械可読な行を出す
# Write-Output と同じ「出力ストリーム」に混ざり、呼び出し側が受け取る／取り込んでしまう
# という不具合になる（PowerShell の関数は return した値も出力の一部）。
function Invoke-Main([string[]] $argv) {
    $script:ExitCode = 0
    $opt = Read-Option $argv
    if ($opt.Help) { Show-Usage; return }

    $tmpPath = Join-Path ([System.IO.Path]::GetTempPath()) ('vwinst-' + [System.IO.Path]::GetRandomFileName())
    $tmp = New-Item -ItemType Directory -Force -Path $tmpPath
    $ok = $false
    $name = ''
    try {
        $src = if (Test-TargetVersion) { Resolve-Source $opt $tmp.FullName } else { $null }
        if ($src) {
            $name = Use-RenamedName $src.Dir $src.Name
            $ok = Install-Tree -work $src.Dir -name $name
        }
    }
    finally {
        try { Remove-Item -LiteralPath $tmp.FullName -Recurse -Force -ErrorAction SilentlyContinue } catch {}
    }

    if ($script:Machine) {
        # 機械可読な結末。**プラグインはこの行しか読まない**（src/UpdaterParse.h）。
        # 判断できない情報は行ごと出さない。
        if ($ok) {
            $shell = Get-InstalledShellId $name
            if ($shell) { Write-Output "installed-shell=$shell" }
            Write-Output 'ok'
        }
        else {
            $e = if ($script:LastError) { $script:LastError } else { 'インストールに失敗しました。' }
            Write-Output "error=$e"
        }
        # machine モードは常に 0 で終わる（結末は stdout の行が持つ）。
        return
    }

    if ($ok) {
        Write-Host "インストールしました: $(Get-PluginDir $script:PluginsDir $name)" -ForegroundColor Green
        Write-Host 'Vectorworks を起動してください（起動中なら再起動してください）。'
        return
    }
    $e = if ($script:LastError) { $script:LastError } else { 'インストールに失敗しました。' }
    Write-Host "エラー: $e" -ForegroundColor Red
    $script:ExitCode = 1
}

# 直接実行したときだけ走らせる（テストはドットソースして個々の関数を呼び出す。
# scripts/vw-update.ps1 の末尾と同じ作法）。
if ($MyInvocation.InvocationName -ne '.') {
    Invoke-Main $args
    exit $script:ExitCode
}

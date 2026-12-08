#!/usr/bin/env bash
#
# vw-install.sh — install ONE build of the min-nano-ifc-import Vectorworks plug-in
# into a Vectorworks Plug-Ins folder (macOS; 2026 by default, 2025 with --vw 2025).
#
# **このスクリプトは「配置の手順」そのもので、リリースと一緒に配られる。**
#
#   * 配布 zip の直下（`<name>.vwlibrary` の隣）に同梱される。
#   * リリースのアセットとしても単独で公開される。
#
# なぜ 2 か所かというと、**アップデートの経路と手動インストールの経路の両方で、常に
# 「そのビルドと同じ版の配置手順」が使われるようにする**ため。
#
#   1. 自動アップデート … 走るのは**インストール済みの（＝古い）** `vw-update.sh` で、
#      その中の配置ロジックは当然「古い構成」しか知らない。実際 M21 で本体
#      （`.vwpayload`）が増えたとき、古いアップデータはそれをコピーせず、利用者は zip を
#      手動でダウンロードして置き直す必要があった。そこで `vw-update.sh` は**ダウンロード
#      した zip の中のこのスクリプトへ配置を委ねる**——配置の知識が新しいビルドの側に
#      あるので、ファイル構成が変わっても利用者の手作業は要らない。
#   2. 手動インストール … リリースからこのファイルだけをダウンロードして実行すれば、その時点の
#      正しい構成で入る（隔離解除・アドホック署名込み）。
#
# したがって **ここに書いてよいのは「配置に関わること」だけ**で、UI もチャンネルの選択も
# 持たない（それは `vw-update.sh` の仕事）。
#
# 配置の規則はひとつ: **zip の直下にあるものを、そのまま置く。**
# ファイル名を列挙しない——列挙した瞬間に「増えたファイルを漏らす」という、いま
# 直している不具合がそのまま再発する。除くのはインストーラ自身（.sh / .ps1）と、
# unzip / macOS が残す残骸（__MACOSX / .DS_Store）だけ（install_tree）。
#
# 置き先は **`Plug-Ins` の直下ではなく、プラグインが自分で持つフォルダ**である:
#
#     <Plug-Ins>/min-nano-ifc-import/min-nano-ifc-import.vwlibrary
#     <Plug-Ins>/min-nano-ifc-import/min-nano-ifc-import.vwpayload
#     <Plug-Ins>/min-nano-ifc-import/vw-uninstall.sh  ほか
#
# こうしておくと**そのプラグインのものが 1 か所に閉じる**ので、取り除くのが「フォルダを
# 1 つ消す」で済む（`vw-uninstall.sh`）。Vectorworks が `Plug-Ins` のサブフォルダも
# 読みに行くことは実機で確認済み。
#
# 入れる前に、**いま入っている版を、その版自身のアンインストーラで取り除く**
# （下記 `remove_installed`）。取り除く側が「いま入っている版」の知識を持つのは、
# 置く側が「新しい版」の知識を持つのとちょうど対になっている。
#
# Usage:
#   ./vw-install.sh                          # 最新のリリース（stable）を入れる
#   ./vw-install.sh --tag dev-feature-x-12-abc1234  # そのプレリリースを入れる
#   ./vw-install.sh --vw 2025                # Vectorworks 2025 向けの最新のリリースを入れる
#   ./vw-install.sh --zip <file>             # 手元の zip から入れる
#   ./vw-install.sh --from <dir> --machine   # 展開済みから入れる（vw-update.sh 用）
#
# Options:
#   --name <plugin>      min-nano-ifc-import（以前の名前 min-nano_structure を渡されたら新しい名前で入れる。
#                        以前の開発版は min-nano_structureDev。既定はアーカイブか
#                        リリースのアセット名から判定する）
#   --plugins-dir <dir>  Plug-Ins（またはプラグインのフォルダそのもの）。既定は
#                        VW_PLUGINS_DIR、無ければ --vw の版のユーザフォルダ
#   --vw <version>       対象の Vectorworks の版（2026 / 2025。既定は VW_TARGET_VERSION、
#                        無ければ 2026）。リリースからどの版向けのアセットを取るかと、
#                        --plugins-dir の既定を決める（--zip / --url / --from では
#                        インストール先の既定だけに効く）
#   --from <dir>         展開済みのディレクトリから入れる（ダウンロードしない）
#   --zip <file>         手元の zip から入れる
#   --url <url>          この zip をダウンロードして入れる
#   --tag <tag>          このリリース（既定は最新のリリース）からダウンロードして入れる
#   --machine            機械可読な出力にする（installed-shell= / ok / error=）。
#                        プラグイン側の `vw-update.sh do-install` が使う
#   -h | --help          使い方
#
# **知らないオプションはエラーにせず読み飛ばす。** 新しい `vw-update.sh` が古いリリースの zip に
# 入ったこのスクリプトを呼ぶ、という向きが起こりうるので、増えた引数で失敗しないように
# しておく（逆向き——古い呼び出し側と新しいインストーラ——は既定値が吸収する）。
#
# Requirements: macOS only. Uses tools that ship with macOS (curl, plutil, unzip,
# codesign, xattr) — no Homebrew, no `gh`, and because the repository is public,
# no authentication.
#
# Overridable via environment:
#   VW_REPO            owner/repo             (default below)
#   VW_TARGET_VERSION  Vectorworks の版        (default: 2026。--vw が優先する)
#   VW_PLUGINS_DIR     Vectorworks Plug-Ins   (default: user folder for that version)
#
set -euo pipefail

VW_REPO="${VW_REPO:-min-nano/vectorworks-plugin-import-ifc-homeskz}"
VW_API="https://api.github.com/repos/${VW_REPO}"

# 殻の入れ物の拡張子。zip の取り違えを検出するのと、アーカイブからプラグイン名を読み取るのに
# 使う（macOS のプラグインは常にこのバンドルとして配られる）。
VW_SHELL_EXT=".vwlibrary"
# 配布 zip のアセット名の末尾。リリースから取得するときの手掛かりで、**プラグイン名が変わっても
# 機能する**ようにアセット名そのものではなく末尾で照合する。版の印を持たない版
# （VW_UNTAGGED_VERSION）のアセットの末尾である。
VW_ZIP_SUFFIX="${VW_SHELL_EXT}.zip"
# **アセットの名前に版の印を持たない版。** それ以外の版のアセットは
# `<name>.vwlibrary-vw<版>.zip`——末尾が VW_ZIP_SUFFIX にならない形——で並ぶ（理由は
# scripts/vw-update.sh の versioned_zip_suffix。選び方の規則も同じ）。
VW_UNTAGGED_VERSION="2026"
# インストール先へ一緒に置くアンインストーラ。**これはインストール先へ置く**——次の
# アップデートで「いま入っている版を、その版自身の知識で取り除く」ために要る
# （下記 remove_installed、および scripts/vw-uninstall.sh の冒頭）。
VW_UNINSTALLER="vw-uninstall.sh"
# **以前の名前**（M23〜M46 の `min-nano_structure`）。M47 で `min-nano-ifc-import` へ改名した。
# インストール済みの（＝古い）殻とアップデータは以前の名前しか知らないので、
#
#   * `--name` に以前の名前を、`--plugins-dir` に以前の名前のフォルダそのものを渡してくる。
#   * 以前の名前のフォルダは、新しい名前のフォルダとは別に残る。
#
# そこで、渡された名前の殻がアーカイブに無く、それが以前の名前なら**アーカイブの名前で入れ**
# （adopt_renamed）、入れる前に**以前の名前のフォルダを、その版自身のアンインストーラで取り除く**
# （remove_legacy）。両方が残ると、同じ UUID・ユニバーサル名を持つ殻が 2 つ読み込まれる。
# 空白区切り。
VW_LEGACY_NAMES="min-nano_structure"

MACHINE=0
OPT_NAME=""
OPT_FROM=""
OPT_ZIP=""
OPT_URL=""
OPT_TAG=""
# 対象の版（--vw。既定は VW_TARGET_VERSION、無ければ版の印を持たない版）。環境変数は
# 4 桁の数字のときだけ使う——アップデータから呼ばれるとき（--from）はプラグインが渡した
# 値を受け継ぐので、読めない値で配置まで失敗させない。--vw で渡された値は main が検証する。
case "${VW_TARGET_VERSION:-}" in
	20[0-9][0-9]) TARGET_VERSION="$VW_TARGET_VERSION" ;;
	*) TARGET_VERSION="$VW_UNTAGGED_VERSION" ;;
esac
# インストール先。空なら main が TARGET_VERSION のユーザフォルダで埋める（--vw を読んだ
# あとでなければ既定を決められない）。
PLUGINS_DIR="${VW_PLUGINS_DIR:-}"

# 作業用の一時ディレクトリ（main が作って exit で消す）。
TMP_ROOT=""

# 失敗の理由。machine モードでは "error=<理由>" として出し、人が実行したときは stderr へ
# 出して終了コードで知らせる。
LAST_ERROR=""

fail() { # message -> always 1
	LAST_ERROR="$1"
	return 1
}

# say: 人が実行したときだけ進捗を出す（machine モードは機械可読な行しか出さない）。
say() {
	[ "$MACHINE" -eq 1 ] || printf '%s\n' "$1"
}

usage() {
	cat <<'USAGE'
vw-install.sh — min-nano-ifc-import を Vectorworks の Plug-Ins へ入れる（macOS）

  ./vw-install.sh                       最新のリリース（stable）を入れる
  ./vw-install.sh --tag dev-feature-x-12-abc1234   そのプレリリースを入れる
  ./vw-install.sh --zip <file>          手元の zip から入れる
  ./vw-install.sh --vw 2025             Vectorworks 2025 向けの最新のリリースを入れる

  --name <plugin>      min-nano-ifc-import（以前の開発版は min-nano_structureDev。既定は自動判定）
  --vw <version>       対象の Vectorworks の版（2026 / 2025。既定: 2026）
  --plugins-dir <dir>  インストール先（既定: --vw の版のユーザフォルダ）
  --from <dir>         展開済みのディレクトリから入れる
  --zip <file>         手元の zip から入れる
  --url <url>          この zip を落として入れる
  --tag <tag>          このリリースから落として入れる（既定: 最新のリリース）
  --machine            機械可読な出力（installed-shell= / ok / error=）
USAGE
}

# ---------------------------------------------------------------------------
# GitHub REST helpers. **`vw-update.sh` と似たものがコピーされているのは意図的**で、この
# ファイルは**単独で配られて単独で走る**（リリースからダウンロードした 1 ファイルだけが
# 手元にある）から、他のスクリプトを source できない。コピーは簡略版で、トークン
# （vw-token.sh）も失敗理由の組み立ても持たない（API を呼び出すのは手動でリリースから
# 入れるときだけ）。
# ---------------------------------------------------------------------------
api_get() { # api-subpath -> path to a temp file holding the JSON, or fail
	local f
	f="$(mktemp)"
	if curl -fsSL --max-time 20 --retry 2 -H "Accept: application/vnd.github+json" \
		"${VW_API}/$1" -o "$f"; then
		printf '%s' "$f"
	else
		rm -f "$f"
		return 1
	fi
}

jval() { # json-file, keypath -> raw scalar value (empty if missing)
	plutil -extract "$2" raw -o - "$1" 2>/dev/null || true
}

# zip_suffixes: TARGET_VERSION 向けの配布 zip の末尾を、優先する順に 1 行ずつ出す。
# 自分の版の印を持つもの、次に（自分が版の印を持たない版のときだけ）印の無いもの。
# **ほかの版は印の無いもの（＝2026 用）へ進まない**——進むと、その版向けのアセットが無い
# リリースで別の版のビルドを入れてしまう（scripts/vw-update.sh の plugin_zip_url と同じ規則）。
zip_suffixes() {
	printf '%s\n' "${VW_SHELL_EXT}-vw${TARGET_VERSION}.zip"
	if [ "$TARGET_VERSION" = "$VW_UNTAGGED_VERSION" ]; then
		printf '%s\n' "$VW_ZIP_SUFFIX"
	fi
}

# release_zip_with: 末尾 1 つについて配布 zip を選び、"<url><TAB><plugin-name>" を返す。
# `want` が与えられていればその名前で厳密に、そうでなければ**その末尾のアセット**を選ぶ。
# 後者があるおかげで、アセット名（プラグイン名）が将来変わってもこのスクリプトはそのまま
# 追随できる。
release_zip_with() { # json-file, wanted-name (may be empty), suffix
	local f="$1" want="$2" sfx="$3" j=0 nm url
	while [ "$j" -lt 30 ]; do
		nm="$(jval "$f" "assets.${j}.name")"
		[ -n "$nm" ] || break
		if [ -n "$want" ]; then
			if [ "$nm" = "${want}${sfx}" ]; then
				url="$(jval "$f" "assets.${j}.browser_download_url")"
				printf '%s\t%s' "$url" "$want"
				return 0
			fi
		else
			case "$nm" in
				*"${sfx}")
					url="$(jval "$f" "assets.${j}.browser_download_url")"
					printf '%s\t%s' "$url" "${nm%"${sfx}"}"
					return 0
					;;
			esac
		fi
		j=$((j + 1))
	done
	return 1
}

# release_zip: リリースの JSON から TARGET_VERSION 向けの配布 zip を 1 つ選び、
# "<url><TAB><plugin-name>" を返す（zip_suffixes の順に試す）。
release_zip() { # json-file, wanted-name (may be empty) -> "url<TAB>plugin-name"
	local sfx
	while IFS= read -r sfx; do
		release_zip_with "$1" "$2" "$sfx" && return 0
	done < <(zip_suffixes)
	return 1
}

download() { # url, out-file
	curl -fL --retry 3 --max-time 300 "$1" -o "$2"
}

# ---------------------------------------------------------------------------
# 配置。**このスクリプトの中心部分で、ここだけが「プラグインがどんなファイルでできているか」を
# 知っている。**
# ---------------------------------------------------------------------------

# place_entry: 1 つ置く。書き込みは必ず「別名へ書いてから差し替える」——走っている
# Vectorworks が途中まで書かれたファイルを読み込まないようにするため（殻は起動時にしか
# 読まないが、本体 <name>.vwpayload は動作中に再読み込みされる。src/PayloadSession.cpp）。
place_entry() { # src, dst -> 0 on success
	local src="$1" dst="$2"

	# Gatekeeper: 隔離フラグを除去し、アドホック署名を付け直す。unzip した直後のバイナリは
	# Apple Silicon では署名が無いと読み込めない。署名できない中身（テキストなど）で
	# 失敗しても構わないのでエラーを無視する。
	xattr -dr com.apple.quarantine "$src" 2>/dev/null || true
	if [ -d "$src" ]; then
		codesign --force --deep --sign - "$src" >/dev/null 2>&1 || true
	else
		codesign --force --sign - "$src" >/dev/null 2>&1 || true
	fi

	rm -rf "$dst.new"
	if ! cp -R "$src" "$dst.new"; then
		fail "インストール先へのコピーに失敗しました（$(basename "$dst")）。"
		return 1
	fi
	if [ -d "$src" ]; then
		# ディレクトリは上書き rename ができないので、いったん削除してから入れ替える。
		rm -rf "$dst"
		if ! mv "$dst.new" "$dst"; then
			fail "インストール先への差し替えに失敗しました（$(basename "$dst")）。"
			return 1
		fi
	else
		# ファイルは 1 回の rename で差し替わる（＝途中の状態が見えない）。
		if ! mv -f "$dst.new" "$dst"; then
			fail "インストール先への差し替えに失敗しました（$(basename "$dst")）。"
			return 1
		fi
	fi
	return 0
}

# plugin_dir: 実際に置くフォルダ。**プラグインは自分のフォルダを 1 つ持つ**
# （`<Plug-Ins>/<name>/`。冒頭のコメント参照）。
#
# **渡された先が既にそのフォルダなら追加しない。** 自動アップデートのとき、プラグインは
# 「いま自分が読み込まれたフォルダ」を渡してくる——サブフォルダ化のあとはそれ自身が
# `<Plug-Ins>/<name>` なので、無条件に追加すると更新のたびに `<name>/<name>/…` と際限なく
# 深くなる。`vw-uninstall.sh` の同名関数と**同じ規則**でなければならない（片方だけ
# 変えると、入れた場所と消す場所が食い違う）。
plugin_dir() { # plugins-dir, name -> the plug-in's own folder
	local root="$1" name="$2"
	if [ "$(basename "$root")" = "$name" ]; then
		printf '%s' "$root"
	else
		printf '%s' "$root/$name"
	fi
}

# remove_installed: **いま入っている版を、その版自身が置いていったアンインストーラで
# 取り除く。** 置く側が「新しい版」の知識を持つのと対で、取り除く側は「いま入っている
# 版」の知識を持つ（scripts/vw-uninstall.sh の冒頭）。
#
# 見つからなければ何もしない（初回インストール、あるいはこの仕組みより前の版）。
# 失敗しても**続行する**——このあとどのみち上書きするので、取り除けなかったことを
# 理由にインストールごと失敗させるのは得策ではない。
#
# **一時ディレクトリへコピーしてから走らせる。** アンインストーラは自分が消すフォルダの中に
# あるので、その場で走らせると「実行中のスクリプトを消す」ことになる。
#
# （なお、走っている `vw-update.sh` は殻のバンドルの中にあるので、これも一緒に消える。
# POSIX では開いたままの fd から読み続けられるので最後まで実行できる——M21 以来、殻の入れ替えで
# 同じことが起きていて実機で問題は出ていない。）
remove_installed() { # dest-dir, name
	local dest="$1" name="$2"
	local src="$dest/$VW_UNINSTALLER"
	[ -f "$src" ] || return 0

	# コピー先は**この関数が自分で作る**。main の一時ディレクトリを前提にすると、直接
	# 呼ばれたとき（テスト、あるいは将来の呼び出し）に空文字を受け取って `/` へ書きに行く
	# ——root なら成功してしまい、テストが「通ったのに何もしていない」状態になる（実際に
	# それで CI と手元の結果が食い違った）。
	local tmp
	tmp="$(mktemp -d)" || return 0
	local copy="$tmp/$VW_UNINSTALLER"
	if cp "$src" "$copy" 2>/dev/null; then
		say "いま入っている版を取り除きます…"
		/bin/bash "$copy" --machine --name "$name" --plugins-dir "$dest" >/dev/null 2>&1 || true
	fi
	rm -rf "$tmp"
	return 0
}

# install_tree: 展開済みディレクトリの直下にあるものを、そのままプラグインのフォルダへ
# 置く。**列挙しない**のが要点（冒頭のコメント参照）。
install_tree() { # work-dir, plugin-name -> 0 on success
	local work="$1" name="$2"

	# 取り違えた zip をそのまま配置しないための最低限の確認。殻はどのビルドにも必ず入って
	# いる（これが無ければそもそもプラグインではない）。**取り除くより先に確かめる**
	# ——ここで検出できなかったら、消しただけで入れられない状態になる。
	if [ ! -d "$work/${name}${VW_SHELL_EXT}" ]; then
		fail "${name}${VW_SHELL_EXT} がアーカイブ内に見つかりません。"
		return 1
	fi

	local dest
	dest="$(plugin_dir "$PLUGINS_DIR" "$name")"

	# 改名の前の版が残っていれば先に取り除く（remove_legacy）。
	remove_legacy "$name" || return 1

	# 入れる前に前の版を取り除く（上記）。
	remove_installed "$dest" "$name"

	if ! mkdir -p "$dest"; then
		fail "インストール先を作成できませんでした: $dest"
		return 1
	fi

	local entry base
	for entry in "$work"/*; do
		[ -e "$entry" ] || continue
		base="$(basename "$entry")"
		case "$base" in
			# インストーラ自身は置かない（プラグインの一部ではない）。**アンインストーラは
			# 置く**——次のアップデートがこれを使う（remove_installed）。
			vw-install.sh | vw-install.ps1) continue ;;
			# unzip / macOS が残す残骸。
			__MACOSX | .DS_Store) continue ;;
		esac
		place_entry "$entry" "$dest/$base" || return 1
		say "  置きました: $base"
	done
	return 0
}

# is_legacy_name: 以前の名前か（VW_LEGACY_NAMES）。
is_legacy_name() { # name -> 0 if legacy
	local n
	for n in $VW_LEGACY_NAMES; do
		[ "$n" = "$1" ] && return 0
	done
	return 1
}

# adopt_renamed: 改名の前の殻とアップデータから呼ばれたときに、入れる名前と置き先を新しい
# 名前へ直す（VW_LEGACY_NAMES の注記）。結果は PREPARED_NAME と PLUGINS_DIR へ書き戻す。
#
#   * 名前 … 渡された名前の殻がアーカイブに無く、それが以前の名前なら、アーカイブにある
#     殻の名前を使う。以前の名前でなければ何もしない（取り違えた zip は install_tree が
#     従来どおり検出する）。
#   * 置き先 … `--plugins-dir` が以前の名前のフォルダそのもの（古い殻は自分の読み込まれた
#     フォルダを渡す）なら、その親（`Plug-Ins`）にする。そのままでは新しい版が以前の名前の
#     フォルダの中へ入る。
adopt_renamed() { # work-dir
	local work="$1" guessed
	if [ ! -d "$work/${PREPARED_NAME}${VW_SHELL_EXT}" ] && is_legacy_name "$PREPARED_NAME"; then
		guessed="$(guess_name "$work")"
		if [ -n "$guessed" ] && ! is_legacy_name "$guessed"; then
			say "${PREPARED_NAME} は ${guessed} へ改名しました。${guessed} として入れます。"
			PREPARED_NAME="$guessed"
		fi
	fi
	local leaf
	leaf="$(basename "$PLUGINS_DIR")"
	if [ "$leaf" != "$PREPARED_NAME" ] && is_legacy_name "$leaf"; then
		PLUGINS_DIR="$(dirname "$PLUGINS_DIR")"
	fi
}

# remove_legacy: 以前の名前のフォルダを、**その版自身のアンインストーラで**取り除く
# （remove_installed と同じ道。削除の安全弁はアンインストーラが持つ）。取り除けずに殻が
# 残ったら失敗にする——新しい版を入れると同じ拡張が 2 つ読み込まれるため、以前の版を
# 動くまま残すほうがよい。
remove_legacy() { # new-name -> 0 on success
	local name="$1" root legacy dir
	root="$PLUGINS_DIR"
	[ "$(basename "$root")" != "$name" ] || root="$(dirname "$root")"
	for legacy in $VW_LEGACY_NAMES; do
		[ "$legacy" != "$name" ] || continue
		dir="$root/$legacy"
		[ -d "$dir" ] || continue
		say "以前の名前（${legacy}）の版を取り除きます…"
		remove_installed "$dir" "$legacy"
		if [ -e "$dir/${legacy}${VW_SHELL_EXT}" ]; then
			fail "以前の名前の版（$dir）を取り除けませんでした。"
			return 1
		fi
		# 空になっていればフォルダも片付ける（中身があれば rmdir は何も消さない）。
		rmdir "$dir" 2>/dev/null || true
	done
	return 0
}

# installed_shell_id: いま置いた殻の ID（Info.plist の VWShellId）。**「アップデートに
# Vectorworks の再起動が要るか」を決める鍵**で、プラグインは自分にコンパイルされた
# VW_SHELL_ID と突き合わせる——一致するなら本体（.vwpayload）を再読み込みするだけで反映される
# （src/PayloadAbi.h / src/UpdaterParse.h）。読めなければ空＝プラグインは安全側
# （再起動が要る）へ倒す。
installed_shell_id() { # plugin-name -> id or ""
	local plist
	plist="$(plugin_dir "$PLUGINS_DIR" "$1")/$1${VW_SHELL_EXT}/Contents/Info.plist"
	if [ -f "$plist" ]; then
		/usr/libexec/PlistBuddy -c "Print :VWShellId" "$plist" 2>/dev/null || echo ""
	else
		echo ""
	fi
}

# ---------------------------------------------------------------------------
# 取得する → 展開する。
# ---------------------------------------------------------------------------

# guess_name: 展開済みディレクトリから殻を探し、その名前をプラグイン名として返す。
# `--name` が無いとき（手動インストール）に使う。
guess_name() { # dir -> plugin-name or ""
	local entry base
	for entry in "$1"/*"${VW_SHELL_EXT}"; do
		[ -e "$entry" ] || continue
		base="$(basename "$entry")"
		printf '%s' "${base%"${VW_SHELL_EXT}"}"
		return 0
	done
	printf ''
}

# prepare_source: 引数に応じて「展開済みディレクトリ」と「プラグイン名」を用意する。
# 結果は PREPARED_DIR / PREPARED_NAME へ入れて返す（bash の戻り値は 1 つしかない）。
PREPARED_DIR=""
PREPARED_NAME=""

prepare_source() { # -> 0 on success
	PREPARED_DIR=""
	PREPARED_NAME="$OPT_NAME"

	# 1) 展開済みを渡された（アップデータからの呼び出し）。
	if [ -n "$OPT_FROM" ]; then
		if [ ! -d "$OPT_FROM" ]; then
			fail "指定されたディレクトリがありません: $OPT_FROM"
			return 1
		fi
		PREPARED_DIR="$OPT_FROM"
		[ -n "$PREPARED_NAME" ] || PREPARED_NAME="$(guess_name "$OPT_FROM")"
		if [ -z "$PREPARED_NAME" ]; then
			fail "アーカイブ内にプラグインが見つかりません。"
			return 1
		fi
		return 0
	fi

	# 2) zip / URL / リリースのいずれかから zip を得る。
	local zip="$OPT_ZIP"
	if [ -z "$zip" ]; then
		local url="$OPT_URL"
		if [ -z "$url" ]; then
			# タグを指定しなければ最新のリリース（main の最新のビルド。GitHub の latest）。
			local tag="${OPT_TAG:-latest}" path="releases/latest"
			[ -z "$OPT_TAG" ] || path="releases/tags/$OPT_TAG"
			local f
			if ! f="$(api_get "$path")"; then
				fail "リリース '$tag' を取得できませんでした。"
				return 1
			fi
			local found
			found="$(release_zip "$f" "$OPT_NAME" || true)"
			rm -f "$f"
			if [ -z "$found" ]; then
				fail "リリース '$tag' に Vectorworks ${TARGET_VERSION} 向けの配布 zip が見つかりません。"
				return 1
			fi
			url="${found%%$'\t'*}"
			[ -n "$PREPARED_NAME" ] || PREPARED_NAME="${found#*$'\t'}"
			say "リリース '$tag' から ${PREPARED_NAME} を取得します。"
		fi
		zip="$TMP_ROOT/download.zip"
		if ! download "$url" "$zip"; then
			fail "ダウンロードに失敗しました。"
			return 1
		fi
	fi

	local work="$TMP_ROOT/unpacked"
	mkdir -p "$work"
	if ! unzip -q "$zip" -d "$work" >/dev/null 2>&1; then
		fail "アーカイブの展開に失敗しました。"
		return 1
	fi
	PREPARED_DIR="$work"
	[ -n "$PREPARED_NAME" ] || PREPARED_NAME="$(guess_name "$work")"
	if [ -z "$PREPARED_NAME" ]; then
		fail "アーカイブ内にプラグインが見つかりません。"
		return 1
	fi
	return 0
}

# check_target_version: 対象の版を確かめ、インストール先の既定を埋める。版は
# アセット名とパスに埋め込むので、4 桁の数字以外は通さない。
check_target_version() { # -> 0 on success
	case "$TARGET_VERSION" in
		20[0-9][0-9]) ;;
		*)
			fail "Vectorworks の版が正しくありません: '$TARGET_VERSION'（例: 2026 / 2025）"
			return 1
			;;
	esac
	if [ -z "$PLUGINS_DIR" ]; then
		PLUGINS_DIR="$HOME/Library/Application Support/Vectorworks/${TARGET_VERSION}/Plug-Ins"
	fi
	return 0
}

# parse_args: 引数を読む。**知らないオプションは読み飛ばす**（冒頭のコメント参照）。
parse_args() {
	while [ "$#" -gt 0 ]; do
		case "$1" in
			--machine) MACHINE=1 ;;
			--name)
				OPT_NAME="${2:-}"
				shift
				;;
			--plugins-dir)
				PLUGINS_DIR="${2:-}"
				shift
				;;
			--vw)
				TARGET_VERSION="${2:-}"
				shift
				;;
			--from)
				OPT_FROM="${2:-}"
				shift
				;;
			--zip)
				OPT_ZIP="${2:-}"
				shift
				;;
			--url)
				OPT_URL="${2:-}"
				shift
				;;
			--tag)
				OPT_TAG="${2:-}"
				shift
				;;
			-h | --help)
				usage
				return 2 # 「使い方を出したので何もしない」の合図
				;;
			--*)
				# 知らないオプション。値らしき次の引数も一緒に捨てる。
				case "${2:-}" in
					'' | --*) : ;;
					*) shift ;;
				esac
				;;
			*) : ;; # 位置引数は使わない
		esac
		shift
	done
	return 0
}

# ---------------------------------------------------------------------------
main() {
	local parsed=0
	parse_args "$@" || parsed=$?
	[ "$parsed" -eq 2 ] && return 0

	TMP_ROOT="$(mktemp -d)"
	# shellcheck disable=SC2064  # 展開はいま行う（trap の実行時ではなく）。
	trap "rm -rf '$TMP_ROOT'" EXIT

	local ok=1
	if check_target_version && prepare_source && adopt_renamed "$PREPARED_DIR" &&
		install_tree "$PREPARED_DIR" "$PREPARED_NAME"; then
		ok=0
	fi

	if [ "$MACHINE" -eq 1 ]; then
		# 機械可読な結末。**プラグインはこの行しか読まない**（src/UpdaterParse.h）。
		# 判断できない情報は行ごと出さない。
		if [ "$ok" -eq 0 ]; then
			local shell_id
			shell_id="$(installed_shell_id "$PREPARED_NAME")"
			[ -n "$shell_id" ] && echo "installed-shell=$shell_id"
			echo "ok"
		else
			echo "error=${LAST_ERROR:-インストールに失敗しました。}"
		fi
		# machine モードは常に 0 で終わる（結末は stdout の行が持つ）。
		return 0
	fi

	if [ "$ok" -eq 0 ]; then
		printf '%s\n' "インストールしました: $(plugin_dir "$PLUGINS_DIR" "$PREPARED_NAME")"
		printf '%s\n' "Vectorworks を起動してください（起動中なら再起動してください）。"
		return 0
	fi
	printf 'error: %s\n' "${LAST_ERROR:-インストールに失敗しました。}" >&2
	return 1
}

# 直接実行したときだけ main を走らせる（テストは source して個々の関数を呼び出す。
# scripts/vw-update.sh の末尾と同じ作法）。
if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
	main "$@"
fi

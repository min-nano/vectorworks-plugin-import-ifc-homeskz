#!/bin/sh
# PR のプレリリースのタグ（dev-<slug>-<PR 番号>-<短い sha>）を作る
# （docs/development/auto-update/channels.md「リリースとタグ」。command-line-interface の
# scripts/dev-tag.sh と同じ規則）。タグは付け直さないので、push のたびに短い sha で変わる。
# slug は読みやすさのための飾りで、/:@ と空白を - に置き換え、英数字・-・_・. 以外を取り除き、
# 続く . を 1 つにまとめ（.. は git の ref 名に使えない）、先頭から 40 文字で切って末尾の -・_・.
# を取り除いたもの。別のブランチが同じ slug になりうる（claude/foo と claude-foo、日本語だけの
# 名前）ので、一意にするのは PR 番号と sha。slug が空なら dev-<PR 番号>-<短い sha>。
# タグを作るのはこのスクリプトだけで、build.yml の release が使う（cleanup-dev-release.yml と
# プラグインの同梱スクリプト（vw-update.*）は、末尾の -<PR 番号>-<短い sha> で見分ける）。
#
#   scripts/dev-tag.sh <branch> <PR 番号> <短い sha>
set -eu

usage="usage: dev-tag.sh <branch> <pr-number> <short-sha>"
branch="${1?$usage}"
pr="${2:?$usage}"
sha="${3:?$usage}"
case "$pr" in
*[!0-9]*)
	echo "dev-tag.sh: the PR number $pr is not a number" >&2
	exit 1
	;;
esac
# 短い sha は小文字の 16 進 7 桁（見分ける側が同じ形で照合する）。
case "$sha" in
[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]) ;;
*)
	echo "dev-tag.sh: the short sha $sha is not 7 lowercase hex digits" >&2
	exit 1
	;;
esac
slug="$(printf '%s' "$branch" | tr '/:@ ' '----' | tr -cd 'A-Za-z0-9._-' | tr -s . | cut -c1-40 | sed 's/[-_.]*$//')"
if [ -z "$slug" ]; then
	printf 'dev-%s-%s\n' "$pr" "$sha"
else
	printf 'dev-%s-%s-%s\n' "$slug" "$pr" "$sha"
fi

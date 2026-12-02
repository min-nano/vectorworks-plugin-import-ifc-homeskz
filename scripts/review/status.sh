#!/usr/bin/env bash
# PR の自動レビュー（docs/development/ci/pr-review.md）の判定の状況を取得する。
#
# review.yml の review ジョブがレビューの前に、verdict ジョブが判定を出す前に使用する。判定
# （Approve / Request changes）があれば、PR 全体ではなく、その判定の head（verdict_sha）からの差分を
# 再レビューする。head が変化していなければ何もしない（再オープンなど）。
#
# 「判定済み」の標識は、ワークフローが出す判定のレビュー（VERDICT_AUTHOR。既定は
# github-actions[bot]）の本文の MARKER である。MARKER を含む判定は全ての処理が終了した後にのみ出される
# （レビューが終了しなかった場合と、Approve を取り下げる場合の Request changes には MARKER を含めない）。
# 人が最新の判定を却下（dismiss）した場合は、判定済みとみなさない（再度のレビューを求めて却下したもので
# あるため。PR 全体をレビューする）。
#
# 環境変数: GH_TOKEN・PR（必須）
#
# 結果は GITHUB_OUTPUT に次のものとして渡す。
#
#   state          open / draft / closed
#   verdict        true / false（MARKER を含む判定があるか）
#   verdict_sha    最後の判定を出した時点の PR の head（再レビューの起点）
#   verdict_state  最後の判定の状態（APPROVED・CHANGES_REQUESTED）
#   latest_state   VERDICT_AUTHOR の有効な判定の状態（MARKER の有無を問わない。APPROVED・
#                  CHANGES_REQUESTED。インラインコメントが作成する COMMENTED は判定ではないため除き、
#                  最新の判定が却下（DISMISSED）されていれば空とする）
set -euo pipefail

: "${PR:?PR (the pull request number) is required}"
repo="${GITHUB_REPOSITORY:?}"
verdict_author="${VERDICT_AUTHOR:-github-actions[bot]}"
marker="${MARKER:-<!-- claude-review-verdict -->}"

reviews="$(gh api --paginate "repos/$repo/pulls/$PR/reviews?per_page=100" | jq -s '[add[]]')"

# 一覧は古い順に返されるため、最後のものが最新の判定である。
# 最新の標識の付いた判定が却下されていれば、判定は無いものとする（再度のレビューを求めて却下したもので
# あるため。それより前の判定に戻ると、却下した判定を出し直すことがある）。
# 最新の判定（標識の有無を問わない）が却下されている場合も同様とする（取り下げの Request changes を却下
# した場合に、それより前の Approve を出し直さないため）。
verdict_review="$(jq -c --arg user "$verdict_author" --arg marker "$marker" \
	'([.[] | select(.user.login == $user and .state != "COMMENTED")] | last | .state) as $latest
	| [.[] | select(.user.login == $user and ((.body // "") | contains($marker)))]
	| last // {} | if .state == "DISMISSED" or $latest == "DISMISSED" then {} else . end' <<<"$reviews")"
verdict_sha="$(jq -r '.commit_id // ""' <<<"$verdict_review")"
verdict_state="$(jq -r '.state // ""' <<<"$verdict_review")"
# 最新の判定が却下されていれば、有効な判定は無い（それより前の判定は有効とならない）。
latest_state="$(jq -r --arg user "$verdict_author" \
	'[.[] | select(.user.login == $user and .state != "COMMENTED")]
	| last | .state // "" | if . == "DISMISSED" then "" else . end' <<<"$reviews")"

state="$(gh api "repos/$repo/pulls/$PR" \
	--jq 'if .state != "open" then "closed" elif .draft then "draft" else "open" end')"

verdict=false
[ -n "$verdict_sha" ] && verdict=true

echo "PR #$PR: state=$state verdict=$verdict${verdict_sha:+ ($verdict_sha)} latest=${latest_state:-none}"
if [ -n "${GITHUB_OUTPUT:-}" ]; then
	{
		echo "state=$state"
		echo "verdict=$verdict"
		echo "verdict_sha=$verdict_sha"
		echo "verdict_state=$verdict_state"
		echo "latest_state=$latest_state"
	} >>"$GITHUB_OUTPUT"
fi

#!/usr/bin/env bash
# 自動レビュー（docs/development/ci/pr-review.md）の結果を PR に投稿し、判定（Approve / Request
# changes）を出す。
#
# review.yml の verdict ジョブが、review ジョブの終了後に使用する。review ジョブ（Claude）は PR に
# 書き込まず、コメントを RESULTS_FILE に集めるのみである（scripts/review/review.py）。書き込みの権限は
# このジョブのみが持つ。
#
# 判定は必ず出す（レビュー準備完了ではない PR には出さない）:
#
#   MODE が none（レビューしなかった）
#     CHECKS が failed             以前の判定が Approve であれば、標識の無い Request changes で取り下げる
#                                  （確認していない commit に Approve を残さない）
#     それ以外（moved・判定済み）  何もしない
#   MODE が review・rereview（実行の間に下書きへ戻された・閉じられた PR には何も出さない。下書きの
#   Approve の取り下げは review-draft.yml）
#     最後まで終了しなかった（REVIEW_RESULT が success でない・RESULTS_FILE が無い・ok が false・
#     コメントが 1 つも無い）      → Request changes（標識なし）・失敗とする
#     インラインコメント（指摘）あり → Request changes
#     全てのまとめが指摘なし（issues_found が false） → Approve
#     指摘ありのまとめがある     → Request changes（まとめを確認してもらう）
#   MODE が resubmit（判定済みの head の判定が、後の Request changes〈標識なし〉に置き換えられた）
#                                  VERDICT_STATE（記録された判定）を、標識を付けて出し直す
#   MODE が draft（下書きに戻された・下書きの PR に push された） 以前の判定が Approve であれば取り下げる
#   MODE が空（review ジョブが判断の前に失敗した） 以前の Approve を取り下げ、失敗とする
#
# 集めたコメントは、判定の前に全て投稿する（終了しなかった場合も、集めた分は投稿する）。各コメントには
# 実行の ID・review ジョブの試行の番号（REVIEW_ATTEMPT）・コメントの番号の標識（claude-review-item）を
# 付け、既に投稿したものは投稿しない（このジョブのみを再実行した場合に重複させないため。全てのジョブを
# 再実行した場合は試行の番号が異なり、新しいレビューのコメントを全て投稿する）。
#
# インラインコメントを付与できなかった場合（行が差分に含まれないなど）は、ファイルと行を示して PR への
# コメントとして投稿する（指摘を失わないため）。それと、インラインコメントの無い実行の指摘ありのまとめ
# （issues_found が true）には FINDING_TAG を付ける（次の再レビューが前回の指摘として確認する。review.py
# の previous_findings。インラインコメントのある実行のまとめは、それらの指摘の要約であるため付けない）。
# RESULTS_FILE が JSON として読み取れない場合（書き込みの途中で停止した場合など）は、無い場合と同様に扱う。
#
# 本文の標識 MARKER（status.sh）が「判定まで終了した」ことを示す。終了しなかった場合と取り下げの
# Request changes には標識を付けない（付けると次の実行が「この head まで確認した」とみなし、確認して
# いない変更を省略する）。判定はレビューした commit（HEAD_SHA）に付与する。
#
# 環境変数: GH_TOKEN・PR・HEAD_SHA・MODE・CHECKS・REVIEW_RESULT・REVIEW_ATTEMPT・RESULTS_FILE・STATE・
# LATEST_STATE
# （STATE・LATEST_STATE は status.sh の state・latest_state）
set -euo pipefail

: "${PR:?}" "${HEAD_SHA:?}"
repo="${GITHUB_REPOSITORY:?}"
marker="${MARKER:-<!-- claude-review-verdict -->}"
# コメントと判定を出すアカウント（status.sh の VERDICT_AUTHOR・submit.sh の REVIEWER と同じ）。
bot="${VERDICT_AUTHOR:-github-actions[bot]}"
finding_tag='<!-- claude-review-finding -->'
# インラインコメントにできなかった指摘（1 つの指摘）の標識（review.py の FALLBACK_TAG）。
fallback_tag='<!-- claude-review-fallback -->'
mode="${MODE:-}"
# PR に投稿する文言は日本語とする（利用者が読むため。ログの文言は英語）。
kind=review
[ "$mode" = rereview ] && kind=re-review
kind_ja=レビュー
[ "$mode" = rereview ] && kind_ja=再レビュー

# 判定まで決定して終了したか（GITHUB_OUTPUT の decided）。予期しない失敗（GitHub の API の失敗による
# set -e での停止など）では false のまま終了し、ワークフローの後の段が標識の無い Request changes を出す
# （以前の Approve を残したまま判定の無い状態としない）。意図して終了する箇所は finish を用いる。
decided=false
trap '[ -z "${GITHUB_OUTPUT:-}" ] || echo "decided=$decided" >>"$GITHUB_OUTPUT"' EXIT
finish() {
	decided=true
	exit "$1"
}

# 終了コード 2 は 5xx が継続した場合（submit.sh）、3 は PR がレビュー準備完了でないため Approve を出さな
# かった場合（head が進んだため出さなかった場合を含む）。設定の問題ではないため、その旨を出力する。Approve は、
# 出す直前に PR がレビュー準備完了であることを確認し直す（コメントの投稿の間に下書きへ戻された場合に、
# 下書きの PR に Approve を残さないため。review-draft.yml はその時点では取り下げるものが無い）。
submit() {
	local status=0 current head
	# 判定は HEAD_SHA に付与するため、head が進んでいれば出さない（force push で HEAD_SHA が PR から外れる
	# と GitHub が拒否する。新しい head の実行が判定する）。確認できない場合は出す。
	if head="$(gh api "repos/$repo/pulls/$PR" --jq .head.sha)" && [ -n "$head" ] && [ "$head" != "$HEAD_SHA" ]; then
		echo "::notice::the head of the pull request moved to $head; the verdict ($1) for $HEAD_SHA is not submitted"
		[ "$1" = APPROVE ] && return 3
		return 0
	fi
	if [ "$1" = APPROVE ]; then
		# 確認できない場合は失敗とする（判定を出さないまま成功としない）。
		if ! current="$(gh api "repos/$repo/pulls/$PR" --jq 'if .state != "open" then "closed" elif .draft then "draft" else "open" end')"; then
			echo "::error::could not check the state of the pull request before approving. Re-run this job later."
			return 2
		fi
		# 出さなかったことを、コード 3 で呼び出し元に示す（出した場合の確認を行わないため）。
		if [ "$current" != open ]; then
			echo "::notice::the pull request is $current; the approval is not submitted"
			return 3
		fi
	fi
	scripts/review/submit.sh "$1" "$2" || status=$?
	if [ "$status" -eq 2 ]; then
		echo "::error::could not submit the verdict ($1): the GitHub API kept failing (5xx, connection or rate limit). Re-run this job later."
	fi
	return "$status"
}

# PR の head が HEAD_SHA から進んでいれば、その旨を出力してコード 0 で戻る（確認できない場合は 1）。
head_moved() {
	local head
	head="$(gh api "repos/$repo/pulls/$PR" --jq .head.sha)" || return 1
	if [ -n "$head" ] && [ "$head" != "$HEAD_SHA" ]; then
		echo "::notice::the head of the pull request moved to $head; the review of $HEAD_SHA is not posted"
		return 0
	fi
	return 1
}

# Approve を出す。失敗した場合は原因を示し、判定を決定しなかったものとして終了する（ワークフローの後の段が、
# 標識の無い Request changes を出す。以前の Approve を残したまま、判定の無い状態としない）。
approve() {
	local status=0
	submit APPROVE "$1" || status=$?
	if [ "$status" -eq 3 ]; then
		return 0
	fi
	if [ "$status" -eq 1 ]; then
		echo "::error::could not approve (see the error from the GitHub API above). If it says that GitHub Actions is not permitted to approve, enable \"Allow GitHub Actions to create and approve pull requests\" in Settings > Actions > General (docs/development/ci/pr-review-setup.md)."
	fi
	if [ "$status" -ne 0 ]; then
		exit 1
	fi
	# 確認から投稿までの間に下書きへ戻された場合は、review-draft.yml が取り下げる前に Approve が出ている
	# ことがあるため、出した後に確認し直して取り下げる。
	# 確認に失敗した場合は、Approve は既にレビュー準備完了の PR に出しているため、警告にとどめる。下書きで
	# あれば、判定の一覧に依らず取り下げる（出した直後は一覧に反映されていないことがあり、review-draft.yml は
	# 出す前に実行されて取り下げるものが無かったことがあるため。重ねて取り下げることは許容する）。
	local current
	if ! current="$(gh api "repos/$repo/pulls/$PR" --jq 'if .state != "open" then "closed" elif .draft then "draft" else "open" end')"; then
		echo "::warning::could not check the pull request again after approving"
		return 0
	fi
	if [ "$current" = draft ]; then
		submit REQUEST_CHANGES "Approve を出す間に PR が下書きに戻されたため（${HEAD_SHA}）、Approve を取り下げます（コードへの指摘ではありません）。" ||
			exit 1
	fi
}

# gh api でコメントを投稿する（引数は gh api のもの。標準入力はそのまま渡す）。レート制限（429・
# rate limit を示す 403・submitted too quickly を示す 422。いずれも作成されていない）の場合は、
# RATE_LIMIT_DELAY 秒を空けて 3 回まで出し直す。失敗した場合は、最後の出力を err に格納してコード 1 で
# 戻る。コメントを続けて投稿すると二次的なレート制限に達することがあるため、投稿の後に POST_INTERVAL 秒を
# 空ける。
post() {
	local input attempt
	input="$(cat)"
	for attempt in 1 2 3 4; do
		if err="$(gh api "$@" --silent <<<"$input" 2>&1)"; then
			sleep "${POST_INTERVAL:-1}"
			return 0
		fi
		echo "$err" >&2
		if [ "$attempt" -eq 4 ] || ! grep -qiE 'HTTP 429|rate limit|too quickly' <<<"$err"; then
			return 1
		fi
		echo "the GitHub API rate limit was hit; retrying in ${RATE_LIMIT_DELAY:-60}s" >&2
		sleep "${RATE_LIMIT_DELAY:-60}"
	done
}

# 以前の判定が Approve であれば、標識の無い Request changes で取り下げる。
withdraw() {
	if [ "${STATE:-}" = open ] && [ "${LATEST_STATE:-}" = APPROVED ]; then
		submit REQUEST_CHANGES "$1以前の Approve を取り下げます（コードへの指摘ではありません）。"
	fi
}

case "$mode" in
none)
	case "${CHECKS:-}" in
	failed)
		withdraw "${HEAD_SHA} のテスト・ビルドが成功しなかったため、レビューしていません。失敗したジョブを再実行して成功すれば、続けてレビューします。"
		;;
	esac
	finish 0
	;;
resubmit)
	if [ "${STATE:-}" != open ]; then
		finish 0
	fi
	case "${VERDICT_STATE:-}" in
	APPROVED)
		approve "$(printf '%s\n\n%s は以前に Claude がレビューし、指摘はありませんでした。判定を出し直します。' "$marker" "$HEAD_SHA")"
		;;
	*)
		submit REQUEST_CHANGES "$(printf '%s\n\n%s は以前に Claude がレビューし、指摘がありました。判定を出し直します。以前のコメントを確認してください。' "$marker" "$HEAD_SHA")"
		;;
	esac
	finish 0
	;;
draft)
	# 待機の間にレビュー準備完了に戻された場合は取り下げない（その実行がレビューする）。
	if [ "${STATE:-}" = draft ] && [ "${LATEST_STATE:-}" = APPROVED ]; then
		STATE=open withdraw "PR が下書きであるため（${HEAD_SHA}）、レビュー準備完了の状態に変更した際に再度レビューします。"
	fi
	finish 0
	;;
review | rereview) ;;
*)
	withdraw "${HEAD_SHA} の review ジョブがレビューの前に失敗しました。"
	echo "::error::the review job failed before deciding what to review; check its log and re-run the workflow"
	finish 1
	;;
esac

# 実行の間に下書きへ戻された・閉じられた PR には、コメントも判定も出さない（下書きはレビューしない）。
# 下書きへ戻された場合は、以前の Approve を取り下げる（review-draft.yml が、その Approve が出る前に実行
# されて取り下げるものが無かったことがあるため。重ねて取り下げることは許容する）。
if [ "${STATE:-}" != open ]; then
	if [ "${STATE:-}" = draft ] && [ "${LATEST_STATE:-}" = APPROVED ]; then
		STATE=open withdraw "${kind_ja}の間に PR が下書きに戻されました（${HEAD_SHA}）。"
	fi
	finish 0
fi

ok=false
inline=0
summaries=0
clean=0
if [ -f "${RESULTS_FILE:-}" ] &&
	jq -e '(.ok | type) == "boolean" and (.inline | type) == "array" and (.summaries | type) == "array"
		and all(.summaries[]; (.body | type) == "string" and (.issues_found | type) == "boolean")' \
		"$RESULTS_FILE" >/dev/null 2>&1; then
	[ "$(jq -r '.ok' "$RESULTS_FILE")" = true ] && ok=true
	inline="$(jq '.inline | length' "$RESULTS_FILE")"
	summaries="$(jq '.summaries | length' "$RESULTS_FILE")"
	clean="$(jq '[.summaries[] | select(.issues_found == false)] | length' "$RESULTS_FILE")"

	# head が進んでいれば投稿しない（HEAD_SHA が PR から外れると、インラインコメントが 422 で拒否され、
	# 古い commit への指摘が PR へのコメントとして投稿されるため。新しい head の実行がレビューする）。
	if head_moved; then
		finish 0
	fi
	# この実行で既に投稿したコメントの標識（このジョブを再実行した場合）。
	# 一覧の取得に失敗した場合は停止する（空とみなして全てを重複して投稿しないため）。
	# 標識は bot のコメントのもののみとする（第三者が標識を書き込んで投稿を抑止できない
	# ように）。
	mine=".[] | select(.user.login == \"$bot\") | .body"
	bodies="$(gh api --paginate "repos/$repo/pulls/$PR/comments?per_page=100" --jq "$mine")"
	bodies+=$'\n'"$(gh api --paginate "repos/$repo/issues/$PR/comments?per_page=100" --jq "$mine")"
	posted="$(grep -o "<!-- claude-review-item: ${GITHUB_RUN_ID:-0}\.${REVIEW_ATTEMPT:-0}-[a-z]*[0-9]* -->" <<<"$bodies" || true)"
	# インラインコメントを投稿する。付与できなければ、PR へのコメントとして投稿する。
	for i in $(seq 0 $((inline - 1))); do
		item="<!-- claude-review-item: ${GITHUB_RUN_ID:-0}.${REVIEW_ATTEMPT:-0}-inline$i -->"
		if grep -qxF "$item" <<<"$posted"; then
			continue
		fi
		comment="$(jq -c --arg item "$item" --argjson i "$i" '.inline[$i] | .body += "\n\n" + $item' "$RESULTS_FILE")"
		if ! post "repos/$repo/pulls/$PR/comments" --input - <<<"$comment"; then
			# レート制限が続いた場合は、PR へのコメントも同じく失敗しうる。指摘を失ったまま判定を出さない
			# よう、判定を決定しなかったものとして終了する（ワークフローの後の段が Request changes を出す。
			# このジョブを再実行すれば、投稿済みのものを除いて投稿する）。
			if grep -qiE 'HTTP 429|rate limit|too quickly' <<<"$err"; then
				echo "::error::could not post an inline comment because of the GitHub API rate limit; re-run this job later"
				exit 1
			fi
			# 422 は head が進んだ場合にも返される。その場合は投稿を止める（上記と同じ理由）。
			if grep -q 'HTTP 422' <<<"$err" && head_moved; then
				finish 0
			fi
			# 付与できない（422。行が差分に含まれないなど）場合のみ PR へのコメントとする。他の失敗（5xx・
			# 接続の失敗。作成されていることがある）では、作成されていれば次へ進み、そうでなければ判定を決定
			# しなかったものとして終了する（重複させず、指摘を失ったまま判定を出さない。ジョブを再実行すれば、
			# 投稿済みのものを除いて投稿する）。一覧への反映を待機するため、間隔を空けて 3 回まで確認する。
			# grep -q が途中で終了すると gh が SIGPIPE で失敗しうるため、出力を変数に受けてから検索する。
			if ! grep -q 'HTTP 422' <<<"$err"; then
				created=no
				for _ in 1 2 3; do
					sleep "${RETRY_DELAY:-10}"
					if listed="$(gh api --paginate "repos/$repo/pulls/$PR/comments?per_page=100" --jq "$mine")" &&
						grep -qF "$item" <<<"$listed"; then
						created=yes
						break
					fi
				done
				if [ "$created" = yes ]; then
					continue
				fi
				echo "::error::could not post an inline comment (or check that it was posted): $err; re-run this job later"
				exit 1
			fi
			where="$(jq -r '"\(.path):\(if .start_line then "\(.start_line)-" else "" end)\(.line)\(if .side == "LEFT" then "（ベースの側）" else "" end)"' <<<"$comment")"
			fallback="$(jq -r --arg tag "$finding_tag $fallback_tag" --arg where "$where" '"\($tag)\n**`\($where)`**（インラインコメントにできなかった指摘）\n\n\(.body)"' <<<"$comment")"
			# 投稿できなければ、判定を決定しなかったものとして終了する（指摘を失ったまま判定を出さない）。
			if ! post "repos/$repo/issues/$PR/comments" -F body=@- <<<"$fallback"; then
				echo "::error::could not post the finding on $where; re-run this job later"
				exit 1
			fi
		fi
	done
	for i in $(seq 0 $((summaries - 1))); do
		item="<!-- claude-review-item: ${GITHUB_RUN_ID:-0}.${REVIEW_ATTEMPT:-0}-summary$i -->"
		if grep -qxF "$item" <<<"$posted"; then
			continue
		fi
		jq -r --arg tag "$finding_tag" --arg item "$item" --argjson i "$i" \
			--argjson inline "$inline" \
			'.summaries[$i] | (if .issues_found and $inline == 0 then "\($tag)\n\(.body)" else .body end) + "\n\n" + $item' "$RESULTS_FILE" |
			post "repos/$repo/issues/$PR/comments" -F body=@- || {
			echo "::error::could not post a summary comment; re-run this job later"
			exit 1
		}
	done
fi
echo "PR #$PR ($kind of $HEAD_SHA): result=${REVIEW_RESULT:-} ok=$ok inline=$inline summaries=$summaries clean=$clean state=${STATE:-}"

if [ "${REVIEW_RESULT:-}" != success ] || [ "$ok" != true ] ||
	{ [ "$inline" -eq 0 ] && [ "$summaries" -eq 0 ]; }; then
	# head が進んでいれば、新しい head の実行がレビューするため、何も出さずに終了する。
	if head_moved; then
		finish 0
	fi
	submit REQUEST_CHANGES \
		"Claude の${kind_ja}が最後まで終了しなかったため、承認しません（コードへの指摘ではありません）。Actions のログを確認し、ワークフローを再実行してください。"
	echo "::error::the ${kind} of PR #${PR} did not finish (review job: ${REVIEW_RESULT:-}, ok: ${ok}, inline: ${inline}, summaries: ${summaries}). Requested changes; check the log and re-run the workflow."
	finish 1
fi
if [ "$inline" -gt 0 ]; then
	submit REQUEST_CHANGES "$(printf '%s\n\nClaude の%sで指摘が %s 件ありました。コメントを確認してください。' "$marker" "$kind_ja" "$inline")"
elif [ "$clean" -gt 0 ] && [ "$clean" -eq "$summaries" ]; then
	approve "$(printf '%s\n\nClaude の%sで指摘はありませんでした。' "$marker" "$kind_ja")"
else
	submit REQUEST_CHANGES "$(printf '%s\n\nClaude の%sのまとめのコメントに指摘があります。まとめのコメントを確認してください。' "$marker" "$kind_ja")"
fi
finish 0

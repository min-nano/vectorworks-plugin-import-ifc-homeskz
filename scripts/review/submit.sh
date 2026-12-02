#!/usr/bin/env bash
# PR に判定のレビュー（Approve / Request changes）を出す。GitHub の API が 5xx を返した場合は、
# 間隔を空けて出し直す。
#
# review.yml の verdict ジョブ（scripts/review/verdict.sh と、判定を決定できなかった場合の段）と
# review-draft.yml が使用する。5xx は GitHub 側の一時的な失敗であり、出し直せば
# 成功することが多い。4xx（権限が無い・内容が不正）は出し直しても変化しないため、直ちに失敗とする。
#
# 5xx であっても、GitHub 側ではレビューが作成されていることがある。そのまま出し直すと同じ判定が
# 2 つ付与されるため、出し直す前に、同じ判定（同じ commit・種類・本文で、SINCE 以降に REVIEWER
# 〈既定は github-actions[bot]〉が出したもの）が既に存在するかを確認し、存在すれば成功とみなす。SINCE の
# 既定は開始の 1 分前である。
#
# 使用方法（環境変数 GH_TOKEN・PR・HEAD_SHA を渡す。SINCE・RETRIES・RETRY_DELAY は任意）:
#
#   scripts/review/submit.sh APPROVE "<本文>"
#
# 終了コード: 0 出せた、1 出せなかった（レート制限以外の 4xx）、2 5xx・接続の失敗・レート制限が継続して
# 出せなかった
set -euo pipefail

event="${1:?usage: scripts/review/submit.sh APPROVE|REQUEST_CHANGES <body>}"
body="${2:?usage: scripts/review/submit.sh APPROVE|REQUEST_CHANGES <body>}"
: "${PR:?PR (the pull request number) is required}"
: "${HEAD_SHA:?HEAD_SHA (the commit to attach the verdict to) is required}"
repo="${GITHUB_REPOSITORY:?}"
reviewer="${REVIEWER:-github-actions[bot]}"
# 既定は開始の 1 分前とする（以前の実行の同じ判定を、この実行で出したものと誤認しないように）。
since="${SINCE:-$(date -u -d '-1 minute' +%Y-%m-%dT%H:%M:%SZ)}"
retries="${RETRIES:-3}"
delay="${RETRY_DELAY:-10}"

case "$event" in
APPROVE) state=APPROVED ;;
REQUEST_CHANGES) state=CHANGES_REQUESTED ;;
*)
	echo "the verdict must be APPROVE or REQUEST_CHANGES: $event" >&2
	exit 1
	;;
esac

# 同じ判定が既に付与されているか（5xx であっても作成されていた場合）。0 付与されている、1 付与されて
# いない、2 一覧を取得できなかった（付与されていないとみなして出し直すと、重複しうる）。
already_posted() {
	local reviews
	reviews="$(gh api --paginate "repos/$repo/pulls/$PR/reviews?per_page=100")" || return 2
	jq -s -e --arg user "$reviewer" --arg sha "$HEAD_SHA" --arg state "$state" \
		--arg body "$body" --arg since "$since" \
		'[add[] | select(.user.login == $user and .commit_id == $sha and
			.state == $state and .body == $body and .submitted_at >= $since)]
		| length > 0' <<<"$reviews" >/dev/null
}

attempt=0
while true; do
	if err="$(gh api "repos/$repo/pulls/$PR/reviews" --silent \
		-f commit_id="$HEAD_SHA" -f event="$event" -f body="$body" 2>&1)"; then
		exit 0
	fi
	echo "$err" >&2
	# gh は、本文が JSON ならば「gh: <message> (HTTP 422)」、そうでなければ（ロードバランサの HTML
	# など）「gh: HTTP 502」と出力する。4xx（権限が無い・内容が不正）は出し直しても変化しないため直ちに
	# 失敗とし、それ以外（5xx と、HTTP の状態の無い接続の失敗）は出し直す。但し、レート制限（429・
	# rate limit を示す 403・submitted too quickly を示す 422）は一時的なものであるため、長い間隔
	# （RATE_LIMIT_DELAY）を空けて出し直す
	# （多数のコメントを続けて投稿した直後に、二次的なレート制限に達することがあるため）。
	wait="$delay"
	limited=false
	if grep -qiE 'HTTP 429|rate limit|too quickly' <<<"$err"; then
		wait="${RATE_LIMIT_DELAY:-60}"
		limited=true
	elif grep -qE 'HTTP 4[0-9]{2}' <<<"$err"; then
		exit 1
	fi
	# 5xx であっても作成されていることがあるため、出し直す前（最後の 1 回の後も）に確認する。一覧への
	# 反映を待機するため、間隔を空けてから確認する。
	sleep "$wait"
	# レート制限では作成されていないため、確認しない（確認の一覧の取得もレート制限で失敗しうるため）。
	if [ "$limited" = false ]; then
		posted=0
		already_posted || posted=$?
		# 0・1 以外（一覧を取得できない・JSON として読み取れない）は、確認できなかったものとする。
		case "$posted" in
		0)
			echo "the API call failed, but the verdict was posted" >&2
			exit 0
			;;
		1) ;;
		*)
			echo "could not check whether the verdict was posted" >&2
			exit 2
			;;
		esac
	fi
	if [ "$attempt" -ge "$retries" ]; then
		echo "the API kept failing (5xx, connection or rate limit) after ${retries} retries" >&2
		exit 2
	fi
	attempt=$((attempt + 1))
	echo "the API failed (5xx, connection or rate limit); retrying (${attempt}/${retries})" >&2
done

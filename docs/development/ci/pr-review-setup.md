# 自動レビューの初回の設定

（このフォルダのページの一覧は[開発ガイドの目次「CI とリリース」](../../DEVELOPMENT.md#ci-とリリース)）

[自動レビュー](pr-review.md)（`review.yml`）を動かすための、リポジトリと Claude Console の設定です。
リポジトリ変数 `ANTHROPIC_FEDERATION_RULE_ID` が未設定の間は、自動レビューは実行されません（CI は通常どおり
走ります）。

## 1. Claude Console で WIF を設定する

Anthropic の組織の admin / owner の権限が必要です。
[Workload identity](https://platform.claude.com/settings/workload-identity-federation) → **Connect workload** →
**GitHub Actions** を選択すると、ウィザードが次の 3 つを作成します。command-line-interface リポジトリと同じ組織を
使用する場合、Federation issuer と Service account は既存のものを使用でき、Federation rule のみを本リポジトリ用に
追加します。

| リソース | 設定する値 |
| --- | --- |
| Federation issuer（`fdis_...`） | Issuer URL `https://token.actions.githubusercontent.com`、JWKS は `discovery` |
| Service account（`svac_...`） | 利用料を集約するワークスペースのメンバーとする |
| Federation rule（`fdrl_...`） | 下記 |

Federation rule の match は**本リポジトリのみ**に限定します。

| 項目 | 値 | 理由 |
| --- | --- | --- |
| `subject_prefix` | `repo:min-nano@299874061/vectorworks-plugin-import-ifc-homeskz@1308546301:pull_request` | `pull_request` のイベントの `sub`（所有者とリポジトリの名前の後に数値の ID が付く形式）。レビューは PR のイベントでのみ実行するため、ここまで限定できる |
| `audience` | `https://api.anthropic.com` | `review.py` が OIDC トークンを要求する際の audience |
| `claims` | `repository_owner_id: 299874061`、`repository_id: 1308546301` | `sub` の解釈に依存しない確認。数値の ID は名前を変更しても変化しない |
| `oauth_scope` | `workspace:developer`（既定） | |
| `token_lifetime_seconds` | `600` 以上 | 実際の寿命は「OIDC トークンの残りの寿命の 2 倍」（約 10 分）が上限となるため、それより長くしても延長されない |

- ID は `gh api repos/min-nano/vectorworks-plugin-import-ifc-homeskz --jq '.owner.id, .id'` で確認できます。
  `sub` の実際の形式は、交換に失敗した場合の [authentication history](https://platform.claude.com/settings/workload-identity-federation?tab=history)
  にも表示されます（`match_subject_prefix` で失敗した場合は、ここと比較します）。
- `ref`（ブランチ）では限定しません。PR のイベントの `ref` は `refs/pull/<番号>/merge` となるためです。

## 2. リポジトリ変数を設定する

Settings → Secrets and variables → Actions → **Variables** に設定します。いずれも ID であって秘密ではありません
（WIF の安全性はルールの match が担います）。

| 変数 | 値 | 必須 |
| --- | --- | --- |
| `ANTHROPIC_FEDERATION_RULE_ID` | `fdrl_...` | 必須 |
| `ANTHROPIC_ORGANIZATION_ID` | 組織の UUID（Console の [Organization](https://platform.claude.com/settings/organization)） | 必須 |
| `ANTHROPIC_SERVICE_ACCOUNT_ID` | `svac_...` | 必須 |
| `ANTHROPIC_WORKSPACE_ID` | `wrkspc_...`。ルールが複数のワークスペースを対象とする場合のみ | 任意 |

```sh
gh variable set ANTHROPIC_FEDERATION_RULE_ID -R min-nano/vectorworks-plugin-import-ifc-homeskz --body fdrl_...
gh variable set ANTHROPIC_ORGANIZATION_ID -R min-nano/vectorworks-plugin-import-ifc-homeskz --body <組織の UUID>
gh variable set ANTHROPIC_SERVICE_ACCOUNT_ID -R min-nano/vectorworks-plugin-import-ifc-homeskz --body svac_...
```

- **`ANTHROPIC_API_KEY` を Secrets に配置しません。** 静的な鍵が渡されると WIF より優先されるためです。
- `ANTHROPIC_FEDERATION_RULE_ID` が未設定の場合は、自動レビューを実行しません（初回の設定の前と、fork の中の
  CI のため）。他の変数が欠けている場合、`review` ジョブは最初の段で変数の名前を示して失敗します（WIF の交換は失敗の理由を返さない
  ため）。`verdict` ジョブも、以前の Approve を取り下げて失敗します。

## 3. GitHub Actions に PR の Approve を許可する

Settings → Actions → General → Workflow permissions の **「Allow GitHub Actions to create and approve pull
requests」** を有効にします。無効の場合は Approve の段でジョブが失敗します（Request changes は出せます）。

## 4. ルールセットの必須のチェックを `result` にする

`ci.yml` へまとめたことで、チェックの名前は「`build / build-mac`」のように変わります。ルールセット
（Settings → Rules → Rulesets の `Default`）の「Require status checks to pass」から、以前の個々のチェック
（`build-mac`・`clang-tidy`・`test` など）を外し、`result` を登録します（[CI](README.md)「起点（`ci.yml`）と
必須のチェック」）。以前の名前のまま残すと、どの PR も必須のチェックが揃わずマージできません。

## 5. クレジットが不足した場合の OAuth トークンを登録する（任意）

API のクレジットが不足した場合に、レビューを OAuth トークンでやり直させるためのものです（[自動レビュー](pr-review.md)
「費用」）。登録しなければ、クレジットが不足した時点でレビューが失敗します。

1. Claude のサブスクリプションのアカウントでサインインした手元の計算機で `claude setup-token` を実行し、表示された
   トークン（有効期間は 1 年）を控えます。
2. Settings → Secrets and variables → Actions → **Secrets** に `CLAUDE_CODE_OAUTH_TOKEN` として登録します。

```sh
gh secret set CLAUDE_CODE_OAUTH_TOKEN -R min-nano/vectorworks-plugin-import-ifc-homeskz
```

- 以前の `pr-review.yml`（`anthropics/claude-code-action`）も同じ名前のシークレットを使っていました。それが残って
  いる場合は、有効期限が切れていないかを確認し、切れていれば登録し直します。
- トークンの利用は、作成した人のサブスクリプションの利用の枠を消費します。本リポジトリに push できる者は Secret を
  読み出せるため、協力者に push の権限を与える前に対策が必要です（[自動レビュー](pr-review.md)「安全性」）。

## 6. 利用の上限を設定する（推奨）

Service account を配置したワークスペースに、Console のワークスペースの設定で利用の上限（spend limit）を設定します。
想定外の呼び出しが継続した場合の費用を限定するためです。

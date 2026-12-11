# 置き場所の一覧（重複を作らない）

同じ定数・述語・ヘルパーを 2 か所に書かないための、**既存の唯一の置き場所**の一覧です
（原則は [`CLAUDE.md`](../../CLAUDE.md)「重複を作らない置き場所」）。新しく共有するものを
作ったら、ここに 1 行追加してください。

**要素を 1 つ追加するときの型**: `parse/<要素>.{h,cpp}`（解析）＋ `core/Document.h` の命令構造体と
`validateDocument` の検証＋ `draw/<要素>.{h,cpp}`（描画）＋ `tests/Parse<要素>Tests.cpp`
（無 SDK テスト）＋ `parse/Summary.cpp` の `kElements` に 1 行。PIO を追加するときは
`Extensions/Ext<要素>.{h,cpp}`（殻: 登録と取り次ぎ）＋ `draw/<要素>Pio.{h,cpp}`（本体: 作図）に
分けます。

**`core/`**

| もの | 置き場所 |
| --- | --- |
| 平面座標の同一判定と許容（`samePoint` / `kPointEps`）・Vec2 の基本演算（`dot` / `cross` / `length` / `distance`）・同一直線上の線分成分の芯線射影（`collinearSpan`）・凸多角形の凸多角形クリップ（`clipPolygonToConvex`。唯一の利用者は耐力壁の筋かいの形 `core::shearWallBracePolygon`）・その 1 段である半平面クリップ（`clipPolygonToHalfPlane`。ほかの利用者はたすき掛けの奥の筋かいの切り分け `core::shearWallBehindBracePieces`） | `core/Geometry.h` |
| ペア述語による連結成分（Union-Find。立上り・大引・地中梁の統合と壁結合の交点クラスタ） | `core/UnionFind.h` |
| プロセスの終了時に破棄されない静的な置き場所（`immortal<T>()`。本体の静的変数のうち `vw_payload_shutdown` が触れるもの。殻は終了時の静的デストラクタからそれを呼ぶ。issue #237） | `core/Immortal.h` |
| ストーリレベルの種別名（`kLevelFL` / `kLevelBeamTop` / `kLevelGL` / `kLevelShearWall` 等。デザインレイヤ名の接尾辞にもなる。parse 側は要素ごとの名前で再公開するだけ） | `core/Document.h` |
| 構成層の総厚（`totalThickness`）・横架材の Z 範囲と重なり（`memberTopZ` / `memberBottomZ` / `zRangesOverlap`。許容値は呼び出し側）・端部オフセットの意味と値・オフセットを戻した「材の端」（`memberDrawnStart` / `memberDrawnEnd` / `columnDrawnTop` / `columnDrawnBottom`）・始端を低い端にした横架材（`memberLowEndFirst`） | `core/Document.h` |
| 描画側から切り離せる純計算（レイヤの希望スタック順 `desiredStoryLayerOrder`・地中梁の可視ソリッドの呑み込み `raiseModifierTop`・地中梁の押し出しの基面 `modifierBasePolygon`・図に映るものの広がり `planContentBounds` / `sectionContentSize`） | `core/Document` |
| 断面の注釈空間への投影（`sectionAlongOrigin` / `sectionAnnotationPoint`。断面寸法タグ＝`parse/Tag`・寸法＝`parse/Dimension`・図面ラベル＝`draw/DrawingLabel` が共有）・軸組図の図面ラベルを寄せる点と下げる量（`sectionLabelAnchor` / `sectionLabelDrop`。寸法が無いときの間隔 `kSectionLabelGap`） | `core/Document` |
| 用紙の割り付け（`core::planLayout` ほか。縮尺の階梯と選び方・伏図の縮尺と位置——**縮尺は実測した凡例の幅を引いてから決め**、凡例の置き場所は `legendTopRight`——・軸組図の上下 2 段とシートの分割・タイトルの連番・軸組図の辺ごとの帯 `SectionBands` と図を合わせる点 `sectionViewportCenter`・図面枠の内側へ絞る `insetFrameArea` / `kTitleBlockInset`・枠か表題欄の帯かの判定 `frameCoversPaper` と帯のぶん下を空ける `reserveTitleStrip`・通り芯の符号の帯 `kSectionGridBubbleAllowance`・図面ラベルの帯の見込み `kSectionLabelAllowance`） | `core/Layout` |
| 軸組図の辺ごとの注釈の帯を命令から数える（`sectionBands`） | `core/Document` |
| 寸法線の位置（用紙 mm の段の間隔 `kDimensionFirstGap` / `kDimensionTierPitch` と縮尺を掛けた位置 `dimensionLineCoord`）・寸法の帯（`dimensionBand`。最も外の段は `core/Document` の `core::outermostDimensionTier`） | `core/Layout` |
| 軸組図のレベル記号の形と位置（▽ と名前の配置 `levelMarkShape`・起点 `levelMarkStartX`・基準線の長さ `levelLineLength`・帯の見込み `kLevelMarkBandAllowance`） | `core/Layout` |
| 長さ・文字の単位の換算（インチ → mm `kMillimetersPerInch`・1 インチの pt 数 `kPointsPerInch`・紙の pt → mm `pointsToMillimeters`） | `core/Layout` |
| 回転して置いた注釈の自身の高さを外接矩形から求める（`rotatedRectHeight`。45 度近くで解けない境 `kRotatedRectMinConditioning`。傾斜材のデータタグの逃がし量＝`draw/Tag`） | `core/Layout` |
| 取り込み設定（役割の表 `core::symbolRoles()`・図面枠のスタイル `core::ImportOptions::titleBlock` → `core::Document::titleBlockStyle`・寸法規格 `core::ImportOptions::dimension` → `core::Document::dimensionStandard`・軸組図から除外する通り `core::ImportOptions::skippedSections` → `parse::dropSkippedSections`・垂木の断面 `core::ImportOptions::rafterWidth` / `rafterHeight`（既定 `core::kDefaultRafterWidth` / `kDefaultRafterHeight`、文字との相互変換 `core::parseRafterSize` / `formatRafterSize`）） | `core/ImportOptions` |
| 基準からの差の表記（`signedMillimetreText`。符号付き・3 桁ごとのコンマ。伏図レベルの高さとデータタグの高さの注記が共有）・伏図レベルの段数の表記（`planLevelStepText` / `parsePlanLevelStepText`。"±0" / "-1" / "+0.5"）・標準でない伏図レベルのレベル種別の印（`planLevelTag` / `stripPlanLevelTag`。"横架材天端(-1)" の "(-1)" を付ける・除く）・伏図のタイトルの高さの表記（`planLevelHeightText`） | `core/Document.h` |
| 伏図のまとめ方（`core::PlanLevelKey`・`ImportOptions::mergedPlanLevels`）・設定ダイアログへ運ぶ候補（`core::PlanLevelChoice`） | `core/ImportOptions.h` |
| まだ決めていない設定の初期値（図面にあるものから組む既定 `core::presetImportOptions`・寸法規格の既定の選び方 `core::defaultDimensionStandardIndex`。設定ダイアログの初期値とダイアログを出さない取り込みの既定が共有する。M40） | `core/ImportOptions` |
| 進捗の整形と配分の計算・診断ログのフェーズの行（`beginPhase`） | `core/Progress` |
| JSON で渡された取り込み設定の当て方（`applyImportSettings`。役割は表示名で指す。M43 の `applyTestSettings` を M45 で移した） | `core/ImportSettings` |
| 最小 JSON | `core/Json` |
| UTF-8 のパス文字列をファイルシステムのパスへ（`utf8Path`。ファイルを開くときは必ず通す。`std::ifstream` に `std::string` を直接渡すと、Windows で非 ASCII のパスを開けない） | `core/FilePath` |

**`parse/`**

| もの | 置き場所 |
| --- | --- |
| IFC の属性インデックス | `parse/IfcAttr.h` |
| 構造クラス名（`04構造-…` の階層の葉クラス・構成要素の素材クラス）と部材種別からのクラス判定 | `parse/StructuralClass.h` |
| レベル種別名（定義は `core/Document.h`。ここは再公開）・`storyLayerName`・横架材レベルの定型（`beamTopLevelType` / `beamTopElevation` / `beamTopLayerName`）・横架材の取り合いを判定するときのレイヤの読み替え（`beamGroupLayer`。軒桁の専用レイヤ→横架材レイヤ）・階の要素の有無（`storyHasElement`）・伏図レベルの符号（`levelLabel` / `parseLevelLabel`。"2-1"）・伏図レベルのレイヤ名（`levelLayerName` / `levelLayerSuffix`。"2-1-横架材"）と段数の読み替え（`stripLevelStep`）・レイヤ名の頭の階の接頭辞（`layerStoryPrefix`）・span レイヤ名の組み立てと分解（`spanLayerName` / `parseSpanLayer`。"2-1_3±0-柱"。柱・登り梁で接尾辞だけ違う） | `parse/Story.h` |
| 屋根組の名前 | `parse/Rafter.h` / `parse/Roof.h` |
| 基礎ストーリの名前・接尾辞・レベル・レイヤ名、基礎の許容値（統合・自由端・人通口・壁結合・地中梁・床付け） | `parse/Footing.h` |
| 要素の判別述語（`isFloorSlab` / `isRoofSlab` / `isFireBrace` / `isBaseSlab` / `isShearBrace` / `isShearPanel` 等） | その要素のヘッダ |
| 金物（`IfcMechanicalFastener`）の型名取得（`fastenerTypeName`） | `parse/Column` |
| 取り込み設定に依らないアンカーボルトの位置と役割（`collectAnchorBolts`）・床束の位置（`floorPostPositions`）。命令とは別に継手の向き（`parse/Splice`）が使う | `parse/AnchorBolt` / `parse/FloorPost` |
| 横架材の端部と相手の取り合いの幾何（`memberEndJoint`）・柱に取り付く端を柱芯へ送る関門（`resolveMemberColumnJoints`。`parse/BuildDocument` が一度だけ通す） | `parse/Member` |
| ローカル配置原点の取り出し（`resolveLocalPlacementOrigin`）・屋根面の勾配座標系と退化の閾値・押し出しを鉛直とみなす閾値（`kVerticalExtrudeTol`） | `parse/IfcGeometry` |
| 共有コンテキスト（下記）・階の屋根面の走査（`storyRoofPlanes`）・取り込み設定の参照（`options()`） | `parse/Context` |
| 伏図記号レイヤ名（`{to の符号}-柱伏図記号`）と記号の作図クラス（シンボル名は取り込み設定 `core/ImportOptions` が持つ） | `parse/ColumnMark` |
| 伏図レベル（横架材の高さごとの伏図 1 枚ぶん。高さの集め方・まとめ方・標準の決め方・近い／届く伏図レベルの引き方・伏図レベルのレイヤ名とずらし量・通し番号と符号の行き来（`ordinalLabel` / `spanLevelLabel` / `labelOrdinal` / `parseSpanOrdinals`）・各階の母屋のレベルの通し番号（`moyaOrdinal`。伏図レベルが無いときは `standardOrdinalWithoutLevels`）・横架材の振り分け・設定ダイアログの候補）。共有は `Context::planLevels()` を通す | `parse/PlanLevel` |
| 柱の span の番号（伏図レベルの通し番号。`spanFromOrdinal` / `spanToOrdinal`） | `parse/Column` |
| 耐力壁のレイヤレベル名・柱を探す許容・伏図レベルに立つ耐力壁の span レイヤの列挙（`shearWallLayersFrom`） | `parse/ShearWall.h` |
| 切断面に乗る材・横切る材の判定（`memberOnCutPlane` / `columnOnCutPlane` / `memberCrossesCutPlane`。タグと寸法が共有） | `parse/Tag` |
| データタグに添える横架材の高さの注記（`memberLevelNote` / 連動させる基準名も返す `memberLevelNoteParts`。その階の FL から）・各階の標準の横架材の高さ（`standardBeamHeights`。`parse/PlanLevel`） | `parse/Tag` |
| 寸法の測点のまとめ方（`mergeStops` / `unionStops`。許容 `kDimensionMergeTol`）・通り芯の位置（`gridStops`）・レベル記号の表示名 | `parse/Dimension` |
| 軸組図の図番の一意化（`uniqueSectionNumbers`） | `parse/Section` |
| 要素の一覧（表示名・助数詞・命令数・描画できた数。`kElements`）・完了／エラーの文言（`importOutcome` 等） | `parse/Summary` |
| 描画側の注意・記録の長い行の折り返し（`foldRecordLines`。診断ログの結果） | `parse/Summary` |
| CLI のツールの SDK に依存しない部分（`ifc_summary` の全体・`import_ifc` の引数の検証と結果の成否） | `parse/CliTools` |

**`draw/`**

| もの | 置き場所 |
| --- | --- |
| SDK 呼び出しの定型（クラス分け・レイヤ用意・プラグインスタイル解決・構成層／基準面を各オブジェクトへ直接与える手順） | `draw/DrawUtil` |
| 注釈（寸法・データタグ・レベル基準線）のクラス名 `kDimensionClass`・PIO のプロファイルグループの取り出し（`HeldProfileGroup`。直接と aux の両方を参照する）・文字列のオブジェクト変数（`SetTextVariable`）・寸法規格の一覧と文字スタイル（`DimensionStandards` / `DimensionStandardTextStyle`） | `draw/DrawUtil` |
| SDK へ渡す数値の列挙（`LayerKind` / `LayerVisibility` / `ClassVisibility` / `ObjectNodeType` / `ObjectVariable` / `StoryBoundSlot`。生の short に名前を付ける唯一の場所）・高さ基準の変換（`StoryBoundData`） | `draw/DrawUtil` |
| オブジェクト変数の書き込み（`SetBooleanVariable` / `SetRealVariable` / `SetPointVariable`）・クラス分けと属性の by-class 化（`SetClassWithAttributes`。構造材 PIO は生成する前に既定として設定する `ScopedCreationClass` ＋ `FinishCreatedWithClass`） | `draw/DrawUtil` |
| PIO 定義の先出し（`PrepareCustomObjectDefinition`）・パス型の PIO の生成（`CreatePathCustomObject`。Vectorworks 2025 の SDK との引数の違いを吸収する）・PIO のパラメータを読む口（`PioParamString`）・構造用途の述語（`StructuralUseOf`）・シンボル定義の有無（`HasSymbolDefinition`） | `draw/DrawUtil` |
| 描画ループの中止判定と歩進（`AdvanceProgress`）・診断の 1 文（`AppendCount`）・診断行の連結（`AppendLine`）・登場順の dedupe（`PushUnique`） | `draw/DrawUtil` |
| 収まり判定の遊び（`kFitTol`。**遊びは緩める向きに加える**）・収まらなかった 1 枚目の実測の文言（`DescribeFitOverflow` / `DescribePaperSize`） | `draw/DrawUtil` |
| シートレイヤの用意とビューポートの仕上げ・用紙と印刷可能領域の読み取り（`SheetPaperArea`）・測って動かす位置合わせ（`MeasureViewport` / `RefreshViewport` / `MoveViewportBy`）・断面の向きをビュー行列へ反映する（`CopySectionViewMatrix`。注釈のレベル基準線に高さを出す） | `draw/DrawUtil` |
| 取り込みの終わりに全レイヤの選択を解除する（`DeselectEverything`） | `draw/DrawUtil` |
| 「命令インデックス → ハンドル」の対応表 | `draw/ObjectHandles`（宣言）＋ `draw/DrawUtil`（実体） |
| 断面寸法データタグ（`Data Tag` PIO の登録名・引出線・配置手順・タグレイアウトの組み方・文字スタイル名 "寸法(6pt)"。クラスは `draw/DrawUtil` の `kDimensionClass`） | `draw/Tag` |
| 軸組図の図面ラベル（`Drawing Label2` PIO の登録名・ラベルレイアウトの組み直し・文字スタイル名 "図面ラベル(10pt)"） | `draw/DrawingLabel` |
| グラフィック凡例（`GraphicLegend` PIO の登録名・箱幅／線の太さ／塗り・配置・ソース定義（タグ付きデータ `'GrLe'`）・縮率は変更しない（PIO 既定の 1:50 のまま）・幅の実測 `measureLegendWidth`） | `draw/Legend` |
| 図面枠（登録名の候補 `"Title Block Border"`・スタイルの当て方・用紙の中心への寄せ方） | `draw/TitleBlock` |
| 図面枠スタイルの選択肢の集め方（シンボル定義のサブタイプ 552） | `draw/SettingsDialog` |
| 構造材ツール（StructuralMember PIO）のフィールド名・値（`MemberTypeKey` / `AxisAlignKey` / `EndConditionKey`）・生成手順・失敗の内訳と文言（`StructuralFailures` / `DescribeStructuralFailures`） | `draw/StructuralMember` |
| ハイブリッドシンボルの配置（アンカーボルト・床束・火打・仕口・継手の 5 要素で共有） | `draw/Symbol` |
| 進捗の見出し・バー配分（要素ごとのフェーズ） | `draw/ExecuteDocument` |
| 結果ダイアログの器（短い本文＋折り畳んだログ欄） | `draw/ResultDialog` |
| 診断ログの見出し・区切り・結果・例外（`trace::note`） | `draw/ImportRun`（ログへの書き出し口はここと `core/Progress` の 2 か所だけ。各要素で `trace::log` を呼ばず、記録は `core::DrawCounts` の diagnostics / notes へ返す。入口が渡す準備の行（`prologue`）も `runImportRound` へ渡してここで書く。例外は耐力壁 PIO のリセット `draw/ShearWallPio` だけ——[`CLAUDE.md`](../../CLAUDE.md)「重複を作らない置き場所」） |
| 検算と区間計測を dev ビルドだけにするスイッチ（`VW_DRAW_VERIFY` / `VW_DRAW_TIMING` と区間を刻む `VW_DRAW_TIME`。集計先は `core/DrawTiming` の `drawTiming()`） | `draw/Verify.h` |
| 殻から借りた道具（同梱スクリプトの実行） | `draw/HostServices` |
| CLI の `import_ifc` の入口（前面の図面の確認・既定の設定に `settings` を当てる・ダイアログなしの取り込み） | `draw/CliImport`（共有するのは `draw/ImportRun` の `runImportRound` だけ） |

**殻・`Extensions/`**

| もの | 置き場所 |
| --- | --- |
| 柱記号 PIO の登録名・パラメータ名 | `Extensions/ExtColumnMark.h` |
| 耐力壁 PIO の登録名・パラメータ名・PIO が自分の描画結果へ与えるクラス（伏図記号／面材の表・裏）・伏図記号のシンボル定義名（`kShearMarkBraceSymbol` / `kShearMarkPanelSymbol`）と記号の寸法（`kShearMarkTriangleLength` / `kShearMarkTriangleHeight` / `kShearMarkCircleDiameter`） | `Extensions/ExtShearWall.h` |
| CLI（vw2026）へ公開するツールの表（ツール名・ルーチン名 `MinNanoStructure_<ツール>`・引数の名前と型・振り分けの添字）と成否の JSON（`statusOk` / `statusError`。殻も本体も使う） | `CliRoutines.h`（SDK にも core にも依存しない。配布 zip に入れる記述は `resources/cli-tools.json` で、一致は `CliToolsTests` が確かめる） |
| CLI のルーチンの登録（`kVLIBScopeUniversal`）と本体への取り次ぎ（引数の型の確認・`payload_unavailable`） | `Extensions/ExtCliLibrary` |
| cli でインストールされたかの判定（記録のファイル名 `CliInstallRecordName`・cli の記録か `IsCliInstallRecord`）と、そのとき自前のアップデータが更新しないこと（`DeferToCli`） | `UpdaterParse.h`・`UpdaterFlow.cpp`（記録を読むのは `Updater.cpp` の `CVectorworksUpdaterHost::CliInstaller`。[cli で入れる](auto-update/cli-install.md)） |

**`tests/`・`scripts/`**

| もの | 置き場所 |
| --- | --- |
| フィクスチャ一覧・近似比較・実 IFC の読み込みと命令セットの組み立てのキャッシュ（`fixture` / `fixtureDocument`）・全フィクスチャ走査（`forEachFixture`） | `tests/Fixtures.h` |
| 合成 STEP テキストの組み立て（`StepText` と `num` / `ref` / `point3` / `makeStorey` 等） | `tests/StepText.h` |
| 試験用屋根面と最小 IFC | `tests/RoofSample.h` |
| 実機確認のテンプレート（取り込む図面を開く `.sta`。M40） | `tests/fixtures/Default_2025.sta`（Vectorworks 2025）・`tests/fixtures/Default_2026.sta`（2026） |
| GitHub のトークン（キーチェーン／DPAPI の保存先・探索順・`gh` の探し場所）。`vw-update` が source する | `scripts/vw-token.{sh,ps1}` |
| Vectorworks の版ごとの配布 zip の選び方（版の印を持たない版 `VW_UNTAGGED_VERSION`・自分の版 → 印の無いもの（2026 のときだけ）の順・別の版へ倒さない） | `vw-update` の `plugin_zip_url`（Windows は `Get-PluginZipUrl`）。インストーラの `release_zip` / `Get-ReleaseZip` は単独で配られて他を読み込めないので、同じ規則を写して持つ（[版ごとのアセット](auto-update/versions.md)） |
| cli のマニフェスト（`vw2026.json`・`vw2025.json`）の書き出しと、配布 zip が cli の規則に合うかの検査 | `scripts/manifest/vw_manifest.py`（`build.yml` の `release` が公開の直前に呼ぶ） |
| GitHub へのアクセスに失敗したときの理由の文面（HTTP の番号・curl の終了コード・API 制限といつ戻るか） | `vw-update` の `http_reason` / `curl_reason`（Windows は `Get-ApiFailureReason`）。呼び出し側は `api_error` で 1 行に添えるだけ |

補足:

- **共有コンテキスト（`parse/Context`）**: 各要素の解析が共通して要る前処理（ストーリ一覧・
  通り芯のセンタリング中心・階に属する要素・屋根面、および複数の要素が参照する横架材・柱・
  立上りの命令）をキャッシュします。`buildDocument` は `Context` を **1 つだけ**作って全要素へ
  渡します。単体テスト用に `const Model&` を直接取るオーバーロードも各 `build*Commands` に
  残してあり、そちらは内部でコンテキストを生成して破棄します。
- **取り込み設定（`core/ImportOptions`）**: 「どの要素を図面のどのシンボルで置くか」と
  「各シートレイヤへ置く図面枠のスタイル」は取り込みのたびに設定ダイアログ
  （`draw/SettingsDialog`）で決まります。**解析側はシンボル名の固定値を持たず**、
  `parse/Context` の `options()` か `build*Commands` の `options` 引数から引きます。決めるのは
  描画側・使うのは解析側なので、Document と同じく `core/` に置きます。
- **スタイルの扱い**: データタグ・凡例・スラブ・壁は**スタイルを作らないし当てない**（各
  オブジェクトへ直接設定）。図面枠は**スタイルを当てるが作らない**——利用者の図面にある
  スタイルを名前で指すだけなので、その名前が無ければ 1 つも置きません。置けた枚数は伏図と
  軸組図で別々に出します。
- **外形を測る前に、中身を変えたなら必ず再描画する**（`GetObjectBounds` は「最後に描画した
  ときの外形」を返す。M29）。**`GetPageMargins` は戻り値を持たない**ので、負を種に置いてから呼んで
  「SDK が書いたか」を確認します。
- **伏図の広がりはデータタグも考慮します**（注釈なのでレイヤに載らないが図には映る。絞り込みは
  関連付け先の横架材のレイヤで行う）。軸組図のタグは考慮しません（注釈空間が平面座標ではない）。
  縮尺に追随しないもの（通り芯の丸・柱記号・耐力壁の伏図記号・タグ）の見込みは
  `kPlanContentMargin`（モデル mm の定数 1 つ）です。
- **描画側が記録する説明は行き先を分けます**——異常は `DrawCounts::diagnostics`（完了
  ダイアログの「問題あり」の根拠）、平常でも出る記録は `DrawCounts::notes`（ログにだけ出る）。

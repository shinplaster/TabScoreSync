# ライセンス、体験版、購入

[目次に戻る](index.md)

## 体験版と購入

### 体験版

ダウンロードのページのインストーラーは製品そのものです。**初めて TabScoreSync を開いた日（プラグインの画面
かスタンドアロン版）から 14 日間**は、すべての機能が使えます。残りの日数はステータスバーに出ます（「Trial: 12
days left」）。

体験期間終了後は、以下の制限付きでの使用となります。

- 譜面は今までどおり開いて表示できます。
- DAW に追従するのは**各曲の再生順で最初の 32 小節**だけです（リピートや D.S.、D.C. でくり返す小節も数えます。
  **Expand repeats** がオンのときはステータスバーの「Entry」の番号。弱起の小節は数えません）。再生が 33 小節目に
  入るとカーソルは 32 小節目の終わりで止まり、譜面の上に案内と **Buy...**（購入）、**Enter license...**
  （ライセンスを入れる）が出ます。その先は、リピートや D.S. で前の小節に戻っても追従しません。
- スタンドアロン版の再生とメトロノームは、再生順で 32 小節目の終わりで止まり、練習の機能（くり返し、小節の区間、
  カウントイン、スピードトレーナー、オーディオトラック、練習パネル）が止まります。練習の設定は残り、ライセンスを
  有効にすると元のとおりに使えます（[スタンドアロン版](standalone.md#体験版)）。
- DAW のプロジェクトには影響しません。ライセンスの状態はプロジェクトに保存されないので、ライセンスの有無で
  プロジェクトの開き方は変わらず、プロジェクトを人に渡してもライセンスは付いていきません。

TabScoreSync を開いたまま 14 日が過ぎたときは、30 秒ほどのうちに制限がかかります（起動し直す必要はありません）。

体験期間中（と、下の時計のメッセージが出ている間）は、起動するたびに短い確認をライセンスサーバーに送ります（送るのは PC を表す匿名の値だけ。下の
「プライバシー」）。ネットにつながっていなければ、そのままオフラインで動きます。

### 購入

製品のサイトから購入します（アプリの **Buy...** で開きます）。

- **Polar**（カード、Apple Pay、Google Pay。ドル、ユーロ、円）: 購入するとすぐ、確認のページとメールに
  **ライセンスキー**が届きます（Polar のメールは英語です）。`TSS-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX` の形です。
- **BOOTH**（円で買いたい方向け）: BOOTH では TabScoreSync の「アクティベーション」を販売しています。購入後は
  **BOOTH の注文番号**で有効化します。注文は、通常購入から 24 時間以内にライセンスサーバーに登録されます。
  急ぎの場合は、注文のページから BOOTH のメッセージで製作者に連絡すると、ライセンスキーを受け取れます。

1 つのライセンスで、同時に **3 台**まで使えます（Windows と Mac を合わせて数えます）。

### 有効化

1. **License** を開きます。ステータスバーの右端の体験版の表示、**Info > License**、案内の **Enter license...**
   のどれからでも開けます。
2. ライセンスキー（Polar）、BOOTH の注文番号、または個別に受け取ったライセンスキーを欄に貼り付け、**Activate**
   を押します。この 1 回だけ、ネットにつながっている必要があります。
3. 「Activated. Thank you!」と出て、体験版の表示が消えます。プラグインとスタンドアロン版でライセンスは共通で、
   以後はどちらもオフラインで動きます。

ネットにつながるときは、およそ 30 日に 1 回ライセンスをサーバーで確かめます。サーバーにつながらなくても何も
変わりません。その PC のライセンスが外れるのは、返金されたとき、ライセンスが止められたとき、その PC の有効化
が外されたときだけです。

### 新しい PC に移るとき

- 古い PC で **License > Deactivate this computer** を押す（2 回）と、3 台の枠が 1 つ空きます。アクティベーション
  コード（下）で有効にした PC は、その PC から外れるだけです。枠を空けるには製作者に連絡してください。
- 古い PC がもう無いとき: Polar のキーなら、Polar の購入者ページ（Polar のメールにリンクがあります）で外せます。
  BOOTH の場合は BOOTH のメッセージで連絡してください。製作者が注文の PC をリセットします。
- Windows やアプリの入れ直し、ディスクの交換では、ほとんどの PC で同じ PC のままです。もう一度有効化しても枠は
  増えません。マザーボードを交換すると新しい PC になります。ハードウェアの ID を出さない一部の PC では、Windows
  の入れ直しでも新しい PC になります。

### ネットにつながらない PC

**License** に **Copy computer ID** のボタンがあります。その ID と、ライセンスキーか注文番号を製作者に
**非公開で**送ってください（メール <tabscoresync@gmail.com>、または BOOTH で買った方は BOOTH のメッセージ）。GitHub Issues は公開されているので、キーや注文番号を書かないでください。返ってくる
アクティベーションコードを同じ欄に貼れば、オフラインで有効になります。

### メッセージ

| 画面のメッセージ（文頭） | すること |
|---|---|
| Checking the license... | 起動の直後、TabScoreSync がライセンスの記録を読んでいる間だけ出ます。読み終わるまでは 32 小節の制限と練習の機能の制限がかかっていて、それらを使うとこの文言が出ます。何もしなくて大丈夫です。読み終わると、機能が使えるようになるか（ライセンスがあるとき、体験期間中）、体験期間が終わったときの案内が出ます。10 秒たっても読めないときは、ライセンスの記録についてのメッセージに変わります。 |
| This BOOTH order number is not registered yet. | BOOTH の注文番号がまだ登録されていません。時間をおいてもう一度（通常、購入から 24 時間以内）。 |
| This license key is not valid (or it was refunded). | ライセンスキーが正しくないか、返金されています。キーに打ち間違いがないか確かめてください。返金されたキーは使えません。 |
| This is not a license key or a BOOTH order number. | ライセンスキーでも BOOTH の注文番号でもありません。貼り付けたものを確かめてください（Polar のライセンスキーか、BOOTH の注文番号）。 |
| This is not an offline activation code. | オフライン用のアクティベーションコードではありません。ライセンスサーバーが発行した長いコードを貼っています。ライセンスキーか BOOTH の注文番号を入力してください（オフライン用のコードは、ネットにつながらない PC のために製作者が送るものです）。 |
| This key is already active on its maximum number of computers.（BOOTH: This license is already active on its maximum number of computers.） | すでに上限の台数で使われています。古い PC の有効化を外してください（「新しい PC に移るとき」）。 |
| This license has been blocked. | このライセンスは使えなくなっています。製作者に連絡してください（[問い合わせ](support.md)）。 |
| Could not reach the license server. | ライセンスサーバーにつながりません。ネットの接続を確かめてもう一度。何も変わっていません。 |
| Too many attempts. Please try again in an hour. | 試行の回数が多すぎます。1 時間おいてもう一度。 |
| Too many attempts, or this license was deactivated 6 times in the last 30 days. | 有効化を解除するときに出ます。時間をおいてもう一度。有効化の解除は 30 日に 6 回までです。 |
| The computer's clock is earlier than a time TabScoreSync has already seen. | PC の時計が、すでに見た時刻より前になっています。日付と時刻を確かめてください。正しければ（たとえば、以前に時計が大きく進んでいたとき）、ライセンスサーバーにつながった時点で TabScoreSync が自動で直します。ネットにつながった状態で起動し直してください。それまでは制限つきです。 |
| TabScoreSync could not read or save its license records (another program may be holding them). | ライセンスの記録を読めない・保存できません。ほかのプログラム（バックアップやセキュリティのソフト）が使っている可能性があります。アプリか DAW を起動し直してください。 |
| The license could not be saved on this computer. | ライセンスをこの PC に保存できませんでした。もう一度試してください。 |
| The answer of the license server was not valid for this computer. / This computer has no identity that a license can be tied to. | ライセンスサーバーの返事がこの PC に合わないか、この PC にライセンスを結びつける ID がありません。報告してください（[問い合わせ](support.md)）。 |

体験期間の記録は Windows の仕組みで保護され（Mac 版ではキーチェーンを使う予定です）、ライセンスサーバーも PC ごとに最初の日を覚えています。記録を手で
書き換えると体験期間は終わり、一度ネットにつながったあとは、記録を消しても新しい体験期間は始まりません。

### プライバシー

ライセンスサーバーが受け取るのは、入力したライセンスキーか注文番号と、PC を表す値（ハードウェアの ID から
TabScoreSync 専用に作った値。同じ PC では同じ値になります。ハードウェアの ID そのものは送りません）です。保存するのは、キーと注文番号を変換した値（と、表示用に一部を伏せた断片。`Polar ****-E304DA`、
`BOOTH 1234****` など）、PC を表す値、日付、台数だけです。IP アドレスは保存せず、リクエストの記録も残しません。Polar のキーを有効化するときは、
Polar にもキーと PC を表す値の一部が渡ります。

### ソースからのビルド

TabScoreSync はフリーソフトウェアです（下）。ソースから自分でビルドすることも、変更することもできます。
ライセンスの確認も、ほかの部分と同じくソースに含まれています。

## フリーソフトウェア

TabScoreSync はフリーソフトウェアです。GNU Affero General Public License の第 3 版、または（選択により）
それ以降の版（AGPL-3.0-or-later）の条件のもとで、再配布や改変ができます。TabScoreSync は **無保証** です。
ライセンスの全文は `LICENSE.txt` としてインストールされます。

- ソースコードの全体は <https://github.com/shinplaster/TabScoreSync> にあります。各リリースには版のタグ
  （たとえば `v1.0.0`）が付いていて、**About** にはお使いのものをビルドしたコミットが出ます。
- ソースから自分でビルドすることもできます（手順は README にあります）。
- 購入していただくのは、ビルド済みで確認済みのインストーラーを有効化して使う権利で、これにより製作者の開発をご支援いただくことにもなります。

## 商標

AGPLv3 第 7 条 (e) の追加条項として、TabScoreSync の名前と、TabScoreSync のロゴとアプリのアイコン（文字の部分を含む）については、商標法上の権利を与えません。改変版や、別の人の製品として配布するものは、
別の名前と別のアイコンを使ってください。

VST® は Steinberg Media Technologies GmbH の登録商標です。ASIO® は Steinberg Media Technologies GmbH の
登録商標です。Guitar Pro は Arobas Music の商標です。TabScoreSync はどちらの会社とも関係がなく、承認も
受けていません。

<!-- TODO(publishing): Steinberg の使用ガイドラインのとおり、公開するマニュアルのページには VST Compatible
     のロゴ（VST 3 SDK の artwork）を置く。 -->

## 第三者のソフトウェア

TabScoreSync は JUCE（AGPLv3 で利用）でできていて、VST 3 SDK（MIT）、Monocypher（CC0）、Bravura（楽譜の記号の
フォント）と Noto Sans・Noto Serif（SIL Open Font License 1.1）、JUCE に含まれるライブラリを含みます。
スタンドアロン版には、オーディオトラックの音の高さを変えずに速さを変える Signalsmith Stretch と Signalsmith
Linear（MIT）も、Windows のスタンドアロン版には ASIO SDK のヘッダ（GPLv3 で利用）も含まれます。ライセンスの全文
つきの一覧は `THIRD_PARTY_NOTICES.txt` としてインストールされ、**About** にも出ます。

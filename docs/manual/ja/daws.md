# DAW の設定

[目次に戻る](index.md)

このページはプラグインの説明です。スタンドアロン版に DAW は要りません（[スタンドアロン版](standalone.md)）。

<!-- TODO(release prep B): DAW の検証の結果から、確認した DAW とその版、DAW ごとの注意を書く。実際に
     確かめた DAW だけを対応として載せる。 -->

## 動作を確認した DAW

| DAW | 状態 | メモ |
|---|---|---|
| Cakewalk Sonar | 確認済み | 下を参照 |
| Universal Audio LUNA | 確認済み | トラックのインプットモニターをオンにする（下を参照） |
| REAPER（7.86） | 確認済み | 既定の設定のままで、空のトラックでも動く（下を参照） |
| *（ほかの DAW）* | *確認後に追加* | |

一覧にない DAW でも動くことがあります（TabScoreSync は VST3 の標準の再生位置の情報だけを使います）。
結果を教えていただけると助かります（[問い合わせ](support.md)）。

## どの DAW にも共通のこと

### どのトラックに挿すか

TabScoreSync は、**音声を再生・録音するオーディオトラック**のインサートエフェクトとして挿してください
（たとえば録音するギターのトラック）。音声はそのまま通るので、音は変わりません。

### 音のないトラックでカーソルが止まる

DAW によっては、処理を節約するために、再生する音のないトラック（空のトラック、ミュートしたトラック、
停止中のすべてのトラック）のプラグインを動かさなくなります。すると TabScoreSync に再生位置が届かず、
ステータスバーに「Host is not processing audio」と出ます（DAW がまだ一度もプラグインを動かしていないときは、
右側に「No audio from the host: add a clip or turn on input monitoring」と出ます）。避けるには:

- オーディオのクリップや入力のあるトラックに挿す。
- そのトラックの **入力モニタ** をオンにする（DAW がプラグインを動かし続けます）。ただし、トラックの入力
  （マイクなど）の音が聞こえるようになるので、入力を絞るか、ギターの入力を使ってください。
- DAW の設定に、停止中や無音のトラックでもプラグインを動かし続ける項目がないか探す。

### プラグインが一覧に出ない

- TabScoreSync は 64 bit の VST3 プラグインで、`C:\Program Files\Common Files\VST3` に入っています。
  DAW がこのフォルダ（標準の VST3 フォルダ）を探す設定になっているか確かめ、プラグインを再スキャンして
  ください。
- TabScoreSync は VST3 の分類「Fx | Tools」のオーディオエフェクトとして、メーカー名 **Shin-plaster** の下に
  出ます。

### DAW のキーボードショートカット

TabScoreSync のウィンドウをクリックしてもキーボードのフォーカスを取らないので、DAW のショートカット（スペース
キーでの再生・停止など）はそのまま使えます。キーボードを使うのは数値の欄（DAW bar、Offset）に入力して
いる間だけです。Enter か Esc で DAW に戻ります。

## Cakewalk Sonar

<!-- TODO(release prep B): 手順を確かめ、画面の図を足す。 -->

1. オーディオトラックの FX ラックに TabScoreSync を挿します（FX ラックを右クリック > Insert Audio FX >
   VST3 > Shin-plaster > TabScoreSync）。
2. .gp ファイルを開き、基準点を合わせて（[DAW への追従](sync.md)）、再生します。

## Universal Audio LUNA

1. オーディオトラックのインサートに TabScoreSync を挿します。
2. そのトラックの **インプットモニター（Input Monitoring）** をオンにします（LUNA では音のないトラックでプラグインの処理が止まるため、インプットモニターをオンにすることで再生位置に追従します）。
3. .gp ファイルを開き、基準点を合わせて（[DAW への追従](sync.md)）、再生します。

## REAPER

1. オーディオトラックに TabScoreSync を挿します: トラックの **FX** ボタンを押し、**Add FX** の一覧で
   **VST3: TabScoreSync (Shin-plaster)** をダブルクリックします。一覧にないときは、Options > Preferences >
   Plug-ins > VST に `C:\Program Files\Common Files\VST3` が入っているか確かめて、**Re-scan** を押します。
2. .gp ファイルを開き、基準点を合わせて（[DAW への追従](sync.md)）、再生します。

メモ:

- REAPER の既定の設定（**Run FX when stopped** と **Do not process muted tracks** がオン）のままで、クリップの
  ない空のトラック（録音待機と Record monitoring はオフ）でも、ミュートしたトラックでも、カーソルは追従します。
  インプットモニターをオンにする必要はありません。
- FX チェインで TabScoreSync をバイパスすると、カーソルは止まります（プラグインが動かなくなるため）。
- プラグインを **Run as > Dedicated process**（別のプロセス）にすると、TabScoreSync のウィンドウが前にある
  あいだ、DAW のショートカット（スペースキーでの再生・停止など）が効かなくなります。既定の **Automatic** の
  ままにしてください。
- 小節の番号を 0 から数える設定（File > Project settings の **Project start measure**）にすると、REAPER の
  ルーラーの番号は TabScoreSync の番号より 1 小さくなります。**DAW bar** にはルーラーの番号 + 1 を入れるか、
  **Set bar 1** を使ってください（[基準点](sync.md#基準点-楽譜がどこから始まるか)）。

## ほかの DAW

*1.0.0 の DAW の検証の後に書きます。*

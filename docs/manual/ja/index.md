<img src="../../../resources/vst/VST_Compatible_Logo_Steinberg.svg" alt="VST Compatible" width="80" height="51" align="right">

# TabScoreSync ユーザーマニュアル

TabScoreSync は、Guitar Pro 7/8 形式の楽譜（.gp ファイル）をタブ譜と五線譜で表示します。使い方は 2 つあります。

- **DAW プラグインとして**（VST® 3）: 楽譜を DAW の中に表示し、DAW の再生位置とテンポに合わせて、カーソルを
  小節・拍単位で動かします。テンポの変化、リピート、エンディング、ジャンプ（D.S.、D.C.、Coda、Fine）にも
  追従します。プラグインは音を出さず、音声はそのまま通します。
- **スタンドアロン版として**: DAW なしで練習するためのアプリです。自前のトランスポートがあり、数小節の
  くり返し、カウントイン、少しずつ速さを上げる練習ができ、メトロノームのクリックや、`.gp` ファイルに
  埋め込まれたオーディオトラックに合わせて弾けます。

インストーラは両方を入れます。使いたい方を[クイックスタート](quick-start.md)で選んでください。

*このマニュアルには[英語版（English）](../en/index.md)もあります。*

## 目次

**はじめに**

- [インストールとアンインストール](install.md)
- [クイックスタート](quick-start.md)（プラグインとして、スタンドアロン版として）

**DAW プラグインとして使う**

- [プラグイン](plugin.md)
- [DAW の設定](daws.md)
- [DAW への追従（基準点、弱起、オフセット）](sync.md)
- [楽譜をプロジェクトに埋め込む](embed.md)

**スタンドアロン版として使う**

- [スタンドアロン版](standalone.md)（ウィンドウ、トランスポート、テンポ、メトロノーム、キー、オーディオの設定）
- [練習: くり返し、カウントイン、スピードトレーナー](practice.md)
- [オーディオトラック](audio-track.md)

**プラグイン・スタンドアロン共通**

- [楽譜の表示](display.md)（ツールバー、トラック、拡大・縮小、ステータスバー）
- [困ったときは](troubleshooting.md)
- [問い合わせ](support.md)
- [ライセンス、体験版、購入](license.md)
- [リリースノート](release-notes.md)

## 動作環境

- Windows 10 / Windows 11（64 bit）
- プラグインとして使うときは、VST® 3 プラグインを読み込める DAW（ホスト）。動作を確認した DAW は
  [DAW の設定](daws.md)を参照してください。スタンドアロン版に DAW は要りません
- Guitar Pro 7 / 8 の .gp 形式の楽譜。古い形式（Guitar Pro 6 の .gpx、.gp5、.gp4 以前）は開けません。
  Guitar Pro 7 / 8 で開き、.gp 形式で保存し直してください

macOS 版（VST3 と Audio Unit）は今後の版で予定しています。

## プラグインが DAW に追従する仕組み

TabScoreSync は音声を聞いていません。DAW の再生位置を（秒ではなく）小節と拍で読み取り、楽譜の同じ小節・
拍を表示します。そのため、DAW のプロジェクトに入っているテンポの変化や、再生位置のループ・ジャンプにも、
DAW の小節が曲の小節とそろっている限り正確についていきます。楽譜が DAW の何小節目から始まるか（**基準点**）
を指定すれば、あとは自動で追従します。スタンドアロン版にはこの設定は要りません。楽譜を自分で再生します。

---

Guitar Pro は Arobas Music の商標です。TabScoreSync は Arobas Music とは関係がなく、承認も受けていません。
VST® は Steinberg Media Technologies GmbH の登録商標です。

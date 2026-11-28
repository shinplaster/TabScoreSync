<img src="../../../resources/vst/VST_Compatible_Logo_Steinberg.svg" alt="VST Compatible" width="80" height="51" align="right">

# TabScoreSync ユーザーマニュアル

TabScoreSync は、Guitar Pro 7/8 形式の楽譜（.gp ファイル）を DAW の中に表示し、DAW の再生に合わせて
カーソルを小節・拍単位で動かすプラグインです。テンポの変化、リピート、エンディング、ジャンプ（D.S.、
D.C.、Coda、Fine）にも追従します。

TabScoreSync は楽譜を表示するだけのソフトウェアです。プラグインは音を出さず、音声はそのまま通します
（練習向けのスタンドアロン版は、メトロノームのクリックと、`.gp` ファイルに埋め込まれたオーディオトラックを
鳴らします。プラグインはどちらも鳴らしません）。

*このマニュアルには[英語版（English）](../en/index.md)もあります。*

## 目次

1. [インストールとアンインストール](install.md)
2. [クイックスタート](quick-start.md)
3. [DAW への追従（基準点、弱起、オフセット）](sync.md)
4. [DAW の設定](daws.md)
5. [楽譜の表示](display.md)
6. [楽譜をプロジェクトに埋め込む](embed.md)
7. [スタンドアロン版（練習、オーディオトラック）](standalone.md)
8. [困ったときは](troubleshooting.md)
9. [問い合わせ](support.md)
10. [ライセンス、体験版、購入](license.md)
11. [リリースノート](release-notes.md)

## 動作環境

- Windows 10 / Windows 11（64 bit）
- VST® 3 プラグインを読み込める DAW（ホスト）。動作を確認した DAW は [DAW の設定](daws.md)を参照
- Guitar Pro 7 / 8 の .gp 形式の楽譜。古い形式（Guitar Pro 6 の .gpx、.gp5、.gp4 以前）は開けません。
  Guitar Pro 7 / 8 で開き、.gp 形式で保存し直してください

macOS 版（VST3 と Audio Unit）は今後の版で予定しています。

## 仕組み

TabScoreSync は音声を聞いていません。DAW の再生位置を（秒ではなく）小節と拍で読み取り、楽譜の同じ小節・
拍を表示します。そのため、DAW のプロジェクトに入っているテンポの変化や、再生位置のループ・ジャンプにも、
DAW の小節が曲の小節とそろっている限り正確についていきます。楽譜が DAW の何小節目から始まるか（**基準点**）
を指定すれば、あとは自動で追従します。

---

Guitar Pro は Arobas Music の商標です。TabScoreSync は Arobas Music とは関係がなく、承認も受けていません。
VST® は Steinberg Media Technologies GmbH の登録商標です。

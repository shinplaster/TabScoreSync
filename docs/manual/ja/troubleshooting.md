# 困ったときは

[目次に戻る](index.md)

プラグインの問題、両方に共通の問題（ファイルが開けない）、スタンドアロン版の問題、インストーラの問題の順に
並べています。

- **プラグイン**: [DAW にプラグインが出ない](#daw-にプラグインが出ない)、[カーソルが動かない](#カーソルが動かない)、[カーソルが違う小節にいる](#カーソルが違う小節にいる)、[カーソルが少し早い・遅い](#カーソルが少し早い遅い)
- **両方**: [ファイルが開けない](#ファイルが開けない)
- **スタンドアロン版**: [スタンドアロン版の音が遅れる・途切れる](#スタンドアロン版の音が遅れる途切れる)、[楽譜のオーディオトラックが鳴らない](#楽譜のオーディオトラックが鳴らない)
- **インストーラ**: [インストーラが「使用中」と言う](#インストーラが使用中と言う)、[Windows がインストーラを警告する](#windows-がインストーラを警告する)

## DAW にプラグインが出ない

- インストーラで VST3 プラグインを選んだこと、`C:\Program Files\Common Files\VST3\TabScoreSync.vst3` が
  あることを確かめてください。
- DAW で VST3 プラグインを再スキャンしてください。一度失敗したプラグインを覚えている DAW では、そこで
  TabScoreSync をリセットするか有効にし直してください。
- TabScoreSync は 64 bit 専用です。

## カーソルが動かない

ウィンドウの下のステータスバーを見てください。

- **No host transport**: DAW から再生位置がまだ届いていません。一度再生してください。
- **Host is not processing audio**: DAW がプラグインの処理を止めています。たいていはトラックに音がないか、
  停止中のためです。音のあるトラックに挿すか、そのトラックの入力モニタをオンにしてください
  （[詳しく](daws.md#音のないトラックでカーソルが止まる)）。
- **No audio from the host: add a clip or turn on input monitoring**（ステータスバーの右側）: DAW がまだプラグインを
  動かしていません。トラックにオーディオのクリップを置くか、そのトラックの入力モニタをオンにしてください
  （[詳しく](daws.md#音のないトラックでカーソルが止まる)）。
- **Follow paused**: **Follow** をオンにしてください。
- **Waiting for bar 1 (before start)**: 再生位置が基準点の小節より前です。基準点を確かめてください。
- **End of score**: 再生位置が楽譜の終わりより後です。基準点を確かめてください。

カーソルは動くのに表示が動かないときは、自分で表示をスクロールしたためです。**Back to cursor** を押して
ください。

## カーソルが違う小節にいる

- 基準点（「スコアの 1 小節目 = DAW の N 小節目」）を確かめてください
  （[DAW への追従](sync.md#基準点-楽譜がどこから始まるか)）。
- **全体が 1 小節ずれていて、DAW の小節の番号が 0 から始まる**（または番号をずらしてある）: TabScoreSync は、
  DAW のルーラーの表示にかかわらず、タイムラインの最初の小節を 1 小節目として数えます。**Set bar 1** を使うか、
  ずれた分を **DAW bar** の番号に足してください（[詳しく](sync.md#基準点-楽譜がどこから始まるか)）。
- DAW のテンポと拍子が曲と合っているか確かめてください。TabScoreSync は DAW の小節に追従するので、テンポが
  変わる曲は DAW のプロジェクトにも同じテンポの変化が必要です。
- **弱起のある曲で、全体が 1 小節ずれる**: 1 小節目は最初の完全な小節で、弱起は基準点の 1 つ前の DAW の
  小節の終わりに入ります（[詳しく](sync.md#弱起アウフタクトピックアップのある曲)）。
- リピート: **Expand repeats** がオンだと、楽譜の演奏順（リピートやジャンプを展開した順）で追従します。DAW のアレンジが別の順で小節を
  演奏していると、カーソルと音がずれます。
- 「Time signature: DAW x/y, score x/y」の警告は、再生位置で小節の長さが違うことを表します。

## カーソルが少し早い・遅い

**Offset** をミリ秒で調整してください。プラスでカーソルが先に、マイナスで後ろに動きます
（[詳しく](sync.md#表示のオフセット)）。

## ファイルが開けない

ステータスバーのメッセージが理由を示します。

| メッセージ（末尾） | どうするか |
|---|---|
| "this is not a supported .gp file (a GP7/GP8 file is required)" | 古い Guitar Pro（.gpx、.gp5 など）やほかのソフトのファイルです。Guitar Pro 7 / 8 で開いて .gp で保存してください。 |
| "the score data inside the file is not readable" | ファイルが壊れているか、Guitar Pro のファイルではありません。Guitar Pro から保存し直してください。 |
| "the file contains no bars" | 楽譜が空です。 |
| "the file is too large or too complex" | ファイルが TabScoreSync の安全のための上限を超えています（非常に大きな楽譜）。楽譜を分けるか、要らないトラックを消してください。 |
| "out of memory" | ほかのプログラムを閉じるか、小さな楽譜を開いてください。 |
| "File not found: …"（末尾は "Please open it again."） | そのパスにファイルがありません（動かされた、消された、など）。いまある場所から開き直してください。 |
| "Score file not found: …"（末尾は "Showing the copy saved in the project."） | プロジェクトを開いたとき、保存したパスのファイルがありませんでした。プロジェクトに埋め込んだコピーを表示しています。またファイルを使うときは、新しい場所から開き直してください（[楽譜を埋め込む](embed.md)）。 |

## スタンドアロン版の音が遅れる・途切れる

クリックとオーディオトラックは、オーディオの装置のバッファの分だけ遅れます。**Options > Audio/MIDI
Settings…** でバッファサイズを小さくしてください（例 256 サンプル）。音がプツプツ途切れるときは、少し大きく
します。装置の種類は Windows Audio か ASIO がおすすめです（[詳しく](standalone.md#オーディオの設定)）。

## 楽譜のオーディオトラックが鳴らない

練習パネルの **Audio track** の区画に理由が出ます。

| メッセージ | どうするか |
|---|---|
| "Audio needs Tempo: Score" | **Tempo: Score** を選んでください。 |
| "Audio needs Expand repeats" | **Expand repeats** をオンにしてください。 |
| "Audio needs sync points on the play order" | ファイルの同期点が、演奏される小節のどこにも当たりません。そのファイルを作ったソフトで、オーディオの同期点を確かめてください。 |
| "This audio format (AAC / M4A) is not supported yet." | TabScoreSync がまだ読めない形式のオーディオです。対応しているのは WAV と MP3 です。 |
| "This audio format (Ogg) is not supported."（FLAC と AIFF も同じ） | TabScoreSync が鳴らせるのは WAV と MP3 だけです。 |
| "The audio track is not in a format that can be read." / "The audio track cannot be read …" | オーディオが壊れているか、TabScoreSync が読めない種類です。そのファイルを作ったソフトから `.gp` ファイルを保存し直してください。 |
| "The audio track is longer than 30 minutes." | TabScoreSync が鳴らせるオーディオトラックは 30 分までです。 |
| "This audio track is not an embedded file (not supported)" | オーディオが（動画などの）リンクで、`.gp` ファイルの中のファイルではありません。対応していません。 |
| "The audio track needs a license (the trial has ended)" | 体験期間が終わると、オーディオトラックにはライセンスが要ります（[ライセンス、体験版、購入](license.md)）。 |
| "This file has no audio track" | `.gp` ファイルにオーディオが入っていません。 |
| "The audio of this file's audio track is not embedded in it" | オーディオがファイルからリンクされているだけです。そのファイルを作ったソフトでオーディオを `.gp` ファイルに埋め込み、保存し直してください。 |

**Audio track** がオンで、音量が上がっているかも確かめてください（[詳しく](audio-track.md)）。

## インストーラが「使用中」と言う

TabScoreSync を読み込んだ DAW がまだ起動しています。DAW を閉じてから、インストーラの **Back** と **Next** を
押してください。

## Windows がインストーラを警告する

インストーラにまだコード署名がないためです。[インストール](install.md#インストーラにはまだコード署名がありません)
を参照してください。

## それでも解決しないとき

[問い合わせ](support.md)を参照してください。

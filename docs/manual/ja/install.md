# インストールとアンインストール

[目次に戻る](index.md)

## インストール

1. **DAW を閉じます。** DAW が起動していると、プラグインのファイルがつかまれていて置き換えられません。
2. `TabScoreSync-<版>-Windows-x64-Setup.exe` を実行します。管理者権限を求められます（コンピューターの
   すべてのユーザーにインストールします）。
3. インストールするものを選びます（インストーラの画面は英語です）。
   - **VST3 プラグイン**: `C:\Program Files\Common Files\VST3\TabScoreSync.vst3` に入ります。どの VST3
     ホストも探す標準のフォルダです
   - **スタンドアロン版**: `C:\Program Files\TabScoreSync\TabScoreSync.exe` に入り、スタートメニューにも
     登録されます
   - 文書（ライセンス、第三者のソフトウェアの告知、短い README）は必ず `C:\Program Files\TabScoreSync\`
     に入ります
4. DAW を起動します。プラグインの一覧に TabScoreSync が出ないときは、DAW で VST3 プラグインを再スキャン
   してください（[DAW の設定](daws.md)）。

### インストーラにはまだコード署名がありません

TabScoreSync のインストーラにはまだコード署名の証明書が付いていないため、Windows やブラウザが警告を
出します。これは想定どおりの動作です。画面の文言は環境によって少し違うことがあります。

**ダウンロードするとき**（Microsoft Edge）:「一般的にダウンロードされていません」と表示されることが
あります。ダウンロードの一覧でファイルの横の **…**（その他の操作）→ **保存** → **詳細表示** →
**保持する** を選びます。ほかのブラウザにも同じような「保存」「ダウンロードを続ける」の選択肢があります。

**実行するとき**: Windows SmartScreen の「Windows によって PC が保護されました」が表示されます。
**詳細情報** を押し、アプリ名が TabScoreSync のインストーラであることを確かめてから **実行** を押します。

**ファイルを確かめる（任意）**:
[GitHub のリリースのページ](https://github.com/shinplaster/TabScoreSync/releases/latest)に、各ファイルの
SHA-256 のハッシュを載せています（**Assets** の各ファイルの横と、`SHA256SUMS.txt`）。
PowerShell で次のように確かめられます。

```powershell
Get-FileHash .\TabScoreSync-1.0.0-Windows-x64-Setup.exe -Algorithm SHA256
```

表示されたハッシュがリリースのページのものと一致しない場合は、ファイルを実行せず、公式のページから
ダウンロードし直してください。

TabScoreSync は、[問い合わせ](support.md)に載せている公式のページからだけダウンロードしてください。

## 更新

DAW を閉じてから、新しい版のインストーラを実行します。古い版がそのまま置き換わります。DAW のプロジェクト
と設定はそのまま残ります。

インストーラが「TabScoreSync is in use by another application (probably your DAW)」と表示した場合は、
プラグインを読み込んだ DAW がまだ起動しています。DAW を閉じてから、インストーラ（英語）の **Back** と **Next** を
押してやり直してください。

## アンインストール

DAW を閉じてから、Windows の **設定 > アプリ > インストールされているアプリ**（または **コントロール
パネル > プログラムと機能**）で **TabScoreSync** をアンインストールします。

TabScoreSync を使った DAW のプロジェクトには、設定と埋め込んだ楽譜が残ります。あとで TabScoreSync を
インストールし直せば、そのプロジェクトは前と同じようにプラグインつきで開きます。

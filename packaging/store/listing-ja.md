# ストアの説明：日本語 (ja-jp)

## 製品名

MIDDEN

## 短い説明

資料とインタビューから完成した論文まで、すべての引用をたどれます。資料・コード・結論を本文のそばに置き、すべてを自分のパソコンに保存する、人文学のための執筆環境です。

## 説明

MIDDEN は、人文・社会科学の学位論文、論文、書籍のための執筆環境です。長い研究に必要なものを一つのウィンドウにまとめます。書いている章、引用する資料、文字起こしするインタビュー、コードを付ける箇所、そしてそこから導く結論です。インタビューの文字起こしには、独立した無料プログラム whisper.cpp が必要で、MIDDEN がダウンロードを提案します。

プレーンな Markdown で書き、すぐ横でプレビューを確認できます。資料を [@key, p. 45] の形で引用すると、MIDDEN は印刷ページを覚えています。Ctrl を押しながら引用をクリックすると、そのページで PDF が開きます。資料やインタビューの語句を選んで Ctrl+K を押せばコードを付けられ、Ctrl+L を押せば結論の根拠になります。マップは、メモ・資料・結論のつながりを示し、根拠のない結論や互いに矛盾する結論を指摘します。

引用は右クリックでできます。資料の語句を選べばページ番号付きで本文に挿入でき、本文中の引用を選べば MIDDEN が資料からそのページを探します。引用やリンクは入力中に補完されます。英語やロシア語などの文章では、Windows の辞書でスペルを確認できます（Windows にその言語がある場合）。

章ができたら、作品全体を DOCX または ODT に書き出せます。引用にはページ番号が付き、参考文献は選んだ引用スタイルで整えられ、数式は編集できるまま残ります。指導教員に送り、コメントや変更履歴付きで戻ってきたら、MIDDEN がそれを読み込み、本文の該当箇所の横に指摘を一つずつ並べます。

提出の前に、作品全体を確認できます。ページが違う引用、引用元の資料にない語句、参考文献にない出典、行き先のないリンクを MIDDEN が一覧にします。

すべてはあなたのものです。プロジェクトは、テキストファイル、PDF、BibTeX の参考文献が入った普通のフォルダーで、バックアップや同期をしたり、ほかのプログラムで開いたりできます。アカウントもクラウドもテレメトリもなく、MIDDEN はオフラインで動きます。

同梱：書き出し用の pandoc。任意（別途インストールした場合）：LibreOffice（ODT・DOCX・RTF を資料として取り込む）、Tesseract（スキャンした PDF を読み取る）、llama.cpp（ローカルモデルで意味による検索と資料への質問）。

インタビューの録音をウィンドウにドロップすると、お使いのパソコン上で文字起こしされます。これには独立したオープンソースのプログラム whisper.cpp と音声モデルが必要で、初回に MIDDEN が両方のダウンロード（約 580 MB）を提案します。

インターフェースは日本語、英語、ポーランド語、ロシア語、デンマーク語、中国語（簡体字）に対応しています。

MIDDEN は Mozilla Public License 2.0 のオープンソースで、ソースコードは GitHub にあります。ここで購入すると開発を支援でき、署名済みの自動更新を受け取れます。

## このバージョンの新機能

Microsoft Store での最初のリリースです。

## 製品の機能

- Markdown で執筆、プレビュー、数式と LaTeX の図に対応
- ページ番号付きで資料を引用。Ctrl+クリックでそのページの PDF を開く
- 右クリックで引用。ページ番号は自動で入り、わからないページも探せる
- 引用とリンクの入力補完、Windows の辞書によるスペルチェック（言語による）
- 作品全体の確認：違うページ、変わった引用、足りない資料
- PDF に加え、LibreOffice 経由で ODT・DOCX・RTF の文章を取り込み
- Zotero のライブラリーから引用
- インタビューの録音をウィンドウにドロップすると、whisper.cpp でパソコン上で文字起こしされ、コードを付けられます
- 箇所にコードを付け、結論の根拠として集める
- メモ・資料・結論のマップで、抜けや矛盾がわかる
- 資料・インタビュー・章を全文検索、意味による検索も可能
- 作品全体を、引用と参考文献を整えた DOCX または ODT に書き出し
- 査読者のコメントと変更履歴を DOCX から読み込み
- プロジェクトのバージョン履歴。指導教員向けに名前を付けて保存
- 自分で決めるキーボードショートカット、任意の vi モード、文字サイズの変更
- 自分のフォルダーに普通のファイル：アカウント不要、クラウド不要、オフライン

## 検索語

論文執筆; 学術的文章; 質的研究; 引用; インタビュー; 人文学; Markdown

## スクリーンショットの説明

1. 本文の横にプレビューを置いて Markdown で書く。
2. 引用を Ctrl+クリック：資料が印刷ページで開く。
3. 結論と、それを支える箇所。
4. マップ：メモ・資料・結論と、まだ根拠が足りない部分。
5. 資料・インタビュー・章をまとめて検索。
6. 長い夜のためのダークテーマ。
7. 資料から完成した文章までの道のりを示すスタートページ。
8. 引用を選んで右クリックすると、MIDDEN がそのページを見つける。
9. すべてのコマンドとそのキー。どのキーも変更できる。

## その他のシステム要件

Windows 10 バージョン 1809 以降、64 ビット。一部の機能には任意のプログラムが必要です：LibreOffice、whisper.cpp、Tesseract、llama.cpp。

## 著作権および商標情報

© 2026 Black Scrunchie Soft。MIDDEN はオープンソースです（MPL 2.0）。

## 追加のライセンス条項

MIDDEN is licensed to you under the Mozilla Public License 2.0, not under the Standard Application License Terms:
https://github.com/Voyd0Molnar/midden/blob/main/LICENSE

The source code of every version is at https://github.com/Voyd0Molnar/midden/tags (the version is shown in Help > About MIDDEN).

MIDDEN uses Qt under the GNU Lesser General Public License 3.0, and contains other programs and libraries under their own licences. Those licences apply to these parts, and nothing in these terms limits the rights they give you: you may modify the libraries, run MIDDEN with your modified versions, and reverse engineer MIDDEN to debug such modifications. The list of the parts, their licences, their sources and how to replace Qt:
https://github.com/Voyd0Molnar/midden/blob/main/packaging/windows/THIRD-PARTY-NOTICES.txt

MIDDEN is provided "as is", without warranty of any kind, to the extent the law permits.

# SPDX-License-Identifier: MPL-2.0
# Translation table for MIDDEN. Run: python3 tools/i18n_table.py  (fills translations/*.ts)
# Columns: source -> {lang: text}. Plurals are lists in the language's plural-form order.
import xml.etree.ElementTree as ET, sys, os

T = {
"pandoc is not installed. MIDDEN uses it to write DOCX and ODT files.": dict(
  ru="Программа pandoc не установлена. MIDDEN использует её для записи файлов DOCX и ODT.",
  da="pandoc er ikke installeret. MIDDEN bruger det til at skrive DOCX- og ODT-filer.",
  zh_CN="未安装 pandoc。MIDDEN 使用它来写入 DOCX 和 ODT 文件。",
  ja="pandoc がインストールされていません。MIDDEN は DOCX と ODT の書き出しに pandoc を使います。"),
"Cannot create a temporary folder": dict(ru="Не удалось создать временную папку", da="Kan ikke oprette en midlertidig mappe", zh_CN="无法创建临时文件夹", ja="一時フォルダーを作成できません"),
"A LaTeX block could not be typeset and stays as code: %1": dict(ru="Не удалось сверстать блок LaTeX, он останется кодом: %1", da="En LaTeX-blok kunne ikke sættes og forbliver som kode: %1", zh_CN="无法排版 LaTeX 块，保留为代码：%1", ja="LaTeX ブロックを組版できなかったため、コードのまま残します：%1"),
"A LaTeX block could not be read back and stays as code": dict(ru="Не удалось прочитать сверстанный блок LaTeX, он останется кодом", da="En LaTeX-blok kunne ikke læses tilbage og forbliver som kode", zh_CN="无法读取已排版的 LaTeX 块，保留为代码", ja="組版した LaTeX ブロックを読み込めなかったため、コードのまま残します"),
"A LaTeX block image could not be saved": dict(ru="Не удалось сохранить изображение блока LaTeX", da="Billedet af en LaTeX-blok kunne ikke gemmes", zh_CN="无法保存 LaTeX 块图像", ja="LaTeX ブロックの画像を保存できません"),
"Cannot write a temporary file": dict(ru="Не удалось записать временный файл", da="Kan ikke skrive en midlertidig fil", zh_CN="无法写入临时文件", ja="一時ファイルを書き込めません"),
"pandoc failed: %1": dict(ru="Ошибка pandoc: %1", da="pandoc fejlede: %1", zh_CN="pandoc 出错：%1", ja="pandoc のエラー：%1"),
"Could not start %1": dict(ru="Не удалось запустить %1", da="Kunne ikke starte %1", zh_CN="无法启动 %1", ja="%1 を起動できません"),
"No TeX engine found (install tectonic)": dict(ru="TeX-движок не найден (установите tectonic)", da="Ingen TeX-motor fundet (installer tectonic)", zh_CN="未找到 TeX 引擎（请安装 tectonic）", ja="TeX エンジンが見つかりません（tectonic をインストールしてください）"),
"Margins, Interviews, Drafts, Data, Evidence, Notes": dict(ru="Margins, Interviews, Drafts, Data, Evidence, Notes", da="Margins, Interviews, Drafts, Data, Evidence, Notes", zh_CN="Margins, Interviews, Drafts, Data, Evidence, Notes", ja="Margins, Interviews, Drafts, Data, Evidence, Notes"),
"New project…": dict(ru="Новый проект…", da="Nyt projekt…", zh_CN="新建项目…", ja="新しいプロジェクト…"),
"Open project…": dict(ru="Открыть проект…", da="Åbn projekt…", zh_CN="打开项目…", ja="プロジェクトを開く…"),
"Saved %1": dict(ru="Сохранено: %1", da="Gemt: %1", zh_CN="已保存 %1", ja="%1 を保存しました"),
"&File": dict(ru="&Файл", da="&Filer", zh_CN="文件(&F)", ja="ファイル(&F)"),
"&New project…": dict(ru="&Новый проект…", da="&Nyt projekt…", zh_CN="新建项目(&N)…", ja="新しいプロジェクト(&N)…"),
"&Open project…": dict(ru="&Открыть проект…", da="&Åbn projekt…", zh_CN="打开项目(&O)…", ja="プロジェクトを開く(&O)…"),
"New &text…": dict(ru="Новый &текст…", da="Ny &tekst…", zh_CN="新建文本(&T)…", ja="新しいテキスト(&T)…"),
"&Save": dict(ru="&Сохранить", da="&Gem", zh_CN="保存(&S)", ja="保存(&S)"),
"Export to &Word (DOCX)": dict(ru="Экспорт в &Word (DOCX)", da="Eksportér til &Word (DOCX)", zh_CN="导出为 &Word (DOCX)", ja="&Word (DOCX) に書き出す"),
"Export to &OpenDocument (ODT)": dict(ru="Экспорт в &OpenDocument (ODT)", da="Eksportér til &OpenDocument (ODT)", zh_CN="导出为 &OpenDocument (ODT)", ja="&OpenDocument (ODT) に書き出す"),
"Show &exports folder": dict(ru="Показать папку &экспорта", da="Vis &eksportmappen", zh_CN="显示导出文件夹(&E)", ja="書き出しフォルダーを表示(&E)"),
"&Quit": dict(ru="&Выход", da="&Afslut", zh_CN="退出(&Q)", ja="終了(&Q)"),
"&View": dict(ru="&Вид", da="&Vis", zh_CN="视图(&V)", ja="表示(&V)"),
"&Vi mode": dict(ru="Режим &vi", da="&Vi-tilstand", zh_CN="&Vi 模式", ja="&Vi モード"),
"&Monospaced font": dict(ru="&Моноширинный шрифт", da="&Fastbreddeskrift", zh_CN="等宽字体(&M)", ja="等幅フォント(&M)"),
"Project &files": dict(ru="&Файлы проекта", da="Projekt&filer", zh_CN="项目文件(&F)", ja="プロジェクトのファイル(&F)"),
"&Preview": dict(ru="&Предпросмотр", da="&Forhåndsvisning", zh_CN="预览(&P)", ja="プレビュー(&P)"),
"&Help": dict(ru="&Справка", da="&Hjælp", zh_CN="帮助(&H)", ja="ヘルプ(&H)"),
"&About MIDDEN": dict(ru="&О программе MIDDEN", da="&Om MIDDEN", zh_CN="关于 MIDDEN(&A)", ja="MIDDEN について(&A)"),
"Unsaved text": dict(ru="Несохранённый текст", da="Ikke-gemt tekst", zh_CN="未保存的文本", ja="未保存のテキスト"),
"The text could not be saved. Close anyway?": dict(ru="Не удалось сохранить текст. Всё равно закрыть?", da="Teksten kunne ikke gemmes. Luk alligevel?", zh_CN="无法保存文本。仍要关闭吗？", ja="テキストを保存できませんでした。閉じてもよいですか？"),
"Cannot open": dict(ru="Не удалось открыть", da="Kan ikke åbne", zh_CN="无法打开", ja="開けません"),
"Cannot open %1": dict(pl="Nie można otworzyć %1", ru="Не удалось открыть %1", da="Kan ikke åbne %1", zh_CN="无法打开 %1", ja="%1 を開けません"),
"Choose or create an empty folder for the project": dict(ru="Выберите или создайте пустую папку для проекта", da="Vælg eller opret en tom mappe til projektet", zh_CN="选择或创建一个空文件夹作为项目", ja="プロジェクト用の空のフォルダーを選択または作成してください"),
"New project": dict(ru="Новый проект", da="Nyt projekt", zh_CN="新建项目", ja="新しいプロジェクト"),
"Open a project folder": dict(ru="Открыть папку проекта", da="Åbn en projektmappe", zh_CN="打开项目文件夹", ja="プロジェクトフォルダーを開く"),
"Open project": dict(ru="Открыть проект", da="Åbn projekt", zh_CN="打开项目", ja="プロジェクトを開く"),
"This folder has no text/ folder yet. Set it up as a MIDDEN project?": dict(ru="В этой папке ещё нет папки text/. Подготовить её как проект MIDDEN?", da="Denne mappe har endnu ingen text/-mappe. Skal den gøres til et MIDDEN-projekt?", zh_CN="此文件夹还没有 text/ 子文件夹。要将其设置为 MIDDEN 项目吗？", ja="このフォルダーにはまだ text/ フォルダーがありません。MIDDEN プロジェクトとして準備しますか？"),
"New text": dict(ru="Новый текст", da="Ny tekst", zh_CN="新建文本", ja="新しいテキスト"),
"File name (.md for markdown, .txt for plain text):": dict(ru="Имя файла (.md — markdown, .txt — простой текст):", da="Filnavn (.md til markdown, .txt til ren tekst):", zh_CN="文件名（.md 为 Markdown，.txt 为纯文本）：", ja="ファイル名（Markdown は .md、プレーンテキストは .txt）："),
"Not saved": dict(ru="Не сохранено", da="Ikke gemt", zh_CN="未保存", ja="未保存"),
"%1 was removed from disk": dict(ru="Файл %1 удалён с диска", da="%1 er fjernet fra disken", zh_CN="%1 已从磁盘删除", ja="%1 はディスクから削除されました"),
"%1 changed on disk; your version is kept": dict(ru="Файл %1 изменён на диске; ваша версия сохранена", da="%1 er ændret på disken; din version bevares", zh_CN="%1 在磁盘上已更改；保留您的版本", ja="%1 がディスク上で変更されました。編集中の内容を保持します"),
"Reloaded %1 (changed on disk)": dict(ru="Файл %1 перезагружен (изменён на диске)", da="%1 genindlæst (ændret på disken)", zh_CN="已重新载入 %1（磁盘上已更改）", ja="%1 を再読み込みしました（ディスク上で変更）"),
"Exporting…": dict(ru="Экспорт…", da="Eksporterer…", zh_CN="正在导出…", ja="書き出し中…"),
"Export": dict(ru="Экспорт", da="Eksport", zh_CN="导出", ja="書き出し"),
"Exported to %1": dict(ru="Экспортировано в %1", da="Eksporteret til %1", zh_CN="已导出到 %1", ja="%1 に書き出しました"),
"NORMAL": dict(ru="НОРМАЛЬНЫЙ", da="NORMAL", zh_CN="普通", ja="ノーマル"),
"INSERT": dict(ru="ВСТАВКА", da="INDSÆT", zh_CN="插入", ja="挿入"),
"VISUAL": dict(ru="ВИЗУАЛЬНЫЙ", da="VISUEL", zh_CN="可视", ja="ビジュアル"),
"V-LINE": dict(ru="ВИЗ. СТРОКИ", da="V-LINJE", zh_CN="可视行", ja="ビジュアル行"),
"COMMAND": dict(ru="КОМАНДА", da="KOMMANDO", zh_CN="命令", ja="コマンド"),
"%n word(s)": dict(en=["%n word","%n words"], ru=["%n слово","%n слова","%n слов"], da=["%n ord","%n ord"], zh_CN=["%n 词"], ja=["%n 語"]),
"Editing": dict(ru="Правка", da="Redigerer", zh_CN="编辑中", ja="編集中"),
"Saved": dict(ru="Сохранено", da="Gemt", zh_CN="已保存", ja="保存済み"),
"pandoc: %1<br/>TeX engine: %2": dict(ru="pandoc: %1<br/>TeX-движок: %2", da="pandoc: %1<br/>TeX-motor: %2", zh_CN="pandoc：%1<br/>TeX 引擎：%2", ja="pandoc：%1<br/>TeX エンジン：%2"),
"not found": dict(ru="не найден", da="ikke fundet", zh_CN="未找到", ja="見つかりません"),
"About MIDDEN": dict(ru="О программе MIDDEN", da="Om MIDDEN", zh_CN="关于 MIDDEN", ja="MIDDEN について"),
"<h3>MIDDEN %1</h3><p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>A writing environment for the humanities.</p><p>Licensed under the Mozilla Public License 2.0. The vi mode is MIT-licensed.<br/>Uses Qt (LGPL 3), KSyntaxHighlighting (MIT), md4c (MIT) and MicroTeX (MIT).</p><p>%2</p>": dict(
  ru="<h3>MIDDEN %1</h3><p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>Среда для письма в гуманитарных науках.</p><p>Лицензия Mozilla Public License 2.0. Режим vi — под лицензией MIT.<br/>Использует Qt (LGPL 3), KSyntaxHighlighting (MIT), md4c (MIT) и MicroTeX (MIT).</p><p>%2</p>",
  da="<h3>MIDDEN %1</h3><p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>Et skrivemiljø til humaniora.</p><p>Licenseret under Mozilla Public License 2.0. Vi-tilstanden er MIT-licenseret.<br/>Bruger Qt (LGPL 3), KSyntaxHighlighting (MIT), md4c (MIT) og MicroTeX (MIT).</p><p>%2</p>",
  zh_CN="<h3>MIDDEN %1</h3><p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>面向人文学科的写作环境。</p><p>采用 Mozilla Public License 2.0 许可。Vi 模式采用 MIT 许可。<br/>使用 Qt (LGPL 3)、KSyntaxHighlighting (MIT)、md4c (MIT) 和 MicroTeX (MIT)。</p><p>%2</p>",
  ja="<h3>MIDDEN %1</h3><p>Margins, Interviews, Drafts, Data, Evidence, Notes.<br/>人文学のための執筆環境。</p><p>Mozilla Public License 2.0 で提供されます。Vi モードは MIT ライセンスです。<br/>Qt (LGPL 3)、KSyntaxHighlighting (MIT)、md4c (MIT)、MicroTeX (MIT) を使用しています。</p><p>%2</p>"),
"Typesetting LaTeX…": dict(ru="Вёрстка LaTeX…", da="Sætter LaTeX…", zh_CN="正在排版 LaTeX…", ja="LaTeX を組版中…"),
"LaTeX error: %1": dict(ru="Ошибка LaTeX: %1", da="LaTeX-fejl: %1", zh_CN="LaTeX 错误：%1", ja="LaTeX エラー：%1"),
"LaTeX blocks need tectonic or pdflatex installed.": dict(ru="Для блоков LaTeX нужен установленный tectonic или pdflatex.", da="LaTeX-blokke kræver, at tectonic eller pdflatex er installeret.", zh_CN="LaTeX 块需要安装 tectonic 或 pdflatex。", ja="LaTeX ブロックには tectonic または pdflatex のインストールが必要です。"),
"Cannot create the folder %1": dict(ru="Не удалось создать папку %1", da="Kan ikke oprette mappen %1", zh_CN="无法创建文件夹 %1", ja="フォルダー %1 を作成できません"),
"Cannot create %1": dict(pl="Nie można utworzyć %1", ru="Не удалось создать %1", da="Kan ikke oprette %1", zh_CN="无法创建 %1", ja="%1 を作成できません"),
"Invalid file name": dict(ru="Недопустимое имя файла", da="Ugyldigt filnavn", zh_CN="文件名无效", ja="無効なファイル名です"),
"Use a .md or .txt file name": dict(ru="Используйте имя файла с расширением .md или .txt", da="Brug et filnavn med .md eller .txt", zh_CN="请使用 .md 或 .txt 文件名", ja=".md または .txt のファイル名を使ってください"),
"%1 already exists": dict(ru="%1 уже существует", da="%1 findes allerede", zh_CN="%1 已存在", ja="%1 はすでに存在します"),
"No previous search pattern": dict(ru="Нет предыдущего шаблона поиска", da="Intet tidligere søgemønster", zh_CN="没有上一个搜索模式", ja="前回の検索パターンがありません"),
"Pattern not found: %1": dict(ru="Шаблон не найден: %1", da="Mønster ikke fundet: %1", zh_CN="未找到模式：%1", ja="パターンが見つかりません：%1"),
"%n substitution(s)": dict(en=["%n substitution","%n substitutions"], pl=["%n zamiana","%n zamiany","%n zamian"], ru=["%n замена","%n замены","%n замен"], da=["%n erstatning","%n erstatninger"], zh_CN=["%n 处替换"], ja=["%n 件置換"]),
"Not an editor command: %1": dict(ru="Неизвестная команда: %1", da="Ikke en editorkommando: %1", zh_CN="不是编辑器命令：%1", ja="エディターのコマンドではありません：%1"),
"Search hit the end, continuing at the top": dict(ru="Достигнут конец, поиск продолжен с начала", da="Søgningen nåede slutningen, fortsætter fra toppen", zh_CN="已搜索到末尾，从开头继续", ja="末尾に達したので先頭から続けます"),
"Search hit the top, continuing at the end": dict(ru="Достигнуто начало, поиск продолжен с конца", da="Søgningen nåede toppen, fortsætter fra slutningen", zh_CN="已搜索到开头，从末尾继续", ja="先頭に達したので末尾から続けます"),
"&Theme": dict(pl="&Motyw", ru="&Тема", da="&Tema", zh_CN="主题(&T)", ja="テーマ(&T)"),
"&Language": dict(pl="&Język", ru="&Язык", da="&Sprog", zh_CN="语言(&L)", ja="言語(&L)"),
"System": dict(pl="Systemowy", ru="Системный", da="System", zh_CN="跟随系统", ja="システム"),
"My theme (theme.json)": dict(pl="Mój motyw (theme.json)", ru="Моя тема (theme.json)", da="Mit tema (theme.json)", zh_CN="我的主题 (theme.json)", ja="マイテーマ (theme.json)"),
"Theme": dict(pl="Motyw", ru="Тема", da="Tema", zh_CN="主题", ja="テーマ"),
"Edit theme.json…": dict(pl="Edytuj theme.json…", ru="Изменить theme.json…", da="Redigér theme.json…", zh_CN="编辑 theme.json…", ja="theme.json を編集…"),
"Reload theme": dict(pl="Wczytaj motyw ponownie", ru="Перезагрузить тему", da="Genindlæs tema", zh_CN="重新载入主题", ja="テーマを再読み込み"),
"Language": dict(pl="Język", ru="Язык", da="Sprog", zh_CN="语言", ja="言語"),
"The new language will be used after MIDDEN restarts.": dict(pl="Nowy język zacznie obowiązywać po ponownym uruchomieniu MIDDEN.", ru="Новый язык будет применён после перезапуска MIDDEN.", da="Det nye sprog bruges, når MIDDEN genstartes.", zh_CN="新语言将在重新启动 MIDDEN 后生效。", ja="新しい言語は MIDDEN の再起動後に反映されます。"),
"Cannot open %1": dict(pl="Nie można otworzyć %1", ru="Не удалось открыть %1", da="Kan ikke åbne %1", zh_CN="无法打开 %1", ja="%1 を開けません"),
"theme.json is not valid JSON: %1": dict(pl="theme.json nie jest poprawnym plikiem JSON: %1", ru="theme.json не является корректным JSON: %1", da="theme.json er ikke gyldig JSON: %1", zh_CN="theme.json 不是有效的 JSON：%1", ja="theme.json は有効な JSON ではありません：%1"),
'theme.json has no "exampleColors" object': dict(pl='theme.json nie zawiera obiektu "exampleColors"', ru='В theme.json нет объекта "exampleColors"', da='theme.json har intet "exampleColors"-objekt', zh_CN='theme.json 中没有 "exampleColors" 对象', ja='theme.json に "exampleColors" オブジェクトがありません'),
"Unknown theme: %1": dict(pl="Nieznany motyw: %1", ru="Неизвестная тема: %1", da="Ukendt tema: %1", zh_CN="未知主题：%1", ja="不明なテーマ：%1"),
}

root = os.path.join(os.path.dirname(__file__), '..', 'translations')
langs = ['pl', 'en', 'ru', 'da', 'zh_CN', 'ja']
missing = []
for lang in langs:
    path = os.path.join(root, f'midden_{lang}.ts')
    tree = ET.parse(path)
    for m in tree.iter('message'):
        src = m.find('source').text
        tr = m.find('translation')
        entry = T.get(src, {})
        value = entry.get(lang)
        if value is None and lang == 'en':
            value = src
        if value is None:
            if tr.get('type') == 'unfinished':
                missing.append((lang, src))
            continue
        if m.get('numerus') == 'yes':
            if isinstance(value, str):
                value = [value]
            for c in list(tr):
                tr.remove(c)
            tr.text = None
            for form in value:
                ET.SubElement(tr, 'numerusform').text = form
        else:
            tr.text = value
        tr.attrib.pop('type', None)
    tree.write(path, encoding='utf-8', xml_declaration=True)
    with open(path, encoding='utf-8') as f:
        text = f.read()
    if '<!DOCTYPE TS>' not in text:
        text = text.replace("?>\n", "?>\n<!DOCTYPE TS>\n", 1)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
if missing:
    print('missing:', missing)
    sys.exit(1)
print('ok')

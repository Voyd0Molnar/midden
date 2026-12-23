# 应用商店说明：简体中文 (zh-cn)

## 产品名称

MIDDEN

## 简短说明

从资料和访谈到完成的论文，每一处引文都可追溯。一款面向人文学科的写作环境，把资料、编码和结论放在正文旁边，全部保存在你自己的电脑上。

## 说明

MIDDEN 是为人文与社会科学的学位论文、文章和书籍打造的写作环境。一项长期研究所需的一切都在同一个窗口里：你正在写的章节、你引用的资料、你转写的访谈、你编码的段落，以及你从中得出的结论。转写访谈需要 whisper.cpp，这是一个独立的免费程序，MIDDEN 会提供下载选项。

用纯 Markdown 写作，旁边实时预览。以 [@key, p. 45] 的形式引用资料，MIDDEN 会记住印刷页码：按住 Ctrl 点击引文，PDF 就在那一页打开。在资料或访谈中选中文字，按 Ctrl+K 进行编码，或按 Ctrl+L 将其作为某个结论的证据。关系图展示笔记、资料和结论之间的联系，并指出缺少证据的结论或相互矛盾的结论。

右键即可引用：在资料中选中文字，连同页码一起插入正文；或在正文中选中一段引文，让 MIDDEN 在资料中找到它的页码。输入时会自动补全引文标记和链接。对于英语、俄语、波兰语等语言的文本，还可用 Windows 自带的词典检查拼写（需要 Windows 装有该语言）。

章节完成后，把整部作品导出为 DOCX 或 ODT：引文带上页码，参考文献按你的引文格式排好，公式仍可编辑。发给导师；带着批注和修订返回后，MIDDEN 会读回这些内容，并把每条意见列在它在正文中的位置旁边。

交稿之前，先做一次全文检查：MIDDEN 会列出页码有误的引文、在所引资料中找不到的文字、参考文献中缺少的条目，以及无效的链接。

一切都属于你。项目就是一个普通文件夹，里面是文本文件、PDF 和 BibTeX 参考文献，你可以备份、同步，也可以用其他程序打开。无需账户，没有云端，没有遥测；MIDDEN 离线即可使用。

内含：用于导出的 pandoc。可选（需另行安装）：LibreOffice（将 ODT、DOCX、RTF 导入为资料）、Tesseract（识别扫描版 PDF）、llama.cpp（使用本地模型按语义搜索并向资料提问）。

将访谈录音拖放到窗口中，即可在本机转写。这需要 whisper.cpp（一个独立的开源程序）和一个语音模型：首次使用时，MIDDEN 会提供下载两者的选项（约 580 MB）。

界面语言：简体中文、英语、波兰语、俄语、丹麦语和日语。

MIDDEN 是采用 Mozilla Public License 2.0 的开源软件，源代码在 GitHub 上。在这里购买即支持它的开发，并获得已签名的自动更新。

## 此版本的新增内容

首次在 Microsoft Store 发布。

## 产品功能

- 用 Markdown 写作，实时预览，支持公式和 LaTeX 绘图
- 带页码引用资料；按住 Ctrl 点击即在该页打开 PDF
- 右键引用：页码自动附上，或由程序替你找到
- 输入时补全引文和链接；用 Windows 词典检查拼写（视语言而定）
- 全文检查：错误的页码、被改动的引文、缺失的资料
- 导入 PDF，并通过 LibreOffice 导入 ODT、DOCX 和 RTF 文本
- 从 Zotero 文献库中引用
- 将访谈录音拖放到窗口中，即用 whisper.cpp 在本机转写，随后可进行编码
- 为段落编码，并将其收集为结论的证据
- 笔记、资料和结论的关系图，显示缺口与矛盾
- 在资料、访谈和章节中全文搜索，也可按语义搜索
- 将整部作品导出为 DOCX 或 ODT，引文和参考文献已排版
- 从 DOCX 读回审阅者的批注和修订
- 项目版本历史，可为导师命名版本
- 自定义键盘快捷键，可选 vi 模式，文字大小可调
- 普通文件存放在你自己的文件夹中：无账户、无云端、无需联网

## 搜索词

论文写作; 学术写作; 质性研究; 引文; 访谈; 人文学科; Markdown

## 屏幕截图说明

1. 用 Markdown 写作，预览就在正文旁边。
2. 按住 Ctrl 点击引文：资料在印刷页码处打开。
3. 结论及支持它们的段落。
4. 关系图：笔记、资料和结论，以及仍缺少证据的地方。
5. 同时搜索资料、访谈和章节。
6. 适合深夜写作的深色主题。
7. 起始页展示从资料到成文的全过程。
8. 选中引文，点击右键，MIDDEN 就会找到它的页码。
9. 所有命令及其快捷键，每一个都可以更改。

## 其他系统要求

Windows 10 1809 或更高版本，64 位。部分功能需要可选程序：LibreOffice、whisper.cpp、Tesseract、llama.cpp。

## 版权和商标信息

© 2026 Black Scrunchie Soft。MIDDEN 是开源软件（MPL 2.0）。

## 附加许可条款

MIDDEN is licensed to you under the Mozilla Public License 2.0, not under the Standard Application License Terms:
https://github.com/Voyd0Molnar/midden/blob/main/LICENSE

The source code of every version is at https://github.com/Voyd0Molnar/midden/tags (the version is shown in Help > About MIDDEN).

MIDDEN uses Qt under the GNU Lesser General Public License 3.0, and contains other programs and libraries under their own licences. Those licences apply to these parts, and nothing in these terms limits the rights they give you: you may modify the libraries, run MIDDEN with your modified versions, and reverse engineer MIDDEN to debug such modifications. The list of the parts, their licences, their sources and how to replace Qt:
https://github.com/Voyd0Molnar/midden/blob/main/packaging/windows/THIRD-PARTY-NOTICES.txt

MIDDEN is provided "as is", without warranty of any kind, to the extent the law permits.

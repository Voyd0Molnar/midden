# Notes for certification (Partner Center)

Two fields of the submission take text from here: the restricted
capability justification on the Submission options page, and the notes for
certification on the Packages page.

## Restricted capability: runFullTrust

> MIDDEN is a desktop writing environment for theses and research in the
> humanities (Qt/C++, Win32). It needs full trust because it:
>
> 1. runs separate programs on the user's request: pandoc (shipped in the
>    package, bin\tools\pandoc.exe) to export DOCX/ODT and to read
>    reviewers' comments and tracked changes from DOCX files; when the
>    user has installed them, LibreOffice (to convert ODT/DOCX/RTF sources to
>    PDF) and Tesseract (OCR for scanned PDFs); and whisper.cpp (to
>    transcribe interview recordings on the computer), which the user either
>    has or lets MIDDEN download (see the notes for certification);
> 2. works on project folders the user chooses anywhere on their drives:
>    plain Markdown, PDF and BibTeX files that the user keeps with their own
>    backups and version control and opens again in later sessions;
> 3. keeps an optional version history of a project, inside the project
>    folder.
>
> It installs no services or drivers, changes no system settings, starts
> nothing at sign-in, and connects to the network only when the user asks:
> to their own Zotero on 127.0.0.1, to download a transcription or search
> model from huggingface.co and the whisper.cpp program from github.com, or
> to a local llama.cpp server on 127.0.0.1.

## Notes for certification

> How to test: start MIDDEN and click "Try the example project" on the
> welcome screen (or Help > Open the example project). It copies a short
> project on a public-domain classic of philosophy into Documents\MIDDEN
> and opens it; with the interface in English it is J. S. Mill, On Liberty,
> chapter II (each of the six interface languages has its own).
>
> - Writing: the middle pane is the text (Markdown); the right pane shows
>   the preview. Ctrl+click a quotation such as [@mill1859, p. 1] to open
>   the source PDF at that page.
> - Sources, Coding, Conclusions, Map: the tiles above the panes walk
>   through them; select words in the source and press Ctrl+K to code them.
> - Export: the Export tile (or File) > Export the whole work to DOCX. The file appears in the
>   project's export folder with the quotations and a bibliography (pandoc
>   is in the package).
> - Spelling: misspelled words are underlined with the dictionaries of
>   Windows, in the language of the project's text; when Windows does not
>   have that language, the status bar says so. Right-click a word for
>   suggestions.
> - Remarks: Export > Read remarks from a reviewed DOCX takes back a DOCX
>   with comments or tracked changes.
>
> Optional features need programs that are not in the package and are
> named in the app where they are used: LibreOffice (importing ODT/DOCX/RTF
> as sources), Tesseract (OCR), llama.cpp (questions in Search). Without them
> MIDDEN says what is missing and everything else works.
>
> Transcribing interviews needs whisper.cpp, an open-source program (MIT
> licence), and a speech model. The first time a recording is added, a window
> explains this and offers to download both, about 580 MB; nothing is
> downloaded unless the user presses the button. The program is one fixed
> release from github.com/ggml-org/whisper.cpp; MIDDEN compares its SHA-256
> with the value built into the app and refuses any other file. It is kept in
> MIDDEN's own data folder, runs only while a recording is transcribed, and
> changes nothing in MIDDEN itself. The listing says so. To test: drop a
> sound file on the window and press "Download both".
>
> No account, no sign-in, no purchases inside the app, no network access
> needed to test anything but transcription.

## Certification kit

`tools\windows\run-wack.ps1` on the test-signed package 0.3.2.0 (24 December 2026):
overall PASS. The one optional test that reports is "Blocked executables":
Qt's libraries (with the software OpenGL one), the Windows platform plugin and
pandoc can start processes
(CreateProcessW, ShellExecute), which MIDDEN does to run pandoc and the
optional programs above; the two hits in avcodec-61.dll and
d3dcompiler_47.dll are byte sequences, not calls.

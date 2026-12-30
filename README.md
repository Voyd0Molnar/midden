# MIDDEN

**M**argins, **I**nterviews, **D**rafts, **D**ata, **E**vidence, **N**otes —
a local-first writing environment for the humanities.

**Get it:** [Microsoft Store](https://apps.microsoft.com/detail/9P4XW3K04D5S) (Windows) ·
[Releases](https://github.com/Voyd0Molnar/midden/releases/latest) (Linux, macOS)

<img src="docs/screenshots/start.png" alt="The start page: the way from a source to a finished text">

<table>
<tr>
<td width="50%"><img src="docs/screenshots/source.png" alt="A quotation in the text and its page in the PDF"><br>Ctrl+click a citation: the source opens at the page.</td>
<td width="50%"><img src="docs/screenshots/menu.png" alt="The right-click menu on a selected quotation"><br>Select a quotation, and MIDDEN finds its page.</td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/conclusions.png" alt="A conclusion with its evidence and relations"><br>Conclusions with the passages behind them.</td>
<td width="50%"><img src="docs/screenshots/map.png" alt="The map of notes, sources and conclusions"><br>The map: what is connected, and what still needs evidence.</td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/search.png" alt="Search results from sources and conclusions"><br>Search the sources, interviews and chapters at once.</td>
<td width="50%"><img src="docs/screenshots/dark.png" alt="The writing pane and the preview in a dark theme"><br>One of the 20 themes, for long evenings.</td>
</tr>
</table>

Stage 1 (this release):

- a project is a plain folder: `text/` (your .md and .txt files), `sources/`, `export/`;
  `.midden/` holds caches that can always be rebuilt
- a writing pane for Markdown or plain text, with an optional **vi mode**
  (our own implementation, MIT-licensed, in `src/vimode/`)
- a live preview on the right: math (`$…$`, `$$…$$`) rendered natively with MicroTeX,
  and ` ```latex ` blocks typeset by a real TeX engine (tectonic or pdflatex) —
  syntax trees, Fitch proofs, Spencer-Brown's marks, anything LaTeX can draw
- export to DOCX and ODT through pandoc (math stays editable, LaTeX blocks become images)
- autosave, reload when a file changes on disk

Stage 2 — text sources:

- *Project → Import a source*: a PDF is copied is copied to `sources/<key>.pdf` and its text
  goes to `sources/<key>.txt` (pages separated by form feeds); pages without a text layer
  are read with Tesseract when it is installed
- *Project → Import a source* takes ODT, DOCX, RTF and plain text as well: LibreOffice prints
  them to PDF first, and from there they are sources like any other
- citations in pandoc syntax, `[@key, s. 45]`, with keys from `bibliography.bib` and
  `zotero.bib`; unknown keys are underlined
- Zotero: *Project → Cite from Zotero* (Ctrl+Shift+B) searches the library through Zotero 7's
  local API (Settings → Advanced → "Allow other applications on this computer to communicate
  with Zotero"), puts `[@key]` at the cursor and copies the entry into `bibliography.bib`
  once. With Better BibTeX, point its auto-export at `zotero.bib` in the project — not at
  `bibliography.bib`, which MIDDEN writes to; an entry in `bibliography.bib` wins over one
  with the same key in `zotero.bib`
- remarks from a reviewed copy: export to Word, send it, and when it comes back with comments
  or tracked changes, *File → Read remarks from a reviewed DOCX…* (needs pandoc) turns each
  one into an item to tick off in the *Remarks* tab. Clicking one selects its place in the
  chapter (found by the words around it, whatever the citations look like in Word); a
  suggested insertion or deletion is applied with *Apply*, undoable with Ctrl+Z. Reading the
  same file again keeps what was already done
- Ctrl+click a citation (or click it in the preview) to open the printed page in the
  Source panel with the quoted words highlighted; the page shift between PDF and print is
  set on import
- fragments: select text in the source's Text view → *New fragment*; insert a fragment as a
  quotation with its citation from the Sources tab
- exports format citations and the bibliography with pandoc's citeproc, in the project's text
  language; put a `style.csl` in the project (*Project → Citation style*) for another style
- structured data lives in `project.sql`: plain text, one row per line, sorted, so it diffs
  well in git; `.midden/index.sqlite` is rebuilt from it on every open

Notes and the map:

- link notes with `[[name]]`, `[[name|shown text]]` or `[[folder/name#heading]]`; Ctrl+click
  in the editor or click in the preview to follow a link — a note that does not exist yet is
  created in `text/`; exports keep only the shown text
- the *Map* tab in the side panel draws notes, their links and the sources they cite
  (squares); *Local* shows the open note two steps out, *All* the whole project. Drag nodes,
  scroll to zoom, hover to see a note's neighbours, click to open, double-click the
  background to fit

Stage 3 — interviews and coding:

- **drop a recording on the window and it is transcribed** — sound or video, one or many
  (opus, mp3, m4a, wav, flac, wma, amr, mp4, mkv…). It is copied to `sources/<key>.<ext>`, the
  spoken language is recognised, and the text appears when it is ready; several recordings wait
  their turn. With no project open they go to a project of their own in `Documents/MIDDEN`.
  All of it happens **on this computer** with whisper.cpp, in the background; nothing is sent
  anywhere. The names of the dropped files stay in `private/`, as they often are people's names
- the first time one window helps with the two things that are needed: the whisper.cpp program
  (on Windows MIDDEN downloads it with the model in one click; elsewhere a command to paste or
  the page to download it from) and a speech model, chosen for the free
  memory. When both are there the waiting transcription begins by itself. *Interview → Speech
  models…* has 18 models to choose from, from 32 MB to 3 GB (`large-v3-turbo-q5_0`, 574 MB, is
  recommended). Without them you type the transcript while listening
- *Interview → Add interview…* asks for the key, pseudonym, language, speakers and model first;
  *Name, language and speakers…* in the menu of an interview changes them later
- the transcript is `sources/<key>.txt`, one line per turn: `[00:12:34.5 Anna] text`. Correct
  it in the main editor with the player above it: F9 (or Ctrl+Space) play/pause, F7 / F8
  five seconds back / forward, Ctrl+click a word to play from it, Ctrl+Return starts a new line at the playing
  moment, Alt+1…9 set the line's speaker. Word times from whisper (`<key>.words.json`) keep
  Ctrl+click accurate after corrections
- coding: select words in a transcript (or in a PDF source's text) and press Ctrl+K; type to
  pick a code or create one. The *Codes* tab shows the code tree with every coded passage;
  coloured bars beside the transcript show what is coded. Coded passages follow the text
  when you correct it
- cite a moment as `[@W03 12:34]`; Ctrl+click opens that moment beside your text. Exports
  write it as *(Anna, 12:34)* with the pseudonym given on import, and
  *Interview → Pseudonyms for export…* (`private/pseudonyms.txt`, kept out of git) replaces
  real names everywhere in the exported text
- not yet: telling speakers apart by voice (planned with a local model); for now speakers are
  set by hand

Conclusions (*Conclusions* tab on the right, Ctrl+3):

- select words in a source or a transcript and press Ctrl+L: the passage becomes evidence for
  a conclusion; type to pick one or write a new one. The fragment menus in *Sources* and
  *Codes* do the same
- refer to a conclusion in your text as `[[w/slug]]` (or `[[w/slug|shown text]]`); Ctrl+Shift+L
  inserts any conclusion or fragment by typing. The tooltip shows the conclusion and its
  evidence; Ctrl+click shows it on the map
- the map draws conclusions as boxes with the number of fragments behind each and their
  relations: *supports*, *premise*, *specifies*, *contradicts*. Shift+drag from one box to
  another relates them; dragging a box places it for good. The paragraph at the cursor lights
  up the conclusions it uses
- work checks on the map: dashed boxes are not used in any text yet, a red "!" has no
  fragment and nothing supporting it, a red "?" marks a contradiction no text discusses.
  The counters above the map step through each kind
- export drops the `[[w/…]]` markers (a shown text stays). With *Conclusions → Export
  footnotes with the evidence* each marker becomes a footnote, *See (Anna, 1:08)*, citing the
  conclusion's fragments

Spelling (*Edit → Check spelling*):

- misspelled words are underlined in the language of the project's texts (*Project → Text
  language*); a right click offers corrections. Citations, code, math, links and quotations
  followed by a citation are left alone: a source is quoted as it was written
- the dictionaries are the system's: Hunspell on Linux and the BSDs (packages such as `hunspell-pl`
  or `hunspell-en_gb`), the system's own checker on Windows and macOS. Nothing is sent anywhere
- *Add to the project's dictionary* keeps names and terms in `dictionary.txt`, one per line, in
  the project folder

A right click on selected words:

- in the text, *Give the page* finds the words in the sources and writes the citation after them,
  or the time in the recording for an interview; on a citation that is there already it checks the
  page and corrects it. The words can also start a conclusion, a search, or a link to a note
- in a source, *Quote in the text* puts them at the cursor with their page; they can be coded, made
  evidence for a conclusion, or copied together with the citation

Writing and checking:

- `@` offers the sources (found by key, author or title) and `[[` the notes and conclusions;
  arrows choose, Enter or Tab writes, Esc closes
- *File → Check the whole work* (Ctrl+Shift+K) compares every quotation in the chapters with its
  source and lists wrong or missing pages, longer quotations without a source, citations that are
  not in the bibliography and links that lead nowhere. A click shows the place; where MIDDEN knows
  the page it can write it. Words not found in the source are listed last: they were changed, or
  are your own translation
- a PDF, a document or a recording dropped on the window is imported, a project folder is opened
- Ctrl and + or − (or the mouse wheel) change the size of the text, Ctrl+0 brings it back

Search and asking the sources (*Search* tab on the left, Ctrl+Shift+F):

- every source text, transcript, text and conclusion is indexed in `.midden/search.db` (SQLite
  FTS5). Words are reduced to their stem with Snowball, so *pracy*, *pracą* and *praca* find each
  other; diacritics may be left out; `"quotation marks"` find a phrase. Chinese and Japanese are
  indexed by pairs of characters. A result opens the PDF page or the moment of the recording
- *By meaning* also finds passages that say the same in other words, with a local embedding model
- *Ask the sources* (Ctrl+Shift+A, or Enter after a question mark): a local model reads the
  passages found for the question and may only point at words in them. MIDDEN looks each pointer
  up in the passage and shows the words from the source file; anything not there is left out and
  counted. A quotation found this way becomes evidence for a conclusion or a citation in the text
- the models run on this computer with llama.cpp (`llama-server`); *Search → Language models…*
  downloads one once for all projects: Qwen3-Embedding 0.6B for meaning, Ministral 3 8B / 3B,
  Inkling 2 Mini or Qwen3 4B for pointing at fragments. There is no online option

Version history (*Versions* menu, optional):

- *Keep version history* turns it on for the project: an ordinary local git repository in
  the project folder, kept with libgit2 (no git program, no server). Texts, transcripts,
  `project.sql` and the bibliography are kept; recordings, PDFs, exports and `private/`
  stay plain files outside it
- a version is saved every ten minutes when something changed, when the project closes,
  and on *Save version…* (Ctrl+Alt+S) with a few words of description
- *Version history…* (Ctrl+Alt+H) compares a file with any version word by word; a
  changed paragraph, or the whole file, is taken back as one edit that Ctrl+Z undoes
- *Mark this version…* names a version ("For the supervisor, chapter 2"); *Variants* keep
  separate copies of the texts to try another version of a chapter. Variants are never
  merged automatically: take a whole file or single paragraphs over in the history window
- turned off, the history stays in the folder; opened in a terminal it is a normal git
  repository

For Fitch-style proofs use a TeX Live package such as `lplfitch` (`fitch.sty` is not in TeX Live).
- 20 colour themes plus your own `theme.json` (same format as B.LAIR_QT)
- interface in Polish, English, Russian, Danish, Simplified Chinese and Japanese

## Building

Requirements: Qt ≥ 6.5 (Widgets, Pdf, PdfWidgets, Sql with SQLite, Concurrent, Multimedia, Network, LinguistTools), KF6 SyntaxHighlighting,
md4c, tinyxml2, the Snowball stemmers (`libstemmer`; 3.1 or newer has the Polish one, with older
ones Polish searches match the beginnings of words), libgit2, Hunspell (not on Windows and macOS), CMake, Ninja.

```bash
git submodule update --init
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
QT_QPA_PLATFORM=offscreen ctest --test-dir build
```

Optional programs, found at run time:

- `pandoc` — DOCX/ODT export
- `tectonic` (preferred) or `pdflatex` — LaTeX blocks in the preview and in exports
  (tectonic downloads its packages on first use, which can take a few minutes)
- LibreOffice (`soffice`) — sources in ODT, DOCX, RTF or plain text: they are printed to PDF
  on import, so citations get the pages of a real printout
- `tesseract` with language data (e.g. `tesseract-data-pol`) — OCR of scanned PDFs
- `whisper-cli` from whisper.cpp — transcription of interviews; `ffmpeg` — reading recordings
  in any format; without it Qt's own decoder is tried (set `MIDDEN_WHISPER` to use a whisper-cli elsewhere)
- `llama-server` from llama.cpp — searching by meaning and asking the sources
  (`MIDDEN_LLAMA_SERVER` points at another one)

## Download

The [releases](https://github.com/Voyd0Molnar/midden/releases) have packages for Linux and
macOS, built and tested by `.github/workflows/build.yml` on GitHub:

| system | file | install |
|---|---|---|
| Arch Linux | `midden-<version>-1-x86_64.pkg.tar.zst` | `sudo pacman -U <file>` |
| Debian 13 | `midden_<version>-1-debian13_amd64.deb` | `sudo apt install ./<file>` |
| Ubuntu 26.04 | `midden_<version>-1-ubuntu26.04_amd64.deb` | `sudo apt install ./<file>` |
| Fedora 43, 44 | `midden-<version>-1.fc<release>.x86_64.rpm` | `sudo dnf install ./<file>` |
| macOS (Apple silicon) | `MIDDEN-<version>-macos-arm64.dmg` | unsigned: right-click → Open the first time |
| source | `midden-<version>.tar.gz` | with MicroTeX inside |

`SHA256SUMS` lists every file's checksum; each file has a detached signature (`.sig`) by the
key `8E5BE1576DAA07CFFBE4FE66BCFC9EF7CA9E68B7`: `gpg --verify <file>.sig <file>`.

Windows: MIDDEN is in the [Microsoft Store](https://apps.microsoft.com/detail/9P4XW3K04D5S); the recipe is in this repository
(`tools/windows/`), but no Windows build is published here.

MIDDEN collects nothing: see the [privacy policy](docs/privacy.md).

## Packages

The recipes are in `packaging/`; `.github/workflows/build.yml` uses them for the releases.
`tools/make-release-tarball.sh` makes the source tarball of a release with MicroTeX inside
(GitHub's own archives leave submodules out).

- Arch Linux: `packaging/arch/PKGBUILD` (for the AUR); `makepkg -si` builds and installs it
- Arch Linux, to pass on: `tools/make-arch-bundle.sh [outdir] [project…]` makes
  `midden-<version>-arch.tar.gz` with a PKGBUILD that builds from the tarball inside it,
  instructions in Polish and the example projects (plus any project folders given).
  The receiver unpacks it, `cd`s into it and runs `makepkg -si`
- Fedora: `packaging/fedora/midden.spec` (for Copr); `rpmbuild -ba midden.spec`
- Debian 13 and Ubuntu 26.04: copy `packaging/debian` into the source tree as `debian/`, then
  `dpkg-buildpackage -us -uc -b`. Older releases lack Qt 6.5 or KF6.
- FreeBSD: a port in `packaging/freebsd/editors/midden`
- macOS: the workflow builds an unsigned disk image; `packaging/macos/sign-and-notarize.sh`
  signs it and has it notarized (Apple developer account).
- AppImage: `packaging/appimage/build-appimage.sh` (needs linuxdeploy and its Qt plugin)
- Windows: `tools/windows/build-windows.cmd` (MSVC, vcpkg, KDE Frameworks built by
  `build-kf6.cmd`) and `msix-windows.ps1` for the Store package

## Examples

Six small projects to learn MIDDEN on, one per interface language, each a classic of philosophy
(public domain) with codes, conclusions and a short analysis in that language. *Try the example
project* on the welcome screen (or *Help → Open the example project*) copies the one for the
interface language into Documents/MIDDEN and opens it.

| folder | language | source |
|---|---|---|
| `examples/Mill-example` | English | J. S. Mill, *On Liberty* (1859), chapter II, opening part |
| `examples/Kant-przyklad` | Polish | Kant, *Fundamental Principles of the Metaphysic of Morals*, first section, Abbott's translation (1873) |
| `examples/Solovyov-primer` | Russian | V. Solovyov, *The Meaning of Love* (1892), first article |
| `examples/Kierkegaard-eksempel` | Danish | Kierkegaard, *Either/Or* II (1843), the opening of "The Balance between the Aesthetic and the Ethical" |
| `examples/Mengzi-shili` | Chinese | *Mencius*, Gaozi I, in simplified characters |
| `examples/Nishida-rei` | Japanese | Nishida Kitarō, *An Inquiry into the Good* (1911), part III, chapters 9 and 10 |

All but Kant are made by `tools/example-builder` (built with `-DMIDDEN_PACKAGING_TOOLS=ON`) from
`tools/example-builder/<language>/`: the source text, `spec.json` with the codes, fragments and
conclusions, and the chapters with placeholders. `midden-example-builder tools/example-builder/en
<folder>` writes the project into the folder; the source is printed to PDF by LibreOffice.

## Themes

*View → Theme* lists the built-in themes. *My theme (theme.json)* reads
`~/.local/share/midden/MIDDEN/theme.json` (created on first use from the current colours):

```json
{ "exampleColors": { "window": "#ff2e3440", "text": "#ffe5e9f0", "highlight": "#ff88c0d0" } }
```

Keys are QPalette roles: window, windowText, base, alternateBase, text, button, buttonText,
brightText, highlight, highlightedText, link, linkVisited, placeholderText, toolTipBase,
toolTipText, light, midlight, dark, mid, shadow.

## Getting around

The row of tiles above the panels follows the work: *Sources › Coding › Conclusions › Map ›
Writing › Export*. A tile arranges the side panels for that stage (the source next to the codes,
the conclusions next to the sources, the preview next to the text), and *Export* opens the export
commands. The tile of the stage the panels show is marked; *View → Stages of the work* (Ctrl+Shift+T)
hides the row, *View → Menu bar* (Ctrl+Shift+M) the menu bar; all shortcuts work with the menu bar
hidden, and a right click on the tiles has both switches.

*Help → How MIDDEN works* shows the start screen again, with the way of one quotation from its
source to the finished text; *Help → First steps* is a short guide and *Help → Keyboard shortcuts* (Ctrl+/) lists every
command with its keys and changes them: choose a command, click the field and press the new keys.
Keys another command has are taken over only when you say so, and *Usual keys* or *Restore all…*
bring the old ones back. Letters, copy, paste, undo and the keys that move in the text stay as
they are. *Edit* has find and replace in the open text (Ctrl+F; replace is Ctrl+H or Ctrl+R, as the desktop has it; Enter
and Shift+Enter move between matches, Esc closes the bar); *Search* looks through the whole
project. *File → Recent projects* and the start screen open the projects used lately, and the
last one opens by itself at start. Files in `private/` (pseudonyms) are marked as private and
get no preview. Standard dialog buttons follow the language chosen in MIDDEN even where the
desktop theme would name them in the system's language.

## The whole work

*File → Export the whole work to DOCX* (Ctrl+Shift+E) or *to OpenDocument (ODT)* joins
the texts in `text/` into one document, in the order of their file names: name chapters
`01-…`, `02-…`. A dialog lists them so a text can be left out (the choice is kept in the
project); notes in folders under `text/` never go in. Each chapter keeps its own footnotes, the
bibliography comes once at the end, and in DOCX every chapter starts on a new page. The
document is `export/<project>.docx` or `.odt`.

## Translations

Strings live in `translations/midden_*.ts`; `tools/i18n_table.py` holds the translation
table and fills the .ts files after `ninja -C build midden_lupdate`.

## Licence

MIDDEN is licensed under the Mozilla Public License 2.0 (`LICENSE`).
The vi mode in `src/vimode/` is MIT-licensed (`src/vimode/LICENSE`).
MicroTeX (MIT) is a submodule in `third_party/microtex`; `third_party/microtex-patches/`
holds patched copies of a few of its files, which the build uses instead of the originals: the
Qt backend, and fixes for crashes on unfinished formulas (each file says what it changes).

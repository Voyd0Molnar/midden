# MIDDEN

**M**argins, **I**nterviews, **D**rafts, **D**ata, **E**vidence, **N**otes —
a local-first writing environment for the humanities.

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
- 20 colour themes plus your own `theme.json` (same format as B.LAIR_QT)
- interface in Polish, English, Russian, Danish, Simplified Chinese and Japanese

## Building

Requirements: Qt ≥ 6.5 (Widgets, Pdf, Concurrent, LinguistTools), KF6 SyntaxHighlighting,
md4c, tinyxml2, CMake, Ninja.

```bash
git submodule update --init
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
QT_QPA_PLATFORM=offscreen ctest --test-dir build
```

Optional programs, found at run time:

- `pandoc` — DOCX/ODT export
- `tectonic` (preferred) or `pdflatex` — LaTeX blocks in the preview and in exports

## Themes

*View → Theme* lists the built-in themes. *My theme (theme.json)* reads
`~/.local/share/midden/MIDDEN/theme.json` (created on first use from the current colours):

```json
{ "exampleColors": { "window": "#ff2e3440", "text": "#ffe5e9f0", "highlight": "#ff88c0d0" } }
```

Keys are QPalette roles: window, windowText, base, alternateBase, text, button, buttonText,
brightText, highlight, highlightedText, link, linkVisited, placeholderText, toolTipBase,
toolTipText, light, midlight, dark, mid, shadow.

## Translations

Strings live in `translations/midden_*.ts`; `tools/i18n_table.py` holds the translation
table and fills the .ts files after `ninja -C build midden_lupdate`.

## Licence

MIDDEN is licensed under the Mozilla Public License 2.0 (`LICENSE`).
The vi mode in `src/vimode/` is MIT-licensed (`src/vimode/LICENSE`).
MicroTeX (MIT) is a submodule in `third_party/microtex`; `third_party/microtex-patches/`
holds a patched copy of its Qt backend.

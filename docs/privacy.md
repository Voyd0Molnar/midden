# MIDDEN privacy policy

Last change: 19 December 2026. This page is for every edition of MIDDEN: the
Microsoft Store app, the packages for Linux and the builds on GitHub.

## In short

MIDDEN collects nothing about you. It has no account, no telemetry, no
analytics, no crash reports sent anywhere and no advertising. Your work stays
on your computer, in the project folders you choose.

## What MIDDEN keeps, and where

- **Your projects**: texts, sources, interviews, codes, conclusions and
  remarks live in the project folder you create or open (plain Markdown,
  PDF, BibTeX and a project file in that folder). Caches it can rebuild are
  in the folder's `.midden` subfolder. Version history, when you turn it on,
  is kept inside the project folder too.
- **Settings**: window layout, theme, language, recent projects, in the
  usual place for program settings on your system (on Windows the
  registry; in the Store app, the app's own private storage).
- **Downloaded models**, when you download one: in MIDDEN's data folder on
  your computer.

None of this is sent to the author or to anyone else.

## When MIDDEN uses the network

Only when you ask it to, and only to these places:

| What you do | Where MIDDEN connects | What is sent |
|---|---|---|
| Cite from Zotero | Zotero on your own computer (`127.0.0.1:23119`) | Your search words, to your local Zotero |
| Download a transcription model (Interviews) or a search model (Search) | `huggingface.co`, where the models are published | An ordinary download request for that file |
| Download the transcription program (Interviews, on Windows) | `github.com`, where the makers of whisper.cpp publish it | An ordinary download request for that file |
| Ask a question in Search with a local model | A llama.cpp server MIDDEN starts on your own computer (`127.0.0.1`) | Your question and passages from your sources, to that local server only |

Transcription (whisper.cpp), document conversion (pandoc, LibreOffice) and
OCR (Tesseract) run as programs on your computer; MIDDEN hands them your
files there and nothing leaves the machine.

Links in your own texts open in your web browser when you click them.

## Children

MIDDEN is a writing tool with nothing aimed at children, and it collects no
data from anyone.

## Changes and contact

Changes to this policy are made in this file and can be followed in the
project's history on GitHub. Questions: open an issue in the MIDDEN
repository on GitHub.

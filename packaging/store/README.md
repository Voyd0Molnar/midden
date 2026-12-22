# MIDDEN in the Microsoft Store

The Store edition is built from a pinned commit of this repository and
distributed under the GPL 3.0 (the repository itself is MPL 2.0). It is the
same program as the zip on GitHub, packed as an MSIX.

- Identity (Partner Center, Product identity): `BlackScrunchieSoft.MIDDEN`,
  publisher `CN=2649FE9B-5C30-4F98-8735-C0ACF4E81411`, display name
  "Black Scrunchie Soft". These are the defaults of
  `tools\windows\msix-windows.ps1`.
- Price: 4.99 USD base, the Store's own conversion for other markets; no
  trial, no add-ons.
- Listings: `listing-<language>.md`, one per interface language (en, pl, ru,
  da, zh-CN, ja).
- Certification texts: `certification-notes.md`.
- Privacy policy: `docs/privacy.md`, published as
  https://github.com/Voyd0Molnar/midden/blob/main/docs/privacy.md (the
  address for the Privacy policy field).

## Making the package (Windows VM)

```
tools\windows\build-windows.cmd
powershell -ExecutionPolicy Bypass -File tools\windows\msix-windows.ps1 -Out %LOCALAPPDATA%\midden-msix-upload
```

gives the unsigned `midden-<version>.0-x64.msix` to upload (the Store signs
it). For a test on a machine first: `-TestSign`, trust the `.cer` it writes
(LocalMachine\TrustedPeople, the user's decision), `Add-AppxPackage`, then
`tools\windows\run-wack.ps1` from an administrator's prompt.

## Submission, step by step

1. **Pricing and availability**: 4.99 USD, all markets, no trial, visible in
   the Store.
2. **Properties**: category Productivity (subcategory none; Education fits
   too), the declarations below, the privacy policy URL above.
3. **Age ratings**: the answers below.
4. **Packages**: the `.msix`; notes for certification from
   `certification-notes.md`.
5. **Submission options**: the `runFullTrust` justification from
   `certification-notes.md`.
6. **Store listings**: one per language from `listing-*.md`, with its
   screenshots (see Screenshots below) and the 300×300 logo.

## Age rating (IARC)

Category: app (reference, education, productivity), not a game. Expected
result: everyone (3+ / PEGI 3 / Everyone).

| Question | Answer | Why |
|---|---|---|
| Violence, fear, sexual content, nudity, crude humour, bad language | No | A writing tool; the example project is a philosophy text |
| Drugs, alcohol, tobacco; gambling | No | |
| Users interact or exchange content with each other | No | No accounts, no sharing; a project is a folder on the user's computer |
| Shares the user's location | No | |
| Unrestricted internet access (a browser) | No | Links open in the user's own browser |
| Digital purchases | No | The app is bought once in the Store; nothing to buy inside it |
| Generated content (AI), if asked | No generated text is shown as the answer | Search's "Ask" uses a local model the user installs, and shows only quotations found in the user's own sources |

## Product declarations (Properties)

| Declaration | Answer |
|---|---|
| Contains ads | No |
| Purchases outside the Store's commerce system | No |
| Tested to meet accessibility guidelines | No, until checked with Narrator and the keyboard |
| Depends on non-Microsoft drivers or NT services | No |
| Can be installed on alternate drives | Yes |
| Data included in automatic backups | No (projects are in the user's own folders) |
| Accesses or collects personal information | No (see docs/privacy.md) |

## Screenshots

At least one per listing language, 1366×768 or larger, up to 10. Nine per
language, 1920×1080 (the window at 1280×720 with 150 % scaling), each of the
example project in that language, in the order of the captions in
`listing-*.md`: writing, a quotation's source, conclusions, the map, search,
the dark theme, the start page, the menu on a quotation, keyboard shortcuts.

They are made offscreen on Linux:

```
cmake -S . -B <build> -G Ninja -DMIDDEN_PACKAGING_TOOLS=ON
cmake --build <build> --target midden midden-store-shots
tools/store-screenshots.sh <build> <folder>
```

It needs Python 3 and the fonts Noto (Sans, Serif, Math, Symbols) and Source
Han Sans CN and JP. The pictures are not kept in git; the set of 0.2.0
(22 December 2026) is in `~/Projects/midden-pkg-0.2.0/store-shots/<language>/`.
No personal names, e-mail addresses or files of the user in sight: only the
example projects.

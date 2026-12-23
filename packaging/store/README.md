# MIDDEN in the Microsoft Store

The Store edition is built from a release tag of this repository and is under
the same licence, the MPL 2.0. It is the only Windows build that is published.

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
   screenshots (see Screenshots below) and the 300×300 logo. **Fill in
   "Additional license terms"** in every language (the last section of each
   listing, the same English text): left empty, Microsoft's Standard
   Application License Terms apply, and they forbid copying and reverse
   engineering, against the MPL and Qt's LGPL.

## Licences and the Store's rules

Checked on 23 December 2026 against the Store Policies and the App Developer
Agreement 8.11 (in force since 17 April 2026):

- Open source is allowed, also paid: section 4(c) of the agreement leaves the
  licences to the publisher, and policy 10.8.7 only wants a reasonable price.
- Our own licence replaces the Standard Application License Terms when it is
  given in the listing (section 4(i)).
- Qt is LGPL 3.0 and linked as DLLs. Files of an installed MSIX cannot be
  exchanged in place, so the LGPL's section 4(d)(0) is what we rely on: the
  whole source of MIDDEN is public and can be built with a changed Qt;
  `THIRD-PARTY-NOTICES.txt` says how. The package must therefore be built from
  a public tag.
- Downloading whisper.cpp: 10.1.5 and 10.2.3 allow software that enhances the
  product, with the user's consent; 10.2.2 wants it to match the described
  functions; 10.2.4 wants a dependency named at the beginning of the
  description, where the listings have it.
- 10.14: a publisher name that reads as a business needs a company account.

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
Han Sans CN and JP. The pictures are not kept in git; the set of 0.3.0
(22 December 2026) is in `~/Projects/midden-pkg-0.3.0/store-shots/<language>/`.
No personal names, e-mail addresses or files of the user in sight: only the
example projects.

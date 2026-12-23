# SPDX-License-Identifier: MPL-2.0
# Fedora package of MIDDEN (for Copr or Fedora itself). Build it with
#   spectool -g -R midden.spec && rpmbuild -ba midden.spec
%global microtex_commit 0e3707f6dafebb121d98b53c64364d16fefe481d

Name:           midden
Version:        0.3.2
Release:        1%{?dist}
Summary:        Writing environment for the humanities

# MIDDEN is MPL-2.0; its vi mode and the bundled MicroTeX are MIT
License:        MPL-2.0 AND MIT
URL:            https://github.com/Voyd0Molnar/midden
Source0:        %{url}/archive/v%{version}/%{name}-%{version}.tar.gz
Source1:        https://github.com/NanoMichael/MicroTeX/archive/%{microtex_commit}/MicroTeX-%{microtex_commit}.tar.gz

# MicroTeX is built into the program with patches of its own (third_party/microtex-patches)
Provides:       bundled(microtex) = 0~git%{sub %{microtex_commit} 1 7}

BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib
BuildRequires:  cmake(Qt6Core)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(Qt6Pdf)
BuildRequires:  cmake(Qt6PdfWidgets)
BuildRequires:  cmake(Qt6Sql)
BuildRequires:  cmake(Qt6Concurrent)
BuildRequires:  cmake(Qt6Multimedia)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6LinguistTools)
BuildRequires:  cmake(Qt6Test)
# the tests write PDFs in DejaVu Serif and read their Polish text back
BuildRequires:  dejavu-serif-fonts
BuildRequires:  cmake(KF6SyntaxHighlighting)
BuildRequires:  pkgconfig(libgit2)
BuildRequires:  pkgconfig(tinyxml2)
BuildRequires:  pkgconfig(hunspell)
BuildRequires:  md4c-devel
BuildRequires:  libstemmer-devel
# the window icon is an SVG
Requires:       qt6-qtsvg%{?_isa}
Requires:       hicolor-icon-theme
Recommends:     pandoc
Suggests:       libreoffice-writer
Suggests:       hunspell-en
Suggests:       tesseract
Suggests:       ffmpeg-free

%description
MIDDEN is a local-first writing environment for the humanities. Texts are
Markdown files in a plain folder kept in git; sources, PDFs, interview
recordings with their transcripts, codes and conclusions live beside them.
Citations come from a BibTeX file, exports to DOCX and ODT go through pandoc.

%prep
%autosetup -p1
tar -xzf %{SOURCE1} --strip-components=1 -C third_party/microtex

%build
%cmake -G Ninja -DMIDDEN_BUILD_TESTS=ON
%cmake_build

%install
%cmake_install

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/io.github.re_v0.Midden.desktop
appstream-util validate-relax --nonet %{buildroot}%{_metainfodir}/io.github.re_v0.Midden.metainfo.xml
export QT_QPA_PLATFORM=offscreen MIDDEN_MUTE=1
%ctest

%files
%license LICENSE third_party/microtex/LICENSE
%doc README.md
%{_bindir}/midden
%{_datadir}/midden/
%{_datadir}/applications/io.github.re_v0.Midden.desktop
%{_datadir}/icons/hicolor/*/apps/io.github.re_v0.Midden.*
%{_metainfodir}/io.github.re_v0.Midden.metainfo.xml

%changelog
* Thu Dec 24 2026 re-v0 - 0.3.2-1
- Ask the sources answers with real models, faster and also in Chinese and Japanese

* Wed Dec 23 2026 re-v0 - 0.3.1-1
- About MIDDEN links to the source of its version

* Tue Dec 22 2026 re-v0 - 0.3.0-1
- A recording dropped on the window is transcribed by itself
- Eighteen speech models to choose from, one recommended for the computer
- One window sets up what transcription needs

* Tue Dec 22 2026 re-v0 - 0.2.0-1
- Spelling is checked with the dictionaries of the system
- Context menus, completion of citations and links, a check of the whole work
- A start page, dropped files, text size and keyboard shortcuts of your own

* Mon Dec 21 2026 re-v0 - 0.1.1-1
- Files are not damaged when saved: no-break spaces, other encodings
- Fixes from two rounds of use

* Wed Dec 16 2026 re-v0 - 0.1.0-1
- First release

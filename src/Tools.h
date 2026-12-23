// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QString>
#include <QStringList>

// External programs MIDDEN works with. GUI apps on macOS do not inherit the
// shell's PATH, so the usual install locations are searched as well.
namespace Tools {

QString findExecutable(const QString &name);
QString pandoc();
QString tectonic();
QString pdflatex();
// LibreOffice, for printing ODT/DOCX/plain-text sources to PDF.
QString soffice();

// Directory with MicroTeX fonts and tables, or empty if missing.
QString microtexResources();
// The folder with THIRD-PARTY-NOTICES.txt and licenses/ shipped with the Windows and macOS
// packages, or empty (on Linux the libraries are the system's, with their own licences).
QString licencesFolder();
// The example projects shipped with the program, one per interface language (folder names).
QStringList exampleNames();
// The example for a language ("pl", "zh_CN"): its folder name; English for any other.
QString exampleFor(const QString &language);
// The installed example for `language` (the interface's when empty), another one when that
// is missing, or empty when none is installed.
QString exampleProject(const QString &language = QString());
// A copy of the example project in `intoDir` (made once: a copy that is there already is
// kept, with the user's changes). Returns its folder, or empty with *error set.
QString copyExample(const QString &example, const QString &intoDir, QString *error);

} // namespace Tools

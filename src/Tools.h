// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QString>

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

} // namespace Tools

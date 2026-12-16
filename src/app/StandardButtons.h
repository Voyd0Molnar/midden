// SPDX-License-Identifier: MPL-2.0
#pragma once

class QApplication;

// Standard dialog buttons (OK, Cancel, Yes, No…) in MIDDEN's language.
// Desktop themes name these buttons themselves, in the system's language: on KDE
// Plasma with MIDDEN set to another language a dialog said "Yes" and "Cancel".
// Every button box gets its texts from MIDDEN's translations when it is shown.
namespace StandardButtons {
void install(QApplication *app);
}

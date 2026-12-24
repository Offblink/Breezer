#pragma once

#include <QString>

namespace tb {

// Engine capability probe (codecs, MSE, APIs). Returns a JSON string.
QString compatProbeScript();

// Viewport/DPI probe used to verify WebView2 bounds align with QML content rect.
QString viewportProbeScript();

} // namespace tb

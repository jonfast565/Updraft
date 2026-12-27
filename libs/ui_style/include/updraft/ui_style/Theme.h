// +--------------------------------------------------------------------------------------------------+
// | File:        Theme.h                                                                             |
// | Description: The tones of state and the colours for them that stay readable in light and dark    |
// |              mode.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QColor>
#include <QPalette>

namespace updraft::ui_style
{

enum class Tone
{
    None,
    Neutral,
    Accent,
    Success,
    Warning,
    Danger
};

UPDRAFT_UI_STYLE_EXPORT bool isDark(const QPalette& p);
// Foreground colour for a tone, readable on the palette's Base/Window in light and dark mode.
UPDRAFT_UI_STYLE_EXPORT QColor toneColor(Tone t, const QPalette& p);
UPDRAFT_UI_STYLE_EXPORT QColor mix(const QColor& a, const QColor& b, qreal t);
UPDRAFT_UI_STYLE_EXPORT QColor mutedText(const QPalette& p);

} // namespace updraft::ui_style

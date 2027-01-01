// +--------------------------------------------------------------------------------------------------+
// | File:        Icons.h                                                                             |
// | Description: Line icons on a 24×24 grid, stroked with round caps.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QColor>
#include <QIcon>
#include <QPixmap>

namespace updraft::ui_style
{

// Line icons on a 24×24 grid, stroked with round caps. Drawn as vectors at whatever size and device pixel ratio is
// asked for, so they stay crisp on every screen.
enum class Glyph
{
    Update,   // arrow down into a tray
    Rollback, // counter-clockwise arrow
    Refresh,  // clockwise arrow
    Channel,  // branching paths
    Pause,
    Play,
    Cancel,  // ×
    Check,   // check in a circle
    Alert,   // ! in a triangle
    Info,    // i in a circle
    Package, // isometric box
    Folder,
    Shield,
    Clock,
    Activity, // pulse line
    Window,   // app window
    Power,
    Details, // bulleted list
    Computer,
    Overview, // four tiles
    Rollout,  // rings widening
    Settings, // sliders
    More,     // three dots
    Down,     // chevron
    Search,
    Copy,
    Tick, // a check by itself
    Person,
    Add, // +
    Lock,
    Back,
    Forward,
    Help,
    Terminal, // a prompt in a window
    Screen,   // a screen with a pointer on it
    Script,   // a page of lines
    Tag,
    Trash,
    Stop,   // a square
    Resume, // a bar and a triangle
    Camera,
    Picture, // a landscape in a frame
    Speaker,
    SpeakerOff, // crossed out, as the next but one
    Microphone,
    MicrophoneOff
};

// An icon that takes its colour from the application palette when it is painted (WindowText; PlaceholderText when
// disabled), so it follows light and dark mode. A valid `color` pins it instead.
UPDRAFT_UI_STYLE_EXPORT QIcon icon(Glyph g, const QColor& color = QColor());
UPDRAFT_UI_STYLE_EXPORT QPixmap glyphPixmap(Glyph g, int px, const QColor& color, qreal dpr = 1.0);

// The Updraft mark: an up arrow riding three air currents on a blue→indigo rounded square.
UPDRAFT_UI_STYLE_EXPORT QPixmap brandMark(int px, qreal dpr = 1.0);
UPDRAFT_UI_STYLE_EXPORT QIcon brandIcon();

// The fleet console's mark: the same tile in teal, with three linked machines under the arrow instead of air currents,
// so the console is told apart from the agent in the tray and the task switcher.
UPDRAFT_UI_STYLE_EXPORT QPixmap fleetMark(int px, qreal dpr = 1.0);
UPDRAFT_UI_STYLE_EXPORT QIcon fleetIcon();

// The packager's mark: an amber tile, the arrow leaving an open box.
UPDRAFT_UI_STYLE_EXPORT QPixmap packagerMark(int px, qreal dpr = 1.0);
UPDRAFT_UI_STYLE_EXPORT QIcon packagerIcon();
// The script IDE's mark: a violet tile, the arrow between angle brackets.
UPDRAFT_UI_STYLE_EXPORT QPixmap ideMark(int px, qreal dpr = 1.0);
UPDRAFT_UI_STYLE_EXPORT QIcon ideIcon();

// Neutral, product-agnostic art for the setup wizard, which installs other publishers' software and so carries no
// Updraft branding: a package on a slate tile, or on `base` when the publisher gave a colour.
UPDRAFT_UI_STYLE_EXPORT QPixmap installerMark(int px, qreal dpr = 1.0, const QColor& base = QColor());
UPDRAFT_UI_STYLE_EXPORT QIcon installerIcon();

} // namespace updraft::ui_style

// +--------------------------------------------------------------------------------------------------+
// | File:        HelpDoor.h                                                                          |
// | Description: The way from any window to the help.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::quick_style
{

// The way from any window to the help. Who shows it (help_ui::HelpViewer, or a test) puts itself behind it; without one
// no window offers help.
class UPDRAFT_QUICK_STYLE_EXPORT HelpDoor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool there READ there CONSTANT FINAL)
public:
    using Opener = std::function<void(const QString& where)>;

    explicit HelpDoor(QObject* parent = nullptr)
        : QObject(parent)
    {}

    static bool there() { return bool(opener()); }

    Q_INVOKABLE static void open(const QString& where); // a page ("console.machines") or an article ("add-a-machine")
    static Opener& opener();                            // set before the first window is made
};

} // namespace updraft::quick_style

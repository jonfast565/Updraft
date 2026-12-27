// +--------------------------------------------------------------------------------------------------+
// | File:        Engine.h                                                                            |
// | Description: The QML engine of our windows.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QQmlEngine>
#include <QQuickWindow>
#include <QVariantMap>

#include <memory>

namespace updraft::quick_style
{

// The QML engine of our windows. Everything they are made of is compiled in: whatever else is asked for, from the disk
// or the network, is refused.
class UPDRAFT_QUICK_STYLE_EXPORT Engine : public QQmlEngine
{
    Q_OBJECT
public:
    explicit Engine(QObject* parent = nullptr);
    ~Engine() override;
    // A window of a module, not yet shown. A fault in the QML is ours, so it ends the program with its message.
    std::unique_ptr<QQuickWindow> window(const char* module, const char* type, const QVariantMap& properties = {});
    static Engine& shared(); // one for all windows of the application, and gone with it
    static bool compiledIn(const QUrl& url);
    static bool asking(); // a sheet is open in one of our windows, maybe half filled in

private:
    class Guard;
    std::unique_ptr<Guard> m_guard;
};

} // namespace updraft::quick_style

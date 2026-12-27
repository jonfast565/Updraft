// +--------------------------------------------------------------------------------------------------+
// | File:        Notice.h                                                                            |
// | Description: What the small windows that come up by themselves have in common: an object that    |
// |              knows the words and the rules, and a window of the QML module that shows it as its  |
// |              `notice` or `banner`.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QObject>
#include <QQuickWindow>

#include <memory>

namespace updraft::ui
{

// What the small windows that come up by themselves have in common: an object that knows the words and the rules, and a
// window of the QML module that shows it as its `notice` or `banner`.
class UPDRAFT_UI_EXPORT Notice : public QObject
{
    Q_OBJECT
public:
    QQuickWindow* window() const { return m_window.get(); }

    bool isVisible() const { return m_window->isVisible(); }

    void show(); // above the others, without taking the keyboard

protected:
    using QObject::QObject;
    void make(const char* type, const char* property); // from the last constructor, with the words in place

private:
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::ui

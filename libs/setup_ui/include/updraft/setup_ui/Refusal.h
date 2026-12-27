// +--------------------------------------------------------------------------------------------------+
// | File:        Refusal.h                                                                           |
// | Description: Setup can't start, and why.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QObject>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include <QString>

namespace updraft::setup_ui
{

// Setup can't start, and why.
class UPDRAFT_SETUP_UI_EXPORT Refusal : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by updraft-setup")
    Q_PROPERTY(QString why READ why CONSTANT FINAL)
public:
    explicit Refusal(const QString& why, QObject* parent = nullptr);

    QString why() const { return m_why; }

    QQuickWindow* window() const { return m_window.get(); }

    void exec(); // until it was read

private:
    QString m_why;
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::setup_ui

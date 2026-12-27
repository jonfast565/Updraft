// +--------------------------------------------------------------------------------------------------+
// | File:        Preparing.h                                                                         |
// | Description: "Preparing setup": while a large package is copied, checked and unpacked on the     |
// |              window's own thread, before there is a wizard.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QElapsedTimer>
#include <QObject>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include <QString>

namespace updraft::setup_ui
{

// "Preparing setup": while a large package is copied, checked and unpacked on the window's own thread, before there is
// a wizard. A small one is done before it shows.
class UPDRAFT_SETUP_UI_EXPORT Preparing : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by updraft-setup")
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(double value READ value NOTIFY changed FINAL)
public:
    explicit Preparing(int patienceMs = 400, QObject* parent = nullptr);
    void update(double fraction, const QString& stage);

    QString words() const { return m_words; }

    double value() const { return m_value; }

    QQuickWindow* window() const { return m_window.get(); } // null until it shows

signals:
    void changed();

private:
    int m_patience;
    QElapsedTimer m_since;
    QString m_words;
    double m_value = 0;
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::setup_ui

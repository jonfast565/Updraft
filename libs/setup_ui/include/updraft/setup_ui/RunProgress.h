// +--------------------------------------------------------------------------------------------------+
// | File:        RunProgress.h                                                                       |
// | Description: How far a run is, in numbers and words.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ProgressClock.h"
#include "updraft/setup_ui/Export.h"
#include "updraft/setup_ui/SetupRun.h"

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include "updraft/uds/OpProgress.h"
#include <QString>

namespace updraft::setup_ui
{

// How far a run is, in numbers and words. With bundled installers before the product there are several packages:
// `value` is then all of them and `part` the one at hand.
class UPDRAFT_SETUP_UI_EXPORT RunProgress : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWizard")
    Q_PROPERTY(double value READ value NOTIFY changed FINAL) // 0 to 1, never backwards
    Q_PROPERTY(bool several READ several NOTIFY changed FINAL)
    Q_PROPERTY(double part READ part NOTIFY changed FINAL)
    Q_PROPERTY(QString package READ package NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(QString step READ step NOTIFY changed FINAL)
    Q_PROPERTY(QString time READ time NOTIFY changed FINAL) // "0:14 elapsed · about 0:30 left"
public:
    explicit RunProgress(SetupRun* run, const QString& product, QObject* parent = nullptr);

    double value() const { return m_clock.fraction(); }

    bool several() const { return m_packages > 1; }

    double part() const { return m_started ? m_op.fraction() : 0; }

    QString package() const;
    QString status() const;
    QString step() const;

    QString time() const { return QString::fromStdString(m_clock.timeText()); }

signals:
    void changed();

private:
    void begin();
    void refresh();
    SetupRun* m_run;
    QString m_product;
    QString m_prerequisite;
    base::ProgressClock m_clock;
    uds::OpProgress m_op;
    // packages before the one at hand
    int m_packages = 1;
    int m_done = 0;
    int m_inStep = -1;      // percent of a step that counts its bytes
    bool m_started = false; // the product's own steps
    QTimer m_tick;          // the time goes on while one long step runs
};

} // namespace updraft::setup_ui

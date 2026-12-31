// +--------------------------------------------------------------------------------------------------+
// | File:        AlertsDesk.h                                                                        |
// | Description: The server's open alerts, on the Overview: what is wrong since when, who has seen   |
// |              it, and whom nobody is told about for a while.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"

namespace updraft::fleet_ui
{

// The server's open alerts, on the Overview: what is wrong since when, who has seen it, and whom nobody is told about
// for a while.
class UPDRAFT_FLEET_UI_EXPORT AlertsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, line, tone, machine, fresh
    Q_PROPERTY(updraft::quick_style::RowsModel* silences READ silences CONSTANT FINAL) // text, line
    Q_PROPERTY(bool shown READ shown NOTIFY changed FINAL)                             // there is something to see
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // messages that don't get out; why nothing can be read
    Q_PROPERTY(int fresh READ fresh NOTIFY changed FINAL)   // that nobody acknowledged
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString silencing READ silencing NOTIFY silencingChanged FINAL) // the sheet: about which machine
    Q_PROPERTY(QStringList whom READ whom NOTIFY silencingChanged FINAL)       // it, or all with a tag of it
    Q_PROPERTY(QStringList spans READ spans CONSTANT FINAL)
public:
    explicit AlertsDesk(ConsoleCore* core, QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    RowsModel* silences() { return &m_silences; }

    bool shown() const { return m_rows.count() > 0 || m_silences.count() > 0 || !note().isEmpty(); }

    QString title() const;
    QString note() const;

    int fresh() const { return m_fresh; }

    QString whyNot() const;

    QString silencing() const { return m_name; }

    QStringList whom() const;

    static QStringList spans() { return { tr("1 hour"), tr("4 hours"), tr("1 day"), tr("1 week"), tr("30 days") }; }

    Q_INVOKABLE void acknowledge(const QString& key);
    Q_INVOKABLE void acknowledgeAll(); // what is listed
    Q_INVOKABLE void askToSilence(const QString& key);
    Q_INVOKABLE void silence(int whom, int span);
    Q_INVOKABLE void tellAgain(const QString& silence);
    void empty();
    void fetch();

signals:
    void changed();
    void silencingChanged();
    void silenceAsked();

private:
    static QDateTime timeOf(const QJsonValue& v);

    void put(const QJsonObject& answer);
    static bool isFresh(const QJsonValue& alert); // nobody acknowledged it
    static QVariantMap alertRow(const QJsonValue& alert);
    QVariantMap silenceRow(const QJsonValue& silence) const;
    void send(const QString& path, const QJsonObject& body);
    void acknowledge(const QJsonArray& ids);
    QString nameOf(const QString& machine) const;
    ConsoleCore* m_core;
    RowsModel m_rows;
    RowsModel m_silences;
    LiveTimer m_timer;
    // the first two: of the sheet
    QString m_machine;
    QString m_name;
    QString m_problem;
    QStringList m_tags;
    int m_fresh = 0;
    int m_total = 0;
    bool m_stuck = false;
};

} // namespace updraft::fleet_ui

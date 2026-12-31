// +--------------------------------------------------------------------------------------------------+
// | File:        OverviewModel.h                                                                     |
// | Description: The first page: four figures, the machines that need a person, and which versions   |
// |              are out there.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// The first page: four figures, the machines that need a person, and which versions are out there.
class UPDRAFT_FLEET_UI_EXPORT OverviewModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int total READ total NOTIFY changed FINAL)
    Q_PROPERTY(int online READ online NOTIFY changed FINAL)
    Q_PROPERTY(int compliant READ compliant NOTIFY changed FINAL)
    Q_PROPERTY(QString compliance READ compliance NOTIFY changed
                   FINAL) // that figure; without a rule there is nothing to comply with
    Q_PROPERTY(int needing READ needing NOTIFY changed FINAL)
    Q_PROPERTY(int waiting READ waiting NOTIFY changed FINAL) // commands that some machine has not answered
    Q_PROPERTY(updraft::quick_style::RowsModel* attention READ attention CONSTANT FINAL) // name, reason, tone
    Q_PROPERTY(updraft::quick_style::RowsModel* versions READ versions CONSTANT
                   FINAL) // name, machines, parts [{version, machines, share}]
    Q_PROPERTY(QString warnings READ warnings NOTIFY changed FINAL) // certificates that end, one a line
    Q_PROPERTY(int warningTone READ warningTone NOTIFY changed FINAL)
    Q_PROPERTY(
        QString news READ news NOTIFY changed FINAL) // a newer console is approved; "" also when that can't be told
    Q_PROPERTY(QVariantList days READ days NOTIFY changed FINAL) // checks passed, for a Chart
public:
    explicit OverviewModel(QObject* parent = nullptr);
    void put(const QJsonArray& machines, const QJsonObject& fleet, int waiting);
    void putWarnings(const QStringList& texts, bool urgent);
    void putDays(const QJsonArray& days);
    void putConsole(const QString& approved, const QString& mine = ownVersion());
    static QString ownVersion();

    QString news() const { return m_news; }

    QString warnings() const { return m_warnings; }

    int warningTone() const;

    int total() const { return m_total; }

    int online() const { return m_online; }

    int compliant() const { return m_compliant; }

    QString compliance() const
    {
        return m_total > 0 && !m_judged ? tr("No rules") : tr("%1 of %2").arg(m_compliant).arg(m_total);
    }

    int needing() const { return m_attention.count(); }

    int waiting() const { return m_waiting; }

    RowsModel* attention() { return &m_attention; }

    RowsModel* versions() { return &m_versions; }

    QVariantList days() const { return m_days; }

signals:
    void changed();

private:
    static QVariantMap productRow(const QJsonObject& product);
    static QVariantList parts(const QJsonArray& versions); // newest first
    int m_total = 0;
    int m_online = 0;
    int m_compliant = 0;
    int m_waiting = 0;
    bool m_judged = false; // some machine has a verdict
    RowsModel m_attention;
    RowsModel m_versions;
    QString m_warnings;
    QString m_news;
    bool m_urgent = false;
    QVariantList m_days;
};

} // namespace updraft::fleet_ui

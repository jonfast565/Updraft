// +--------------------------------------------------------------------------------------------------+
// | File:        ExceptionForm.h                                                                     |
// | Description: Allowing some machines to fail a rule until a day, and why.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::fleet_ui
{

// Allowing some machines to fail a rule until a day, and why. Checked by the server's own reader
// (fleet::RuleException).
class UPDRAFT_FLEET_UI_EXPORT ExceptionForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ComplianceDesk")
    Q_PROPERTY(QString rule READ rule NOTIFY changed FINAL)
    Q_PROPERTY(QString whom READ whom NOTIFY changed FINAL)
    Q_PROPERTY(QString reason READ reason WRITE setReason NOTIFY changed FINAL)
    Q_PROPERTY(QString reasonProblem READ reasonProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString until READ until WRITE setUntil NOTIFY changed FINAL)
    Q_PROPERTY(QString untilProblem READ untilProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
public:
    using Save = std::function<void(const QJsonObject& body)>;
    using QObject::QObject;
    void begin(const QString& rule, const QStringList& names, Save save);

    QString rule() const { return m_rule; }

    QString whom() const;

    QString reason() const { return m_reason; }

    void setReason(const QString& r);
    QString reasonProblem() const;

    QString until() const { return m_until; }

    void setUntil(const QString& u);
    QString untilProblem() const;
    QString whyNot() const;
    Q_INVOKABLE void save();

    Q_INVOKABLE void close() { m_save = {}; }

signals:
    void changed();
    void asked();
    void finished();

private:
    static QString judge(const QString& reason, const QString& until);
    static QString daysAhead(int days);
    QJsonObject body() const;
    Save m_save;
    QString m_rule;
    QString m_reason;
    QString m_until;
    QStringList m_names;
};

} // namespace updraft::fleet_ui

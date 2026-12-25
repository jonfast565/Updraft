#pragma once
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet_ui/Export.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace updraft::fleet_ui {

// When a script runs by itself, while it is filled in. Each field says what is wrong with it, by the rules the machines go by.
class UPDRAFT_FLEET_UI_EXPORT TimesForm : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RunReview")
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed FINAL)                   // off: it runs now, once
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList days READ days NOTIFY changed FINAL)                   // [{text, name, on}], Monday first; none on: every day
    Q_PROPERTY(QString time READ time WRITE setTime NOTIFY changed FINAL)          // "03:00"
    Q_PROPERTY(QString timeProblem READ timeProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString date READ date WRITE setDate NOTIFY changed FINAL)          // the one day, or the last one
    Q_PROPERTY(QString dateProblem READ dateProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList intervals READ intervals CONSTANT FINAL)
    Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY changed FINAL)
    Q_PROPERTY(QStringList waits READ waits CONSTANT FINAL)                        // how long after a machine that was off still runs it
    Q_PROPERTY(int wait READ wait WRITE setWait NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about CONSTANT FINAL)
public:
    enum Kind { Daily, Every, Once };
    Q_ENUM(Kind)
    using QObject::QObject;
    void begin(const QString &name, const std::optional<fleet::TaskSchedule> &as = {});

    bool on() const { return m_on; }
    void setOn(bool on);
    QString name() const { return m_name; }
    void setName(const QString &name);
    QString nameProblem() const;
    QStringList kinds() const { return {tr("Every day, or on some days"), tr("Again and again"), tr("Once")}; }
    int kind() const { return m_kind; }
    void setKind(int kind);
    QVariantList days() const;
    QString time() const { return m_time; }
    void setTime(const QString &time);
    QString timeProblem() const;
    QString date() const { return m_date; }
    void setDate(const QString &date);
    QString dateProblem() const;
    QStringList intervals() const;
    int interval() const { return m_interval; }
    void setInterval(int i);
    QStringList waits() const;
    int wait() const { return m_wait; }
    void setWait(int i);
    QString about() const;
    Q_INVOKABLE void toggleDay(int day);                                           // 0 = Monday

    QString problem() const;                                                       // "" when it is off, or can be sent
    std::optional<fleet::TaskSchedule> schedule() const;                           // null when it is off or has a problem

signals:
    void changed();

private:
    std::optional<fleet::TaskSchedule> made() const;                               // from the fields, whether or not it may be so
    template <class T> void put(T *field, const T &value);
    bool m_on = false;
    QString m_name, m_time, m_date;
    int m_kind = Daily, m_interval = 0, m_wait = 0;
    std::set<int> m_days;
};

} // namespace updraft::fleet_ui

// +--------------------------------------------------------------------------------------------------+
// | File:        TimesForm.h                                                                         |
// | Description: When a script runs by itself, while it is filled in.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>
#include <QTime>
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet_forms/Export.h"

#include <QDate>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace updraft::fleet_ui
{

// When a script runs by itself, while it is filled in. Each field says what is wrong with it, by the rules the machines
// go by.
class UPDRAFT_FLEET_FORMS_EXPORT TimesForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RunReview")
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed FINAL) // off: it runs now, once
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList days READ days NOTIFY changed FINAL) // [{text, name, on}], Monday first; none on: every day
    Q_PROPERTY(QString time READ time WRITE setTime NOTIFY changed FINAL) // "03:00"
    Q_PROPERTY(QString timeProblem READ timeProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString date READ date WRITE setDate NOTIFY changed FINAL) // the one day, or the last one
    Q_PROPERTY(QString dateProblem READ dateProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList intervals READ intervals CONSTANT FINAL)
    Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY changed FINAL)
    Q_PROPERTY(QStringList waits READ waits CONSTANT FINAL) // how long after a machine that was off still runs it
    Q_PROPERTY(int wait READ wait WRITE setWait NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about CONSTANT FINAL)
    Q_PROPERTY(QString rule READ rule WRITE setRule NOTIFY changed FINAL) // the days in words, with their times
    Q_PROPERTY(QString ruleProblem READ ruleProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList examples READ examples CONSTANT FINAL)
    Q_PROPERTY(QString ruleAbout READ ruleAbout CONSTANT FINAL)
    Q_PROPERTY(QString from READ from WRITE setFrom NOTIFY changed FINAL) // what "every other" counts from
    Q_PROPERTY(QString fromProblem READ fromProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList next READ next NOTIFY changed FINAL)      // the next runs of the rule, for people
    Q_PROPERTY(QVariantList months READ months NOTIFY changed FINAL) // for UCalendar: two of them
    Q_PROPERTY(QStringList weekdays READ weekdays CONSTANT FINAL)
    Q_PROPERTY(bool earlier READ earlier NOTIFY changed FINAL) // there are months before and after those
    Q_PROPERTY(bool later READ later NOTIFY changed FINAL)
public:
    enum Kind
    {
        Daily,
        Every,
        Once,
        Words
    }; // as in fleet::TaskSchedule
    Q_ENUM(Kind)
    using QObject::QObject;
    void begin(const QString& name, const std::optional<fleet::TaskSchedule>& as = {});

    bool on() const { return m_on; }

    void setOn(bool on);

    QString name() const { return m_name; }

    void setName(const QString& name);
    QString nameProblem() const;

    QStringList kinds() const
    {
        return { tr("Every day, or on some days"), tr("Again and again"), tr("Once"), tr("On particular days") };
    }

    int kind() const { return m_kind; }

    void setKind(int kind);
    QVariantList days() const;

    QString time() const { return m_time; }

    void setTime(const QString& time);
    QString timeProblem() const;

    QString date() const { return m_date; }

    void setDate(const QString& date);
    QString dateProblem() const;
    QStringList intervals() const;

    int interval() const { return m_interval; }

    void setInterval(int i);
    QStringList waits() const;

    int wait() const { return m_wait; }

    void setWait(int i);
    QString about() const;

    QString rule() const { return m_rule; }

    void setRule(const QString& rule);
    QString ruleProblem() const;
    QStringList examples() const;
    QString ruleAbout() const;

    QString from() const { return m_from; }

    void setFrom(const QString& from);
    QString fromProblem() const;

    QStringList next() const { return m_next; }

    QVariantList months() const;
    QStringList weekdays() const;

    bool earlier() const { return m_page > 0; }

    bool later() const;
    Q_INVOKABLE void turn(int by);       // the calendar, by months
    Q_INVOKABLE void toggleDay(int day); // 0 = Monday

    QString problem() const;                             // "" when it is off, or can be sent
    std::optional<fleet::TaskSchedule> schedule() const; // null when it is off or has a problem

signals:
    void changed();

private:
    static QDate dayOf(const QString& text);
    static QTime timeOf(const QString& text);

    std::optional<fleet::TaskSchedule> made() const; // from the fields, whether or not it may be so
    static constexpr int kMonths = 2;                // side by side
    void look();                                     // works out the runs of the rule, then says so
    static QDateTime shown(base::TimePoint at);
    void workOut(const fleet::TaskSchedule& times);
    void addDay(const fleet::TaskSchedule& times, fleet::RuleTimes::Day day, base::TimePoint now);
    QDate firstMonth() const;
    template <class T>
    void put(T* field, const T& value);
    bool m_on = false;
    QString m_name;
    QString m_time;
    QString m_date;
    int m_kind = Daily;
    int m_interval = 0;
    int m_wait = 0;
    std::set<int> m_days;
    QString m_rule;
    QString m_from;
    QString m_ruleProblem;
    QStringList m_next;
    QMap<QDate, QStringList> m_runs; // the days it runs on, with their times
    int m_page = 0;                  // months the calendar was turned by
};

} // namespace updraft::fleet_ui

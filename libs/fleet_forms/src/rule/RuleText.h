// +--------------------------------------------------------------------------------------------------+
// | File:        RuleText.h                                                                          |
// | Description: A rule in the rule language: what is written, what is wrong with it, and the rule   |
// |              it says.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QJsonObject>
#include <QString>

#include <functional>

namespace updraft::fleet_ui
{

// A rule in the rule language: what is written, what is wrong with it, and the rule it says.
class RuleText
{
public:
    using Taken = std::function<bool(const QString& id)>; // by another rule

    void begin(const QString& locked) // the id of a rule there is, "" for a new one
    {
        *this = {};

        m_locked = locked;
    }

    void write(const QString& text, const Taken& taken)
    {
        m_text = text;
        judge(taken);
    }

    void refuse(const QString& why) { m_problem = why; }

    const QString& text() const { return m_text; }

    const QString& problem() const { return m_problem; }

    const QJsonObject& rule() const { return m_rule; } // empty while there is none

    bool severalConditions() const { return m_rule.contains(u"expr"); } // a form can only show one

private:
    void judge(const Taken& taken);

    QString m_locked;
    QString m_text;
    QString m_problem;
    QJsonObject m_rule;
};

} // namespace updraft::fleet_ui

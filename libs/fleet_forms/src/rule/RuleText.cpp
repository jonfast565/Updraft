#include "RuleText.h"

#include "updraft/fleet_forms/RuleForm.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"

#include <QCoreApplication>

namespace updraft::fleet_ui
{

using fleet::RuleParser;

void RuleText::judge(const Taken& taken)
{
    m_rule = {};
    m_problem.clear();

    if (m_text.trimmed().isEmpty())
    {
        return;
    }

    const auto parsed = fleet::RuleLanguage::parse(m_text.toStdString());

    if (!parsed.ok())
    {
        const auto& error = parsed.errors.front();

        m_problem = RuleForm::tr("Line %1, column %2: %3")
                        .arg(error.line)
                        .arg(error.column)
                        .arg(QString::fromStdString(error.message));

        if (parsed.errors.size() > 1)
        {
            m_problem += RuleForm::tr(" (and %1 more)").arg(parsed.errors.size() - 1);
        }

        return;
    }

    if (parsed.rules.empty())
    {
        return void(m_problem = RuleForm::tr("Write one rule: rule <id> \"name\": <condition>"));
    }

    if (parsed.rules.size() != 1)
    {
        return void(m_problem = RuleForm::tr("This editor takes one rule; found %1.").arg(parsed.rules.size()));
    }

    const QString id = QString::fromStdString(parsed.rules.front().id);

    if (!m_locked.isEmpty() && id != m_locked)
    {
        return void(m_problem = RuleForm::tr("The id of an existing rule can't change (it is '%1').").arg(m_locked));
    }

    if (taken(id))
    {
        return void(m_problem = RuleForm::tr("There is already a rule with that id."));
    }

    m_rule = QtJson::toQt(RuleParser::toJson(parsed.rules.front())).toObject();
}

} // namespace updraft::fleet_ui

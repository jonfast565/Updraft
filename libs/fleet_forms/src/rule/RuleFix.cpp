#include "RuleFix.h"

#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/RuleForm.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QCoreApplication>

namespace updraft::fleet_ui
{

using fleet::RuleParser;
using PackageOp = fleet::Packages::Op;

namespace
{

const struct
{
    PackageOp op;
    const char* text;
} kPackageFixes[] =
{
    { PackageOp::Install, QT_TRANSLATE_NOOP("RuleForm", "Install packages") },
    { PackageOp::Upgrade, QT_TRANSLATE_NOOP("RuleForm", "Update software") },
    { PackageOp::Remove, QT_TRANSLATE_NOOP("RuleForm", "Remove packages") },
    { PackageOp::SystemUpdate, QT_TRANSLATE_NOOP("RuleForm", "Update the operating system") }
};

}

RuleFix::RuleFix()
    : m_packages(
          [](const QString& typed)
          {
              const auto refs = PushPlanner::packageRefs(typed);

              if (refs.empty() || !fleet::Packages::validName(refs[0].name))
              {
                  return RuleForm::tr("“%1” is not a package name.").arg(typed);
              }

              return !typed.contains(u'=') || fleet::Packages::validVersion(refs[0].version)
                         ? QString()
                         : RuleForm::tr("“%1”: after “=” comes a version.").arg(typed);
          })
{}

void RuleFix::setMachines(const QJsonArray& machines)
{
    m_machines = machines;
    offerPackages();
}

int RuleFix::languages()
{
    return int(fleet::ScriptLanguages::all().size());
}

int RuleFix::placeOf(PackageOp op)
{
    for (int i = 0; i < int(std::size(kPackageFixes)); ++i)
    {
        if (kPackageFixes[i].op == op)
        {
            return languages() + i;
        }
    }

    return 0;
}

void RuleFix::load(const QJsonObject& fix)
{
    m_kept = {};
    m_keptWhy.clear();
    m_script.clear();
    m_eol = code_edit::ScriptText::Eol::Lf;
    m_fix = 0;
    m_packages.choose({});
    offerPackages();

    if (fix.isEmpty())
    {
        return;
    }

    const auto parsed = RuleParser::fixFromJson(QtJson::fromQt(fix), nullptr);

    if (parsed && parsed->packages)
    {
        m_fix = placeOf(parsed->packages->op);
        m_packages.choose(PushPlanner::packageNames(*parsed->packages).split(u' ', Qt::SkipEmptyParts));
        offerPackages();

        if (m_fix >= languages())
        {
            return;
        }
    }

    const auto& all = fleet::ScriptLanguages::all();
    for (int i = 0; i < languages(); ++i)
    {
        if (all[i].id == fix.value(u"interpreter").toString().toStdString())
        {
            m_fix = i;
        }
    }

    const QByteArray script = fix.value(u"script").toString().toUtf8();
    const auto loaded = code_edit::ScriptText::load(script, code_edit::ScriptText::Eol::Lf);

    m_eol = loaded.eol;

    if (parsed && !parsed->packages && loaded.error.isEmpty())
    {
        m_script = script;
        return;
    }

    m_kept = fix; // a copy without its text, or one this editor can't hold
    m_keptWhy = RuleForm::tr("This fix can't be edited here. %1").arg(loaded.error).trimmed();
}

void RuleFix::offerPackages()
{
    if (const auto op = packageOp())
    {
        m_packages.offer(PushPlanner::packageChoices(m_machines, *op));
    }
}

QStringList RuleFix::all()
{
    QStringList out;

    for (const auto& l : fleet::ScriptLanguages::all())
    {
        out << RuleForm::tr("Script: %1").arg(QString::fromStdString(l.name));
    }

    for (const auto& p : kPackageFixes)
    {
        out << QCoreApplication::translate("RuleForm", p.text);
    }

    return out;
}

std::optional<PackageOp> RuleFix::packageOp() const
{
    if (m_fix < languages())
    {
        return std::nullopt;
    }

    return kPackageFixes[m_fix - languages()].op;
}

bool RuleFix::choose(int fix)
{
    if (fix < 0 || fix >= languages() + int(std::size(kPackageFixes)) || kept())
    {
        return false;
    }

    m_fix = fix;
    offerPackages();
    return true;
}

QString RuleFix::language() const
{
    return packageOp() ? QString() : QString::fromStdString(fleet::ScriptLanguages::all()[m_fix].id);
}

bool RuleFix::takesNames() const
{
    const auto op = packageOp();

    return op && fleet::Packages::takesNames(*op);
}

QString RuleFix::hint() const
{
    const auto op = packageOp();

    return op && takesNames() && !fleet::Packages::needsNames(*op) && m_packages.count() == 0
               ? RuleForm::tr("None chosen: every update that waits.")
               : QString();
}

void RuleFix::show(code_edit::ScriptDocument* in) const
{
    if (in && in->document())
    {
        in->setText(code_edit::ScriptText::load(m_script, m_eol).text);
    }
}

bool RuleFix::read(code_edit::ScriptDocument* from)
{
    if (!from || !from->document() || kept())
    {
        return false;
    }

    const QByteArray now = code_edit::ScriptText::bytes(*from->document(), m_eol);

    if (now == m_script)
    {
        return false; // its colours changed, not its text
    }

    m_script = now;
    return true;
}

QJsonObject RuleFix::object() const
{
    if (kept())
    {
        return m_kept;
    }

    if (const auto op = packageOp())
    {
        fleet::Packages packages
        {
            *op,
            {}
        };

        if (takesNames())
        {
            packages.packages = PushPlanner::packageRefs(m_packages.chosen().join(u' '));
        }

        return { { "packages", QtJson::toQt(fleet::Packages::toJson(packages)) } };
    }

    if (m_script.trimmed().isEmpty())
    {
        return {};
    }

    return { { "interpreter", language() }, { "script", QString::fromUtf8(m_script) } };
}

QString RuleFix::problem() const
{
    const QJsonObject fix = object();
    std::string why;
    const bool good = fix.isEmpty() || RuleParser::fixFromJson(QtJson::fromQt(fix), &why);

    if (kept())
    {
        return good ? m_keptWhy : m_keptWhy + u' ' + RuleForm::said(why);
    }

    return good ? QString() : RuleForm::said(why);
}

} // namespace updraft::fleet_ui

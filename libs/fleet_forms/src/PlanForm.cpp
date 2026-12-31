#include "updraft/fleet_forms/PlanForm.h"

#include "Numbers.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Version.h"
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/Members.h"
#include "updraft/rollout/PlanCodec.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QFileDialog>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <algorithm>
#include <set>

namespace updraft::fleet_ui
{

using rollout::Plan;
using rollout::PlanCodec;
using rollout::Ring;

namespace
{

const Numbers kNumbers[] =
{
    {
        "soak",
        &Ring::soakMinutes,
        nullptr,
        { 0, 30, 60, 240, 720, 1440, 2880, 10080 }
    },
    {
        "failures",
        nullptr,
        &rollout::GuardRail::maxFailurePercent,
        { 0, 1, 2, 5, 10, 20 }
    },
    {
        "results",
        nullptr,
        &rollout::GuardRail::minResults,
        { 1, 2, 3, 5, 10, 20, 50 }
    }
};

const Numbers* numbers(const QString& what)
{
    for (const Numbers& n : kNumbers)
    {
        if (what == QLatin1String(n.what))
        {
            return &n;
        }
    }

    return nullptr;
}

}

QString PlanForm::q(const std::string& s)
{
    return QString::fromStdString(s);
}

PlanForm::PlanForm(QObject* parent)
    : QObject(parent),
      m_pick(
          [](File f)
          {
              return f == PolicyFile
                         ? QFileDialog::getOpenFileName(nullptr, tr("Policy file"), {}, tr("Policies (*.json)"))
                         : QFileDialog::getOpenFileName(nullptr, tr("Script file"));
          }),
      m_rows({ "who", "percent", "groups", "soak", "failures", "results", "problem", "adds" })
{}

void PlanForm::ask(const rollout::Inventory& inv, const Plan& draft, Save save)
{
    if (m_save)
    {
        return emit asked(); // what is filled in stays
    }

    const rollout::VersionChange change = draft.version.value_or(rollout::VersionChange{});

    m_inventory = inv;
    m_plan = draft;
    m_save = std::move(save);
    m_name = q(draft.name);
    m_what = Version;
    m_product = q(change.product);
    m_version = q(change.version);
    m_channel = q(change.channel);
    m_scriptFile.clear();
    m_arguments.clear();
    m_body.reset();
    m_language = q(fleet::ScriptLanguages::ids().front());

    std::set<std::string> groups;

    for (const auto& m : inv.machines)
    {
        groups.insert(m.groups.begin(), m.groups.end());
    }

    for (const Ring& r : draft.rings)
    {
        groups.insert(r.target.groups.begin(), r.target.groups.end());
    }

    m_groups.clear();

    for (const std::string& g : groups)
    {
        m_groups << q(g);
    }

    m_rings.clear();

    for (const Ring& r : draft.rings)
    {
        take(r, m_rings.size());
    }

    usePolicy(q(change.policyFile));

    if (const QStringList all = products(); m_product.isEmpty() && all.size() == 1)
    {
        setProduct(all.first());
    }

    emit asked();
}

void PlanForm::take(const Ring& r, std::size_t at)
{
    const Who who = !r.target.groups.empty() ? Groups : r.target.everyone() ? Everyone : Percent;

    m_rings.insert(m_rings.begin() + std::ptrdiff_t(at), { QStringLiteral("ring-%1").arg(++m_made), who, r });
}

PlanForm::Row* PlanForm::row(const QString& key)
{
    for (Row& r : m_rings)
    {
        if (r.key == key)
        {
            return &r;
        }
    }

    return nullptr;
}

// The rings are worked out anew: what one adds depends on those before it.
void PlanForm::edited()
{
    const Plan currentPlan = plan();
    QList<QVariantMap> rows;

    for (std::size_t i = 0; i < m_rings.size(); ++i)
    {
        const Row& row = m_rings[i];
        const QString why = row.who == Groups && row.ring.target.groups.empty()  ? tr("Tick a group.")
                            : row.who == Percent && row.ring.target.percent == 0 ? tr("From 1 to 100.")
                                                                                 : q(currentPlan.ringProblem(int(i)));
        QStringList groups;

        for (const std::string& g : row.ring.target.groups)
        {
            groups << q(g);
        }

        rows << QVariantMap
        {
            {
                "key",
                row.key
            },
            {
                "who",
                int(row.who)
            },
            {
                "percent",
                row.who == Percent && row.ring.target.percent > 0 ? QString::number(row.ring.target.percent)
                                                                  : QString()
            },
            {
                "groups",
                groups
            },
            {
                "soak",
                row.ring.soakMinutes
            },
            {
                "failures",
                row.ring.guard.maxFailurePercent
            },
            {
                "results",
                row.ring.guard.minResults
            },
            {
                "problem",
                why.isEmpty() ? why : why.at(0).toUpper() + why.mid(1)
            },
            {
                "adds",
                why.isEmpty() ? q(rollout::Members::reachOf(currentPlan, int(i), m_inventory).text()) : QString()
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

QString PlanForm::fixed() const
{
    return m_plan.command ? q(m_plan.change()) : QString();
}

void PlanForm::setName(const QString& n)
{
    m_name = n;
    emit changed();
}

QString PlanForm::nameProblem() const
{
    return m_name.trimmed().size() > 100 ? tr("At most 100 characters.") : QString();
}

QString PlanForm::usualName() const
{
    const bool known = m_plan.command || (m_what == Version ? !m_product.isEmpty() && !m_version.trimmed().isEmpty()
                                                            : m_body.has_value());

    return known ? q(plan().change()) : QString();
}

void PlanForm::setWhat(int w)
{
    m_what = w == Script ? Script : Version;
    edited();
}

const ProductPolicy* PlanForm::known() const
{
    if (!m_policy)
    {
        return nullptr;
    }

    const auto it = m_policy->products.find(m_product.toStdString());

    return it == m_policy->products.end() ? nullptr : &it->second;
}

QStringList PlanForm::products() const
{
    std::set<std::string> names;

    if (m_policy)
    {
        for (const auto& [name, p] : m_policy->products)
        {
            names.insert(name);
        }
    }

    for (const auto& m : m_inventory.machines)
    {
        for (const auto& [name, p] : m.products)
        {
            names.insert(name);
        }
    }

    if (!m_product.isEmpty())
    {
        names.insert(m_product.toStdString());
    }

    QStringList out;

    for (const std::string& n : names)
    {
        out << q(n);
    }

    return out;
}

void PlanForm::setProduct(const QString& p)
{
    m_product = p;

    if (const QStringList texts = channels(); !texts.contains(m_channel) && !texts.isEmpty())
    {
        m_channel = texts.first();
    }

    edited();
}

QStringList PlanForm::versions() const
{
    QStringList out = m_library ? m_library(m_product) : QStringList();

    if (const ProductPolicy* policy = known())
    {
        for (const auto& [channel, target] : policy->channels)
        {
            out << q(target.version.toString());

            if (target.next)
            {
                out << q(target.next->toString());
            }
        }
    }

    out.removeDuplicates();
    return out;
}

void PlanForm::setVersion(const QString& v)
{
    m_version = v;
    edited();
}

QString PlanForm::versionProblem() const
{
    return m_version.trimmed().isEmpty() || base::Version::parse(m_version.trimmed().toStdString())
               ? QString()
               : tr("A version looks like 2.1.0.");
}

QStringList PlanForm::channels() const
{
    QStringList out;

    if (const ProductPolicy* policy = known())
    {
        for (const auto& [channel, target] : policy->channels)
        {
            out << q(channel);
        }
    }

    if (!m_channel.isEmpty() && !out.contains(m_channel))
    {
        out << m_channel;
    }

    return out;
}

void PlanForm::setChannel(const QString& c)
{
    m_channel = c;
    edited();
}

void PlanForm::choosePolicy()
{
    if (const QString pick = m_pick(PolicyFile); !pick.isEmpty())
    {
        usePolicy(pick);
    }
}

void PlanForm::usePolicy(const QString& file)
{
    m_policyFile = file;

    const auto text = file.isEmpty() ? std::nullopt : base::Fs::readFile(file.toStdString(), 4 << 20);

    m_policy.reset();

    if (text)
    {
        if (auto policy = Policy::fromJson(std::string_view(*text)))
        {
            m_policy = std::move(*policy);
        }
    }

    edited();
}

void PlanForm::chooseScript()
{
    if (const QString pick = m_pick(ScriptFile); !pick.isEmpty())
    {
        useScript(pick);
    }
}

void PlanForm::useScript(const QString& file)
{
    m_scriptFile = file;
    m_body = base::Fs::readFile(file.toStdString(), fleet::Script::kMaxBody);

    if (const auto languages =
            m_body ? fleet::ScriptLanguages::detect(file.toStdString(), *m_body) : fleet::ScriptLanguages::Detected();
        !languages.id.empty())
    {
        m_language = q(languages.id);
    }

    edited();
}

QString PlanForm::scriptProblem() const
{
    return m_scriptFile.isEmpty() || m_body ? QString() : tr("Can't be read. A script has at most 48 KiB.");
}

QStringList PlanForm::languages() const
{
    QStringList out;

    for (const std::string& id : fleet::ScriptLanguages::ids())
    {
        out << q(fleet::ScriptLanguages::displayName(id));
    }

    return out;
}

int PlanForm::language() const
{
    const auto& ids = fleet::ScriptLanguages::ids();

    return int(std::ranges::find(ids, m_language.toStdString()) - ids.begin());
}

void PlanForm::setLanguage(int i)
{
    const auto& ids = fleet::ScriptLanguages::ids();

    if (i < 0 || i >= int(ids.size()))
    {
        return;
    }

    m_language = q(ids[std::size_t(i)]);
    edited();
}

void PlanForm::setArguments(const QString& a)
{
    m_arguments = a;
    edited();
}

QString PlanForm::argumentsProblem() const
{
    if (m_arguments.count(u'"') % 2)
    {
        return tr("A quotation mark is not closed.");
    }

    return base::Process::splitCommand(m_arguments.toStdString()).size() > fleet::Script::kMaxArgs
               ? tr("At most %1 arguments.").arg(fleet::Script::kMaxArgs)
               : QString();
}

void PlanForm::addRing()
{
    if (!mayAdd())
    {
        return;
    }

    const bool stays = !m_rings.empty() && m_rings.back().who == Everyone;
    int widest = 0;

    for (const Row& r : m_rings)
    {
        if (r.who == Percent)
        {
            widest = std::max(widest, r.ring.target.percent);
        }
    }

    Ring next = m_rings.empty() ? *PlanCodec::ringFromText("5%") : m_rings.back().ring;

    next.target =
    {
        100,
        {}
    };

    for (const int p : { 50, 25, 10, 5, 1 })
    {
        if (p > widest)
        {
            next.target.percent = p;
        }
    }

    if (stays && next.target.everyone())
    {
        next.target.percent = std::min(99, widest + 1);
    }

    take(next, m_rings.size() - std::size_t(stays));
    edited();
}

void PlanForm::removeRing(const QString& ring)
{
    if (m_rings.size() < 2)
    {
        return;
    }

    const auto hasKey = [&](const Row& r)
    {
        return r.key == ring;
    };

    std::erase_if(m_rings, hasKey);
    edited();
}

void PlanForm::setWho(const QString& ring, int who)
{
    Row* currentRow = row(ring);

    if (!currentRow || currentRow->who == who || who < Everyone || who > Groups)
    {
        return;
    }

    currentRow->who = Who(who);
    currentRow->ring.target =
    {
        currentRow->who == Everyone ? 100 : 0,
        {}
    };
    edited();
}

void PlanForm::setPercent(const QString& ring, const QString& percent)
{
    Row* currentRow = row(ring);

    if (!currentRow || currentRow->who != Percent)
    {
        return;
    }

    bool ok = false;
    const int n = percent.trimmed().toInt(&ok);

    currentRow->ring.target.percent = ok && n >= 1 && n <= 100 ? n : 0;
    edited();
}

void PlanForm::toggleGroup(const QString& ring, const QString& group)
{
    Row* currentRow = row(ring);

    if (!currentRow || currentRow->who != Groups)
    {
        return;
    }

    auto& groups = currentRow->ring.target.groups;
    if (std::erase(groups, group.toStdString()) == 0)
    {
        groups.push_back(group.toStdString());
    }

    edited();
}

void PlanForm::setNumber(const QString& ring, const QString& what, int value)
{
    Row* currentRow = row(ring);
    const Numbers* currentNumbers = numbers(what);

    if (!currentRow || !currentNumbers)
    {
        return;
    }

    (currentNumbers->plain ? currentRow->ring.*currentNumbers->plain : currentRow->ring.guard.*currentNumbers->guard) =
        value;
    edited();
}

QVariantList PlanForm::choices(const QString& what, int now) const
{
    const Numbers* currentNumbers = numbers(what);

    if (!currentNumbers)
    {
        return {};
    }

    QList<int> values = currentNumbers->usual;

    if (!values.contains(now))
    {
        values << now;
    }

    std::ranges::sort(values);

    QVariantList out;

    for (const int v : values)
    {
        out << QVariantMap
        {
            {
                "value",
                v
            },
            {
                "text",
                what == u"soak" ? (v == 0 ? tr("No wait")
                                          : q(rollout::Judge::duration(std::chrono::minutes(v))))
                : what == u"failures" ? tr("%1%").arg(v)
                                      : QString::number(v)
            }
        };
    }

    return out;
}

Plan PlanForm::plan() const
{
    Plan plan = m_plan;

    plan.rings.clear();

    for (const Row& r : m_rings)
    {
        plan.rings.push_back(r.ring);
    }

    if (!m_plan.command)
    {
        plan.version.reset();
        plan.command.reset();

        const std::string typed = m_version.trimmed().toStdString();
        const auto version = base::Version::parse(typed);
        if (m_what == Version)
        {
            plan.version = rollout::VersionChange
            {
                m_product.toStdString(), version ? version->toString() : typed, m_channel.toStdString(),
                m_policyFile.isEmpty() ? std::string() : base::Fs::absolutePath(m_policyFile.toStdString())
            };
        }
        else
        {
            rollout::CommandChange change;
            change.command.action = fleet::CommandAction::RunScript;
            change.command.script.body = m_body.value_or(std::string());
            change.command.script.interpreter = m_language.toStdString();
            change.command.script.args = base::Process::splitCommand(m_arguments.toStdString());

            plan.command = std::move(change);
        }
    }

    plan.name = m_name.trimmed().toStdString();

    if (plan.name.empty())
    {
        plan.name = plan.change();
    }

    return plan;
}

QStringList PlanForm::cautions() const
{
    QStringList out;

    if (whyNot().isEmpty())
    {
        for (const std::string& w : rollout::Members::warnings(plan(), m_inventory))
        {
            out << q(w) + u'.';
        }
    }

    return out;
}

QString PlanForm::whyNot() const
{
    if (!m_plan.command && m_what == Version)
    {
        if (m_policyFile.isEmpty())
        {
            return tr("Choose the policy file.");
        }

        if (m_product.isEmpty())
        {
            return tr("Choose the product.");
        }

        if (m_version.trimmed().isEmpty())
        {
            return tr("Give the version.");
        }
    }

    if (!m_plan.command && m_what == Script && m_scriptFile.isEmpty())
    {
        return tr("Choose the script.");
    }

    for (const QString& why :
    {
        nameProblem(), m_what == Version ? policyProblem() : scriptProblem(),
        m_what == Version ? versionProblem() : argumentsProblem()
    })
    {
        if (!why.isEmpty())
        {
            return why;
        }
    }

    for (int i = 0; i < m_rows.count(); ++i)
    {
        if (const QString why = m_rows.rows()[i].value(QStringLiteral("problem")).toString(); !why.isEmpty())
        {
            return tr("Ring %1: %2").arg(i + 1).arg(why);
        }
    }

    const Plan currentPlan = plan();
    std::string why = currentPlan.problem();

    if (why.empty())
    {
        PlanCodec::decode(PlanCodec::encode(currentPlan), &why); // the script too, by the agents' own rules
    }

    if (why.empty())
    {
        return {};
    }

    const QString said = q(why);

    return said.at(0).toUpper() + said.mid(1) + u'.';
}

void PlanForm::save()
{
    if (!m_save || !whyNot().isEmpty())
    {
        return;
    }

    const Save then = std::exchange(m_save, {});
    const Plan currentPlan = plan();

    emit finished();
    then(currentPlan);
}

} // namespace updraft::fleet_ui

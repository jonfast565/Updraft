#include "updraft/fleet_ui/PlanForm.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/rollout/Judge.h"

#include <QFileDialog>
#include <algorithm>
#include <set>

namespace updraft::fleet_ui
{

using rollout::Plan;
using rollout::PlanCodec;
using rollout::Ring;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

// What a ring's numbers are chosen from, and how one is said.
struct Numbers
{
    const char* what;
    int Ring::* plain;
    int rollout::GuardRail::* guard;
    QList<int> usual;
};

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

} // namespace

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

    const rollout::VersionChange v = draft.version.value_or(rollout::VersionChange{});
    m_inventory = inv;
    m_plan = draft;
    m_save = std::move(save);
    m_name = q(draft.name);
    m_what = Version;
    m_product = q(v.product);
    m_version = q(v.version);
    m_channel = q(v.channel);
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

    usePolicy(q(v.policyFile));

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
    const Plan p = plan();
    QList<QVariantMap> rows;

    for (std::size_t i = 0; i < m_rings.size(); ++i)
    {
        const Row& r = m_rings[i];
        const QString why = r.who == Groups && r.ring.target.groups.empty()  ? tr("Tick a group.")
                            : r.who == Percent && r.ring.target.percent == 0 ? tr("From 1 to 100.")
                                                                             : q(p.ringProblem(int(i)));
        QStringList groups;

        for (const std::string& g : r.ring.target.groups)
        {
            groups << q(g);
        }

        rows << QVariantMap
        {
            {
                "key",
                r.key
            },
            {
                "who",
                int(r.who)
            },
            {
                "percent",
                r.who == Percent && r.ring.target.percent > 0 ? QString::number(r.ring.target.percent) : QString()
            },
            {
                "groups",
                groups
            },
            {
                "soak",
                r.ring.soakMinutes
            },
            {
                "failures",
                r.ring.guard.maxFailurePercent
            },
            {
                "results",
                r.ring.guard.minResults
            },
            {
                "problem",
                why.isEmpty() ? why : why.at(0).toUpper() + why.mid(1)
            },
            {
                "adds",
                why.isEmpty() ? q(rollout::Members::reachOf(p, int(i), m_inventory).text()) : QString()
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

// ---- what goes out ------------------------------------------------------------------------------------------------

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

    if (const QStringList c = channels(); !c.contains(m_channel) && !c.isEmpty())
    {
        m_channel = c.first();
    }

    edited();
}

QStringList PlanForm::versions() const
{
    QStringList out;

    if (const ProductPolicy* p = known())
    {
        for (const auto& [channel, target] : p->channels)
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

    if (const ProductPolicy* p = known())
    {
        for (const auto& [channel, target] : p->channels)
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
    if (const QString f = m_pick(PolicyFile); !f.isEmpty())
    {
        usePolicy(f);
    }
}

void PlanForm::usePolicy(const QString& file)
{
    m_policyFile = file;
    const auto text = file.isEmpty() ? std::nullopt : base::Fs::readFile(file.toStdString(), 4 << 20);
    m_policy.reset();

    if (text)
    {
        if (auto p = Policy::fromJson(std::string_view(*text)))
        {
            m_policy = std::move(*p);
        }
    }

    edited();
}

void PlanForm::chooseScript()
{
    if (const QString f = m_pick(ScriptFile); !f.isEmpty())
    {
        useScript(f);
    }
}

void PlanForm::useScript(const QString& file)
{
    m_scriptFile = file;
    m_body = base::Fs::readFile(file.toStdString(), fleet::Script::kMaxBody);

    if (const auto d =
            m_body ? fleet::ScriptLanguages::detect(file.toStdString(), *m_body) : fleet::ScriptLanguages::Detected();
        !d.id.empty())
    {
        m_language = q(d.id);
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
    return int(std::find(ids.begin(), ids.end(), m_language.toStdString()) - ids.begin());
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

// ---- the rings ----------------------------------------------------------------------------------------------------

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

    std::erase_if(m_rings,
                  [&](const Row& r)
                  {
                      return r.key == ring;
                  });
    edited();
}

void PlanForm::setWho(const QString& ring, int who)
{
    Row* r = row(ring);

    if (!r || r->who == who || who < Everyone || who > Groups)
    {
        return;
    }

    r->who = Who(who);
    r->ring.target =
    {
        r->who == Everyone ? 100 : 0,
        {}
    };
    edited();
}

void PlanForm::setPercent(const QString& ring, const QString& percent)
{
    Row* r = row(ring);

    if (!r || r->who != Percent)
    {
        return;
    }

    bool ok = false;
    const int n = percent.trimmed().toInt(&ok);
    r->ring.target.percent = ok && n >= 1 && n <= 100 ? n : 0;
    edited();
}

void PlanForm::toggleGroup(const QString& ring, const QString& group)
{
    Row* r = row(ring);

    if (!r || r->who != Groups)
    {
        return;
    }

    auto& g = r->ring.target.groups;
    if (std::erase(g, group.toStdString()) == 0)
    {
        g.push_back(group.toStdString());
    }

    edited();
}

void PlanForm::setNumber(const QString& ring, const QString& what, int value)
{
    Row* r = row(ring);
    const Numbers* n = numbers(what);

    if (!r || !n)
    {
        return;
    }

    (n->plain ? r->ring.*n->plain : r->ring.guard.*n->guard) = value;
    edited();
}

QVariantList PlanForm::choices(const QString& what, int now) const
{
    const Numbers* n = numbers(what);

    if (!n)
    {
        return {};
    }

    QList<int> values = n->usual;

    if (!values.contains(now))
    {
        values << now;
    }

    std::sort(values.begin(), values.end());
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

// ---- all of it ----------------------------------------------------------------------------------------------------

Plan PlanForm::plan() const
{
    Plan p = m_plan;
    p.rings.clear();

    for (const Row& r : m_rings)
    {
        p.rings.push_back(r.ring);
    }

    if (!m_plan.command)
    {
        p.version.reset();
        p.command.reset();

        const std::string typed = m_version.trimmed().toStdString();
        const auto version = base::Version::parse(typed);
        if (m_what == Version)
        {
            p.version = rollout::VersionChange
            {
                m_product.toStdString(), version ? version->toString() : typed, m_channel.toStdString(),
                m_policyFile.isEmpty() ? std::string() : base::Fs::absolutePath(m_policyFile.toStdString())
            };
        }
        else
        {
            rollout::CommandChange c;
            c.command.action = fleet::CommandAction::RunScript;
            c.command.script.body = m_body.value_or(std::string());
            c.command.script.interpreter = m_language.toStdString();
            c.command.script.args = base::Process::splitCommand(m_arguments.toStdString());
            p.command = std::move(c);
        }
    }

    p.name = m_name.trimmed().toStdString();

    if (p.name.empty())
    {
        p.name = p.change();
    }

    return p;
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

    const Plan p = plan();
    std::string why = p.problem();

    if (why.empty())
    {
        PlanCodec::decode(PlanCodec::encode(p), &why); // the script too, by the agents' own rules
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
    const Plan p = plan();
    emit finished();
    then(p);
}

} // namespace updraft::fleet_ui

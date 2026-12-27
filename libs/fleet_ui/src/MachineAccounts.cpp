#include "updraft/fleet_ui/MachineAccounts.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet_ui/FleetSorting.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/results/RefusalWords.h"

#include <QJsonDocument>
#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;

MachineAccounts::MachineAccounts(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_settings(core->client()),
      m_rows({ "name", "line", "end", "ticked", "tone" })
{
    connect(&m_settings, &FleetSettings::machineLoaded, this, &MachineAccounts::changed);
    connect(&m_settings, &FleetSettings::said, core, &ConsoleCore::showNotice);
}

void MachineAccounts::show(const QString& machine, const QJsonObject& report, const QJsonArray& terms)
{
    if (machine != m_machine)
    {
        m_chosen.clear();
    }

    m_machine = machine;
    m_report = read(report);
    m_terms.clear();

    for (const QJsonValue& v : terms)
    {
        if (auto term = AdminTerm::read(QtJson::fromQt(v.toObject())); term && term->state != AdminTerm::State::Ended)
        {
            m_terms.push_back(std::move(*term));
        }
    }

    rebuild();
}

std::optional<AccountReport> MachineAccounts::read(const QJsonObject& report)
{
    const auto nullopt = report.isEmpty()
                             ? std::nullopt
                             : base::Json::parse(QJsonDocument(report).toJson(QJsonDocument::Compact).toStdString());
    return nullopt ? AccountReport::read(*nullopt) : std::nullopt;
}

QString MachineAccounts::said(const std::string& refusal)
{
    if (refusal.empty())
    {
        return {};
    }

    QString words = QString::fromStdString(results::RefusalWords::of(refusal));
    words[0] = words[0].toUpper();
    return words + QLatin1Char('.');
}

const AdminTerm* MachineAccounts::term(const std::string& account) const
{
    const auto hasAccount = [&](const AdminTerm& one)
    {
        return one.account == account;
    };

    const auto found = std::ranges::find_if(m_terms, hasAccount);
    return found == m_terms.end() ? nullptr : &*found;
}

QString MachineAccounts::termLine(const AdminTerm& t)
{
    if (t.state == AdminTerm::State::Kept)
    {
        return tr("Administrator rights not taken back: %1")
            .arg(QString::fromStdString(results::RefusalWords::of(t.trouble)));
    }

    const auto until = QDateTime::fromString(QString::fromStdString(t.until), Qt::ISODate);
    const QString when = QLocale().toString(until.toLocalTime(), QLocale::ShortFormat);
    const QString who = t.how == "ahead"
                            ? tr("allowed beforehand")
                            : tr("allowed by %1").arg(QString::fromStdString(ApproverLabel::revealed(t.by)));
    const QString line = until < QDateTime::currentDateTimeUtc()
                             ? tr("Administrator, was to end %1; the machine has not said so yet").arg(when)
                             : tr("Administrator until %1, %2").arg(when, who);
    return t.why.empty() ? line
                         : QStringLiteral("%1: %2").arg(line, QString::fromStdString(ApproverLabel::revealed(t.why)));
}

int MachineAccounts::toneOf(const AdminTerm& t)
{
    return int(t.state == AdminTerm::State::Kept ? ui_style::Tone::Danger : ui_style::Tone::Warning);
}

void MachineAccounts::rebuild()
{
    QList<QVariantMap> rows;

    if ((!m_report || !m_report->find(m_chosen.toStdString())) && !term(m_chosen.toStdString()))
    {
        m_chosen.clear();
    }

    for (const auto& a : m_report ? m_report->accounts : std::vector<AccountReport::Account>{})
    {
        QStringList line;
        const AdminTerm* adminTerm = term(a.name);

        if (adminTerm)
        {
            line << termLine(*adminTerm);
        }
        else if (a.admin == Is::Yes)
        {
            line << tr("Administrator");
        }

        if (a.admin == Is::Unknown)
        {
            line << tr("Perhaps an administrator");
        }

        const auto when = QDateTime::fromString(QString::fromStdString(a.last), Qt::ISODate);
        if (a.last == "never")
        {
            line << tr("never signed in");
        }
        else if (when.isValid())
        {
            line << tr("last signed in %1").arg(MachinesModel::relativeTime(when, QDateTime::currentDateTimeUtc()));
        }

        QString text = line.join(QStringLiteral(", "));

        if (!text.isEmpty())
        {
            text[0] = text[0].toUpper();
        }

        const QString name = QString::fromStdString(a.name);
        rows << QVariantMap
        {
            {
                "key",
                name
            },
            {
                "name",
                name
            },
            {
                "line",
                text
            },
            {
                "end",
                a.enabled == Is::No        ? tr("Locked")
                : a.enabled == Is::Unknown ? tr("Unknown")
                                           : QString()
            },
            {
                "ticked",
                name == m_chosen
            },
            {
                "tone",
                adminTerm ? toneOf(*adminTerm) : 1
            }
        };
    }

    for (const AdminTerm& t : m_terms)
    {
        // of an account that isn't reported
        if (m_report && m_report->find(t.account))
        {
            continue;
        }

        const QString name = QString::fromStdString(t.account);
        rows << QVariantMap
        {
            {
                "key",
                name
            },
            {
                "name",
                name
            },
            {
                "line",
                termLine(t)
            },
            {
                "end",
                QString()
            },
            {
                "ticked",
                name == m_chosen
            },
            {
                "tone",
                toneOf(t)
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

QString MachineAccounts::note() const
{
    if (!m_report)
    {
        return m_terms.empty() ? QString() : tr("The machine doesn't report its accounts.");
    }

    if (!m_report->reason.empty())
    {
        return m_report->reason == "unsupported"         ? tr("This system's accounts can't be read.")
               : m_report->reason == "domain-controller" ? tr("A domain controller has only the domain's accounts.")
                                                         : tr("The machine could not read them.");
    }

    return m_report->whole ? QString() : tr("There are more than these.");
}

QString MachineAccounts::lockNote()
{
    return tr("Who is signed in stays signed in until they sign out.");
}

QString MachineAccounts::adminNote()
{
    return tr(
        "Until then they can change anything there, Updraft included. The rights are taken back; what was set up with them stays, and what is open then can keep them until they sign out.");
}

QString MachineAccounts::refusal(const fleet::AccountChange& c) const
{
    if (c.name.empty())
    {
        return tr("Choose an account first.");
    }

    if (!m_report)
    {
        return {}; // the machine decides
    }

    return said(c.refusal(*m_report));
}

QVariantList MachineAccounts::acts() const
{
    const AccountReport::Account* account = m_report ? m_report->find(m_chosen.toStdString()) : nullptr;
    const auto act = [&](Op op, const QString& text)
    {
        const QString why = refusal({ op, m_chosen.toStdString() });
        return QVariantMap
        {
            { "op", QString::fromStdString(fleet::AccountChange::opName(op)) },
            { "text", text },
            { "on", why.isEmpty() },
            { "why", why }
        };
    };

    return
    {
        account && account->enabled == Is::No ? act(Op::Unlock, tr("Unlock…")) : act(Op::Lock, tr("Lock…")),
        account && account->admin == Is::No ? act(Op::Admin, tr("Make administrator…"))
                                            : act(Op::NoAdmin, tr("Take administrator rights…")),
        aheadAct()
    };
}

namespace
{

const QString kAhead = QStringLiteral("self_service.admin");

}

base::Json MachineAccounts::ahead() const
{
    const base::Json& all = m_settings.machineId() == m_machine
                                ? m_settings.machine()["settings"][kAhead.toStdString()]["value"]
                                : base::Json();
    return all.isObject() ? all : base::Json(base::Json::Object{});
}

QVariantMap MachineAccounts::aheadAct() const
{
    const std::string name = m_chosen.toStdString();
    const bool may = !name.empty() && ahead().contains(name);
    const base::Json& all = m_settings.machine();
    const QString note = FleetSettings::noteFor(all, kAhead);
    const AccountReport::Account* account = m_report ? m_report->find(name) : nullptr;
    QString why = name.empty() ? tr("Choose an account first.") : m_core->sorting()->whyNotApprove();

    if (why.isEmpty() && (m_settings.machineId() != m_machine || !all.isObject()))
    {
        why = tr("The machine's settings are not known yet.");
    }

    if (why.isEmpty() && note == u"Locked there")
    {
        why = tr("The machine's owner has locked this setting.");
    }

    if (why.isEmpty() && note == u"Not possible there")
    {
        why = tr("Not possible there.");
    }

    if (why.isEmpty() && !may && account && account->fixed != AccountReport::Fixed::No)
    {
        why = said("system-account");
    }

    if (why.isEmpty() && !may && account && account->admin == Is::Yes && !term(name))
    {
        why = tr("It is an administrator already.");
    }

    if (const base::Json& value = all["settings"]["accounts.enabled"]["value"];
        why.isEmpty() && !may && value.isBool() && !value.asBool())
    {
        why = said("accounts-off");
    }

    return
    {
        { "op", may ? "unlet" : "let" },
        { "text", may ? tr("Don't let them become administrator…") : tr("Let them become administrator…") },
        { "on", why.isEmpty() },
        { "why", why }
    };
}

QString MachineAccounts::letTitle() const
{
    return tr("Let %1 become administrator").arg(m_chosen);
}

void MachineAccounts::setAhead(std::optional<int> minutes)
{
    m_settings.freshOf(m_machine, kAhead,
                       [this, minutes, account = m_chosen.toStdString(), machine = m_machine](const base::Json& now)
                       {
                           base::Json value = base::Json::Object{};

                           for (const auto& [name, most] : now.object())
                           {
                               if (name != account)
                               {
                                   value.set(name, most);
                               }
                           }

                           if (minutes)
                           {
                               value.set(account, *minutes);
                           }

                           emit m_core->settingWanted(machine, kAhead, value);
                       });
}

void MachineAccounts::let()
{
    if (aheadAct()[QStringLiteral("on")].toBool() && m_most.value())
    {
        setAhead(m_most.value());
    }
}

void MachineAccounts::choose(const QString& name)
{
    m_chosen = name;

    if (m_core->sorting()->whyNotApprove().isEmpty())
    {
        m_settings.loadMachine(m_machine);
    }

    rebuild();
}

void MachineAccounts::act(const QString& op)
{
    if (op == u"let" || op == u"unlet")
    {
        if (!aheadAct()[QStringLiteral("on")].toBool())
        {
            return;
        }

        if (op == u"unlet")
        {
            return setAhead(std::nullopt);
        }

        m_most.set(60);
        emit letAsked();
        return;
    }

    const auto what = fleet::AccountChange::opFrom(op.toStdString());
    const fleet::AccountChange change{ what.value_or(Op::Lock), m_chosen.toStdString() };

    if (!what || !refusal(change).isEmpty())
    {
        return;
    }

    if (*what == Op::Admin)
    {
        emit m_core->adminWanted(m_machine, m_chosen, 60); // its form asks for how long
    }
    else
    {
        m_core->changeAccount(m_machine, change);
    }
}

} // namespace updraft::fleet_ui

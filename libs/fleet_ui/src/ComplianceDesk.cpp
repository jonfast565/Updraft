#include "updraft/fleet_ui/ComplianceDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/ChartItem.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ComplianceFigures.h"
#include "updraft/fleet_ui/RuleList.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/results/FleetCsv.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"

#include "compliance/RuleFiles.h"
#include "compliance/TickedMachines.h"

#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>

namespace updraft::fleet_ui
{

using fleet::RuleParser;
using ui_style::Tone;

ComplianceDesk::ComplianceDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_list({ "text", "line", "tone", "rate" }),
      m_files(std::make_unique<RuleFiles>(core)),
      m_failing(std::make_unique<TickedMachines>()),
      m_excepted(std::make_unique<TickedMachines>()),
      m_days({ "name", "value" })
{
    m_ask = [](const SureQuestion&, const std::function<void()>&) {}; // nobody to ask: nothing is given up

    m_askPath = [](File f)
    {
        if (f == ImportFile)
        {
            return QFileDialog::getOpenFileName(nullptr, tr("Import rules"), {}, tr("Rules (*.json *.rules *.txt)"));
        }

        if (f == RulesFile)
        {
            return QFileDialog::getSaveFileName(nullptr, tr("Export the rules (readable only by you)"),
                                                QStringLiteral("rules.json"), QStringLiteral("JSON (*.json)"));
        }

        return QFileDialog::getSaveFileName(nullptr, tr("Export (readable only by you)"),
                                            QStringLiteral("compliance.csv"), QStringLiteral("CSV (*.csv)"));
    };

    connect(core->client(), &QtFleetClient::complianceChanged, this, &ComplianceDesk::refresh);
    connect(core->client(), &QtFleetClient::connectionChanged, this, &ComplianceDesk::changed);
    connect(core, &ConsoleCore::rulesChanged, this, &ComplianceDesk::changed);
    connect(core->session(), &SessionController::changed, this, &ComplianceDesk::changed);
}

void ComplianceDesk::refresh()
{
    m_got = true;
    m_results = m_core->client()->compliance().value(u"rules").toArray();
    show();
    loadHistory();
}

void ComplianceDesk::empty()
{
    m_got = m_gotDays = false;
    m_results = {};
    m_points.clear();
    m_days.put({});
    m_chosen.clear();
    m_search.clear();
    m_failing->clear();
    m_excepted->clear();
    show();
}

void ComplianceDesk::show()
{
    QList<QVariantMap> rows;

    const QString trimmed = m_search.trimmed();
    for (const QJsonValue& v : m_results)
    {
        const QJsonObject object = v.toObject();

        const QString id = object.value(u"id").toString();
        const QString title = object.value(u"title").toString();
        if (!trimmed.isEmpty() && !title.contains(trimmed, Qt::CaseInsensitive) &&
            !id.contains(trimmed, Qt::CaseInsensitive))
        {
            continue;
        }

        rows << resultRow(object);
    }

    m_list.put(rows);

    if (m_list.rowOf(m_chosen) < 0)
    {
        choose(rows.isEmpty() ? QString() : rows.first().value("key").toString());
    }

    showMachines();
}

QVariantMap ComplianceDesk::resultRow(const QJsonObject& object)
{
    const int fail = object.value(u"fail").toInt();
    const int unknown = object.value(u"unknown").toInt();
    const int excepted = object.value(u"excepted").toInt();
    QStringList line;

    if (fail > 0)
    {
        line << tr("%1 failing").arg(fail);
    }

    if (unknown > 0)
    {
        line << tr("%1 unknown").arg(unknown);
    }

    if (excepted > 0)
    {
        line << tr("%1 excepted").arg(excepted);
    }

    const bool any = ComplianceFigures::passRate(object) >= 0;
    return
    {
        { "key", object.value(u"id").toString() },
        { "text", object.value(u"title").toString() },
        {
            "line", !line.isEmpty() ? line.join(QStringLiteral(", "))
                    : any           ? tr("All pass")
                                    : tr("No machines")
        },
        { "tone", int(fail > 0 ? Tone::Danger : Tone::Neutral) },
        { "rate", ComplianceFigures::rateText(object) }
    };
}

QJsonObject ComplianceDesk::result() const
{
    for (const QJsonValue& v : m_results)
    {
        if (v[u"id"].toString() == m_chosen)
        {
            return v.toObject();
        }
    }

    return {};
}

QJsonObject ComplianceDesk::rule() const
{
    for (const QJsonValue& v : m_core->rules())
    {
        if (v[u"id"].toString() == m_chosen)
        {
            return v.toObject();
        }
    }

    return {};
}

void ComplianceDesk::showMachines()
{
    const QJsonObject object = result();

    const auto all = [](const QJsonObject& o)
    {
        return QVariantMap{ { "line", o.value(u"evidence").toString() }, { "end", QString() } };
    };

    m_failing->put(object.value(u"failing").toArray(), all);

    const auto showExcepted = [](const QJsonObject& o)
    {
        const QString by = o.value(u"by").toString();
        QStringList line
        {
            o.value(u"reason").toString(), by.isEmpty() ? QString() : tr("allowed by %1").arg(by),
            o.value(u"evidence").toString()
        };

        line.removeAll(QString());

        return QVariantMap
        {
            { "line", line.join(QStringLiteral(" · ")) },
            { "end", tr("Until %1").arg(o.value(u"until").toString()) }
        };
    };

    m_excepted->put(object.value(u"excepted_machines").toArray(), showExcepted);
    emit changed();
}

void ComplianceDesk::setSearch(const QString& s)
{
    m_search = s;
    show();
}

void ComplianceDesk::choose(const QString& rule)
{
    if (rule == m_chosen || (!rule.isEmpty() && m_list.rowOf(rule) < 0))
    {
        return;
    }

    m_chosen = rule;
    m_failing->clear();
    m_excepted->clear();
    m_points.clear();
    m_days.put({});
    m_gotDays = false;
    showMachines();
    loadHistory();
}

int ComplianceDesk::state() const
{
    if (m_list.count() > 0)
    {
        return Shown;
    }

    if (!m_results.isEmpty())
    {
        return NoMatch;
    }

    if (!m_got)
    {
        return m_core->client()->problem().isEmpty() ? Loading : Failed;
    }

    return Empty;
}

QString ComplianceDesk::title() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Empty,
            tr("No rules yet")
        },
        {
            NoMatch,
            tr("Nothing fits")
        },
        {
            Failed,
            tr("The rules can't be loaded")
        }
    };

    return titles.value(state());
}

QString ComplianceDesk::words() const
{
    if (state() == Failed)
    {
        return m_core->client()->problem();
    }

    return state() == Empty ? tr("A rule says what a machine has to report to be compliant.") : QString();
}

QString ComplianceDesk::condition() const
{
    QJsonObject bare = rule();

    bare.remove(u"fix"); // a viewer's copy of it has no text

    const auto parsed = RuleParser::fromJson(QtJson::fromQt(bare), nullptr);

    if (!parsed)
    {
        return {};
    }

    const auto text = fleet::RuleLanguage::printRule(*parsed);

    return text ? QString::fromStdString(*text)
                : tr("It checks a fact the rule language has no name for: %1").arg(bare.value(u"fact").toString());
}

QString ComplianceDesk::counts() const
{
    const QJsonObject object = result();

    if (object.isEmpty())
    {
        return {};
    }

    if (ComplianceFigures::passRate(object) < 0)
    {
        return tr("No machine to check yet");
    }

    QStringList out
    {
        tr("%1 pass (%2)").arg(object.value(u"pass").toInt()).arg(ComplianceFigures::rateText(object)),
        tr("%1 failing").arg(object.value(u"fail").toInt()), tr("%1 unknown").arg(object.value(u"unknown").toInt())
    };

    if (const int excepted = object.value(u"excepted").toInt())
    {
        out << tr("%1 excepted").arg(excepted);
    }

    return out.join(QStringLiteral(", "));
}

void ComplianceDesk::setView(int view)
{
    if (view < Failing || view > History)
    {
        return;
    }

    m_view = view;
    emit changed();
}

QStringList ComplianceDesk::views() const
{
    const auto with = [](const QString& name, int n)
    {
        return n > 0 ? tr("%1 (%2)").arg(name).arg(n) : name;
    };

    return { with(tr("Failing"), m_failing->count()), with(tr("Excepted"), m_excepted->count()), tr("History") };
}

QStringList ComplianceDesk::targets() const
{
    return m_failing->ticks() == 0 ? m_failing->all() : m_failing->ticked();
}

void ComplianceDesk::tick(const QString& machine)
{
    if (m_view == History)
    {
        return;
    }

    (m_view == Failing ? m_failing : m_excepted)->tick(machine);
    showMachines();
}

QString ComplianceDesk::fixText() const
{
    if (m_failing->count() == 0)
    {
        return tr("Run fix…");
    }

    return m_failing->ticks() == 0 ? tr("Run fix on %1 failing…").arg(m_failing->count())
                                   : tr("Run fix on %1 selected…").arg(m_failing->ticks());
}

QString ComplianceDesk::sendText() const
{
    if (m_failing->count() == 0)
    {
        return tr("Send…");
    }

    return m_failing->ticks() == 0 ? tr("Send to %1 failing…").arg(m_failing->count())
                                   : tr("Send to %1 selected…").arg(m_failing->ticks());
}

QString ComplianceDesk::exceptText() const
{
    return m_failing->ticks() == 0 ? tr("Except…") : tr("Except %1 selected…").arg(m_failing->ticks());
}

QString ComplianceDesk::endText() const
{
    return m_excepted->ticks() < 2 ? tr("End exception…") : tr("End %1 exceptions…").arg(m_excepted->ticks());
}

QString ComplianceDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

QString ComplianceDesk::whyNotAct() const
{
    return !whyNot().isEmpty() ? whyNot() : m_failing->count() == 0 ? tr("No machine fails.") : QString();
}

QString ComplianceDesk::whyNotExcept() const
{
    return !whyNotAct().isEmpty()    ? whyNotAct()
           : m_failing->ticks() == 0 ? tr("Tick the machines to except.")
                                     : QString();
}

QString ComplianceDesk::whyNotEnd() const
{
    return !whyNot().isEmpty()        ? whyNot()
           : m_excepted->ticks() == 0 ? tr("Tick the machines whose exception ends.")
                                      : QString();
}

QString ComplianceDesk::names(const QStringList& machines) const
{
    return machines.size() == 1 ? MachinesModel::displayName(m_core->calls()->machineById(machines.first()))
                                : count(machines.size());
}

void ComplianceDesk::runFix()
{
    if (whyNotAct().isEmpty())
    {
        m_core->runFix(m_chosen, targets());
    }
}

void ComplianceDesk::send()
{
    if (whyNotAct().isEmpty())
    {
        m_core->openPush(fleet::CommandAction::Install, {}, targets());
    }
}

void ComplianceDesk::except()
{
    if (!whyNotExcept().isEmpty())
    {
        return;
    }

    const QStringList machines = targets();
    QStringList names;

    for (const QString& id : machines)
    {
        names << MachinesModel::displayName(m_core->calls()->machineById(id));
    }

    auto now = [this, rule = m_chosen, machines](const QJsonObject& body)
    {
        m_core->calls()->sendEach("PUT", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, body,
                                  tr("Excepted"), tr(" until %1").arg(body.value(u"until").toString()));
    };

    m_exception.begin(name(), names, std::move(now));
}

void ComplianceDesk::endException()
{
    if (!whyNotEnd().isEmpty())
    {
        return;
    }

    const QStringList machines = m_excepted->ticked();

    const auto endExceptions = [this, rule = m_chosen, machines]
    {
        m_core->calls()->sendEach("DELETE", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, {},
                                  tr("Ended the exception of"));
    };

    m_ask(
    {
        tr("End the exception of %1?").arg(names(machines)),
        machines.size() == 1 ? tr("It counts as failing “%1” again.").arg(name())
                             : tr("They count as failing “%1” again.").arg(name()),
        tr("End exception")
    },
          endExceptions);
}

void ComplianceDesk::loadHistory()
{
    if (m_chosen.isEmpty())
    {
        return;
    }

    const auto onDays = [this, self = QPointer(this), rule = m_chosen](const QJsonArray& days)
    {
        if (!self || rule != m_chosen)
        {
            return;
        }

        putDays(days);
    };

    m_core->calls()->loadComplianceHistory(m_chosen, onDays);
}

void ComplianceDesk::putDays(const QJsonArray& days)
{
    m_gotDays = true;
    m_points = ChartItem::pointsOf(ComplianceFigures::samples(days));

    QList<QVariantMap> rows;

    for (const QJsonValue& v : days)
    {
        const QJsonObject object = v.toObject();
        const QString day = object.value(u"day").toString();

        rows.prepend(
        {
            { "key", day },
            { "name", day },
            {
                "value", tr("%1: %2 pass, %3 fail, %4 unknown, %5 excepted")
                             .arg(ComplianceFigures::rateText(object))
                             .arg(object.value(u"pass").toInt())
                             .arg(object.value(u"fail").toInt())
                             .arg(object.value(u"unknown").toInt())
                             .arg(object.value(u"excepted").toInt())
            }
        });
    }

    m_days.put(rows);
    emit changed();
}

QString ComplianceDesk::historyWords() const
{
    if (m_points.size() > 1)
    {
        return {};
    }

    return m_gotDays ? tr("The line starts with the second day.") : tr("No days are known yet.");
}

void ComplianceDesk::openForm(const QJsonObject& rule)
{
    m_form.setMachines(m_core->client()->machines());

    const bool replace = !rule.isEmpty();

    auto now = [this, replace](const QJsonObject& made)
    {
        QString why;

        const QJsonArray next = RuleList::with(m_core->rules(), made, replace, &why);
        if (why.isEmpty())
        {
            m_core->saveRules(next);
        }

        return why;
    };

    m_form.begin(rule, m_core->rules(), std::move(now));

    auto config = [this, self = QPointer(this)](const QJsonArray& machines)
    {
        if (self)
        {
            m_form.setMachines(machines);
        }
    };

    m_core->calls()->loadFacts(std::move(config));
}

void ComplianceDesk::add()
{
    if (m_core->operatorOrSay())
    {
        openForm({});
    }
}

void ComplianceDesk::edit()
{
    if (!m_core->operatorOrSay())
    {
        return;
    }

    const QJsonObject object = rule();

    if (object.isEmpty())
    {
        return m_core->showNotice(tr("That rule no longer exists."), Tone::Danger);
    }

    openForm(object);
}

void ComplianceDesk::remove()
{
    if (!m_core->operatorOrSay() || m_chosen.isEmpty())
    {
        return;
    }

    auto removeRule = [this, id = m_chosen]
    {
        m_core->saveRules(RuleList::without(m_core->rules(), id));
    };

    m_ask(
    {
        tr("Delete the rule “%1”?").arg(name()),
        tr("Machines are no longer checked against it. Its exceptions and fix are deleted."), tr("Delete rule")
    },
          std::move(removeRule));
}

void ComplianceDesk::exportResults()
{
    const std::string csv = results::FleetCsv::compliance(QtJson::fromQt(m_results)); // as shown when it was asked for
    if (const QString path = m_askPath(ResultsFile); !path.isEmpty())
    {
        m_core->saveCsv(path, csv);
    }
}

void ComplianceDesk::retry()
{
    m_core->client()->refresh();
}

ComplianceDesk::~ComplianceDesk() = default;

RowsModel* ComplianceDesk::failing()
{
    return m_failing->rows();
}

RowsModel* ComplianceDesk::excepted()
{
    return m_excepted->rows();
}

std::optional<QJsonArray> ComplianceDesk::readRules(const QByteArray& file, QString* why)
{
    return RuleFiles::read(file, why);
}

void ComplianceDesk::importRules()
{
    if (!m_core->operatorOrSay())
    {
        return;
    }

    if (const QString path = m_askPath(ImportFile); !path.isEmpty())
    {
        m_files->take(path, m_ask);
    }
}

void ComplianceDesk::exportRules()
{
    const auto askPath = [this]
    {
        return m_askPath(RulesFile);
    };

    m_files->save(askPath);
}

void ComplianceDesk::copyRules()
{
    m_files->copy();
}

} // namespace updraft::fleet_ui

#include "updraft/fleet_ui/ComplianceDesk.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleParser.h"
#include "updraft/fleet_ui/ChartItem.h"
#include "updraft/fleet_ui/ComplianceFigures.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/RuleList.h"
#include "updraft/qt_convert/QtBytes.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/results/FleetCsv.h"

#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QJsonDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::RuleParser;
using ui_style::Tone;

ComplianceDesk::ComplianceDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_list({ "text", "line", "tone", "rate" }),
      m_failing({ "text", "line", "end", "ticked" }),
      m_excepted({ "text", "line", "end", "ticked" }),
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
    m_tickedFailing.clear();
    m_tickedExcepted.clear();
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
        rows << QVariantMap
        {
            {
                "key",
                id
            },
            {
                "text",
                title
            },
            {
                "line",
                !line.isEmpty() ? line.join(QStringLiteral(", "))
                : any           ? tr("All pass")
                                : tr("No machines")
            },
            {
                "tone",
                int(fail > 0 ? Tone::Danger : Tone::Neutral)
            },
            {
                "rate",
                ComplianceFigures::rateText(object)
            }
        };
    }

    m_list.put(rows);

    if (m_list.rowOf(m_chosen) < 0)
    {
        choose(rows.isEmpty() ? QString() : rows.first().value("key").toString());
    }

    showMachines();
}

void ComplianceDesk::showMachines()
{
    const auto fill = [](RowsModel* into, const QJsonArray& machines, QSet<QString>* ticked, const auto& more)
    {
        QList<QVariantMap> rows;
        QSet<QString> there;

        for (const QJsonValue& v : machines)
        {
            const QJsonObject object = v.toObject();
            const QString id = object.value(u"machine").toString();
            const QString label = object.value(u"label").toString();
            there << id;

            QVariantMap row
            {
                {
                    "key",
                    id
                },
                {
                    "text",
                    label.isEmpty() ? tr("Machine %1").arg(id.left(8)) : label
                },
                {
                    "ticked",
                    ticked->contains(id)
                }
            };

            row.insert(more(object));
            rows << row;
        }

        ticked->intersect(there); // who is gone is not chosen any more
        into->put(rows);
    };

    const QJsonObject object = result();
    const auto all = [](const QJsonObject& o)
    {
        return QVariantMap{ { "line", o.value(u"evidence").toString() }, { "end", QString() } };
    };

    fill(&m_failing, object.value(u"failing").toArray(), &m_tickedFailing, all);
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

    fill(&m_excepted, object.value(u"excepted_machines").toArray(), &m_tickedExcepted, showExcepted);
    emit changed();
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
    m_tickedFailing.clear();
    m_tickedExcepted.clear();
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

    return { with(tr("Failing"), m_failing.count()), with(tr("Excepted"), m_excepted.count()), tr("History") };
}

QStringList ComplianceDesk::keys(const RowsModel& rows)
{
    QStringList out;

    for (const QVariantMap& r : rows.rows())
    {
        out << r.value("key").toString();
    }

    return out;
}

QStringList ComplianceDesk::ticked(const QSet<QString>& set, const RowsModel& rows) const
{
    QStringList out = keys(rows);
    const auto isGone = [&](const QString& id)
    {
        return !set.contains(id);
    };

    out.removeIf(isGone);
    return out;
}

QStringList ComplianceDesk::targets() const
{
    return m_tickedFailing.isEmpty() ? keys(m_failing) : ticked(m_tickedFailing, m_failing);
}

void ComplianceDesk::tick(const QString& machine)
{
    if (m_view == History)
    {
        return;
    }

    QSet<QString>& set = m_view == Failing ? m_tickedFailing : m_tickedExcepted;
    if (!set.remove(machine))
    {
        set << machine;
    }

    showMachines();
}

QString ComplianceDesk::fixText() const
{
    if (m_failing.count() == 0)
    {
        return tr("Run fix…");
    }

    return m_tickedFailing.isEmpty() ? tr("Run fix on %1 failing…").arg(m_failing.count())
                                     : tr("Run fix on %1 selected…").arg(m_tickedFailing.size());
}

QString ComplianceDesk::sendText() const
{
    if (m_failing.count() == 0)
    {
        return tr("Send…");
    }

    return m_tickedFailing.isEmpty() ? tr("Send to %1 failing…").arg(m_failing.count())
                                     : tr("Send to %1 selected…").arg(m_tickedFailing.size());
}

QString ComplianceDesk::exceptText() const
{
    return m_tickedFailing.isEmpty() ? tr("Except…") : tr("Except %1 selected…").arg(m_tickedFailing.size());
}

QString ComplianceDesk::endText() const
{
    return m_tickedExcepted.size() < 2 ? tr("End exception…") : tr("End %1 exceptions…").arg(m_tickedExcepted.size());
}

QString ComplianceDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

QString ComplianceDesk::whyNotAct() const
{
    return !whyNot().isEmpty() ? whyNot() : m_failing.count() == 0 ? tr("No machine fails.") : QString();
}

QString ComplianceDesk::whyNotExcept() const
{
    return !whyNotAct().isEmpty()      ? whyNotAct()
           : m_tickedFailing.isEmpty() ? tr("Tick the machines to except.")
                                       : QString();
}

QString ComplianceDesk::whyNotEnd() const
{
    return !whyNot().isEmpty()          ? whyNot()
           : m_tickedExcepted.isEmpty() ? tr("Tick the machines whose exception ends.")
                                        : QString();
}

QString ComplianceDesk::names(const QStringList& machines) const
{
    return machines.size() == 1 ? MachinesModel::displayName(m_core->machineById(machines.first()))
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
        names << MachinesModel::displayName(m_core->machineById(id));
    }

    auto now = [this, rule = m_chosen, machines](const QJsonObject& body)
    {
        m_core->sendEach("PUT", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, body, tr("Excepted"),
                         tr(" until %1").arg(body.value(u"until").toString()));
    };

    m_exception.begin(name(), names, std::move(now));
}

void ComplianceDesk::endException()
{
    if (!whyNotEnd().isEmpty())
    {
        return;
    }

    const QStringList machines = ticked(m_tickedExcepted, m_excepted);
    m_ask(
    {
        tr("End the exception of %1?").arg(names(machines)),
        machines.size() == 1 ? tr("It counts as failing “%1” again.").arg(name())
                             : tr("They count as failing “%1” again.").arg(name()),
        tr("End exception")
    },
          [this, rule = m_chosen, machines]
          {
              m_core->sendEach("DELETE", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, {},
                               tr("Ended the exception of"));
          });
}

void ComplianceDesk::loadHistory()
{
    if (m_chosen.isEmpty())
    {
        return;
    }

    m_core->loadComplianceHistory(m_chosen,
                                  [this, self = QPointer(this), rule = m_chosen](const QJsonArray& days)
                                  {
                                      if (!self || rule != m_chosen)
                                      {
                                          return;
                                      }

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
                                  });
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

    m_core->loadFacts(std::move(config));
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

std::optional<QJsonArray> ComplianceDesk::readRules(const QByteArray& file, QString* why)
{
    const auto json = file.trimmed().startsWith('{') ? base::Json::parse(file.toStdString()) : std::nullopt;
    const auto rules = json ? rulesOfJson(*json, why) : rulesOfText(file, why);

    if (!rules)
    {
        return std::nullopt;
    }

    if (rules->isEmpty())
    {
        *why = tr("There are no rules in it.");
        return std::nullopt;
    }

    QSet<QString> ids;
    for (const QJsonValue& rule : *rules)
    {
        const QString id = rule[u"id"].toString();

        if (ids.contains(id))
        {
            *why = tr("It has two rules with the id %1.").arg(id);
            return std::nullopt;
        }

        ids << id;
    }

    return rules;
}

std::optional<QJsonArray> ComplianceDesk::rulesOfJson(const base::Json& json, QString* why)
{
    if (!json["rules"].isArray())
    {
        *why = tr("There is no list of rules in it.");
        return std::nullopt;
    }

    QJsonArray out;

    for (const base::Json& rule : json["rules"].array())
    {
        std::string reason;
        const auto parsed = RuleParser::fromJson(rule, &reason);

        if (!parsed)
        {
            *why = tr("Rule %1 (%2): %3")
                       .arg(out.size() + 1)
                       .arg(QString::fromStdString(rule["id"].asString()), RuleForm::said(reason));
            return std::nullopt;
        }

        out << QtJson::toQt(RuleParser::toJson(*parsed));
    }

    return out;
}

std::optional<QJsonArray> ComplianceDesk::rulesOfText(const QByteArray& file, QString* why)
{
    const auto parsed = fleet::RuleLanguage::parse(file.toStdString());

    if (!parsed.ok())
    {
        *why = tr("Line %1, column %2: %3")
                   .arg(parsed.errors.front().line)
                   .arg(parsed.errors.front().column)
                   .arg(QString::fromStdString(parsed.errors.front().message));
        return std::nullopt;
    }

    QJsonArray out;

    for (const auto& rule : parsed.rules)
    {
        out << QtJson::toQt(RuleParser::toJson(rule));
    }

    return out;
}

QJsonArray ComplianceDesk::merged(const QJsonArray& theirs, const QJsonArray& ours, int* replaced)
{
    QJsonArray out = theirs;

    for (const QJsonValue& value : ours)
    {
        QJsonObject mine = value.toObject();
        const auto matches = [&](const QJsonValue& rule)
        {
            return rule[u"id"] == mine.value(u"id");
        };

        const auto at = std::ranges::find_if(out, matches);

        if (at == out.end())
        {
            out << mine;
            continue;
        }

        keepActions((*at).toObject(), &mine);
        *at = mine;
        ++*replaced;
    }

    return out;
}

void ComplianceDesk::keepActions(const QJsonObject& old, QJsonObject* mine)
{
    for (const QString& kept : { QStringLiteral("fix"), QStringLiteral("notice") })
    {
        if (old.contains(kept) && !mine->contains(kept))
        {
            mine->insert(kept, old.value(kept));
        }
    }
}

void ComplianceDesk::importRules()
{
    if (!m_core->operatorOrSay())
    {
        return;
    }

    const QString path = m_askPath(ImportFile);

    if (path.isEmpty())
    {
        return;
    }

    QFile file(path);

    if (!file.open(QIODevice::ReadOnly))
    {
        return m_core->showNotice(tr("That file can't be read: %1").arg(file.errorString()), Tone::Danger);
    }

    if (file.size() > kMaxImport)
    {
        return m_core->showNotice(tr("That file is too large for rules."), Tone::Danger);
    }

    QString why;
    const auto rules = readRules(file.readAll(), &why);

    if (!rules)
    {
        return m_core->showNotice(tr("Those rules can't be imported. %1").arg(why), Tone::Danger);
    }

    int replaced = 0;
    merged(m_core->rules(), *rules, &replaced);
    const int added = int(rules->size()) - replaced;
    m_ask(
    {
        rules->size() == 1 ? tr("Import 1 rule?") : tr("Import %1 rules?").arg(rules->size()),
        tr("Adds %1 and replaces %2. The other rules stay.").arg(added).arg(replaced), tr("Import")
    },
          [this, mine = *rules]
          {
              int n = 0;
              m_core->saveRules(merged(m_core->rules(), mine, &n)); // onto the rules as they are by now
          });
}

void ComplianceDesk::exportRules()
{
    const QByteArray json = QJsonDocument(QJsonObject{ { "rules", m_core->rules() } }).toJson(QJsonDocument::Indented);
    if (const QString path = m_askPath(RulesFile); !path.isEmpty())
    {
        m_core->saveCsv(path, json.toStdString());
    }
}

void ComplianceDesk::exportResults()
{
    const std::string csv = results::FleetCsv::compliance(QtJson::fromQt(m_results)); // as shown when it was asked for
    if (const QString path = m_askPath(ResultsFile); !path.isEmpty())
    {
        m_core->saveCsv(path, csv);
    }
}

void ComplianceDesk::copyRules()
{
    QGuiApplication::clipboard()->setText(
        QString::fromUtf8(QJsonDocument(QJsonObject{ { "rules", m_core->rules() } }).toJson(QJsonDocument::Indented)));
    m_core->showNotice(tr("Copied the rules as JSON."), Tone::Success);
}

} // namespace updraft::fleet_ui

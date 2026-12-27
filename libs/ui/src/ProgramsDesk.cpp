#include "updraft/ui/ProgramsDesk.h"

#include "updraft/manage/ProcessTable.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/ui_style/Theme.h"

#include <QCollator>
#include <QCoreApplication>
#include <QHash>
#include <QLocale>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <map>
#include <utility>

namespace updraft::ui
{

using base::Json;
using manage::Process;
using manage::ProcessTable;
using ui_style::Tone;

namespace
{

QString clean(const std::string& s)
{
    return QString::fromStdString(ApproverLabel::revealed(s));
} // a program may be called anything

}

ProgramsDesk::Source ProgramsDesk::here()
{
    return { &ProcessTable::own, &ProcessTable::endOwn, ProcessTable::forPerson() };
}

ProgramsDesk::ProgramsDesk(PortalLink* link, QObject* parent)
    : QObject(parent),
      m_link(link),
      m_source(here()),
      m_rows({ "name", "load", "memory" })
{
    m_again.setInterval(3000);
    connect(&m_again, &QTimer::timeout, this, &ProgramsDesk::look);
    connect(link, &PortalLink::changed, this, &ProgramsDesk::connected);
    connect(link, &PortalLink::happened, this,
            [this](const QString& event)
            {
                if (event == u"servicesChanged" && m_shown)
                {
                    askServices();
                }
            });
}

void ProgramsDesk::connected()
{
    const bool online = m_link->client().connected();
    if (std::exchange(m_online, online) == online)
    {
        return;
    }

    m_services = {};
    m_programs = m_restarts = false;
    emit changed();

    if (!m_online)
    {
        return;
    }

    m_link->client().call("selfService", {},
                          [this](const ipc::Reply& r)
                          {
                              m_programs = r.error.empty() && r.result["programs"].asBool() && m_source.person;
                              m_restarts = r.error.empty() && r.result["services"].asBool();
                              emit changed();

                              if (m_shown)
                              {
                                  look();
                              }
                          });
}

void ProgramsDesk::setShown(bool on)
{
    if (std::exchange(m_shown, on) == on)
    {
        return;
    }

    if (on)
    {
        m_again.start();
        look();
    }
    else
    {
        m_again.stop();
        say({}, 1);
    }

    emit changed();
}

// ---------- the programs ----------

void ProgramsDesk::look()
{
    if (m_restarts)
    {
        askServices();
    }

    if (!m_programs || std::exchange(m_looking, true))
    {
        return;
    }

    QThreadPool::globalInstance()->start(
        [self = QPointer(this), list = m_source.list]
        {
            auto all = list();
            QMetaObject::invokeMethod(
                qApp,
                [self, all = std::move(all)]() mutable
                {
                    if (self)
                    {
                        self->take(std::move(all));
                    }
                },
                Qt::QueuedConnection);
        });
}

void ProgramsDesk::take(std::vector<Process> all)
{
    const auto now = std::chrono::steady_clock::now();
    const double span = std::chrono::duration<double, std::milli>(now - std::exchange(m_at, now)).count();
    std::map<std::pair<std::uint64_t, std::uint64_t>, std::uint64_t> before;

    for (const Row& r : m_all)
    {
        before[{ r.process.pid, r.process.started }] = r.process.cpuMs;
    }

    m_all.clear();

    for (Process& p : all)
    {
        const auto was = before.find({ p.pid, p.started });
        const bool known = span > 0 && was != before.end() && p.cpuMs >= was->second;
        const double load = known ? double(p.cpuMs - was->second) * 100 / span : -1;
        m_all.push_back({ std::move(p), load });
    }

    m_looking = false;
    m_loaded = true;
    order();
}

void ProgramsDesk::order()
{
    QCollator words;
    words.setCaseSensitivity(Qt::CaseInsensitive);
    const QString want = m_search.trimmed();
    std::vector<const Row*> some;

    for (const Row& r : m_all)
    {
        if (want.isEmpty() || clean(r.process.name).contains(want, Qt::CaseInsensitive))
        {
            some.push_back(&r);
        }
    }

    std::stable_sort(some.begin(), some.end(),
                     [&](const Row* a, const Row* b)
                     {
                         if (m_sort == ByMemory && a->process.memory != b->process.memory)
                         {
                             return a->process.memory > b->process.memory;
                         }

                         if (m_sort == ByLoad && a->load != b->load)
                         {
                             return a->load > b->load;
                         }

                         return words.compare(clean(a->process.name), clean(b->process.name)) < 0;
                     });
    QList<QVariantMap> rows;

    for (const Row* r : some)
    {
        rows << QVariantMap
        {
            {
                "key",
                key(r->process)
            },
            {
                "name",
                clean(r->process.name)
            },
            {
                "load",
                r->load < 0 ? QString() : tr("%1%").arg(QLocale().toString(r->load, 'f', r->load < 10 ? 1 : 0))
            },
            {
                "memory",
                QLocale().formattedDataSize(qint64(r->process.memory), 0, QLocale::DataSizeTraditionalFormat)
            }
        };
    }

    m_rows.put(rows);

    if (std::none_of(m_all.begin(), m_all.end(),
                     [this](const Row& r)
                     {
                         return key(r.process) == m_chosen;
                     }))
    {
        m_chosen.clear();
    }

    emit changed();
}

ProgramsDesk::State ProgramsDesk::state() const
{
    if (!m_loaded)
    {
        return Loading;
    }

    if (m_all.empty())
    {
        return Failed; // there is at least this one
    }

    return m_rows.count() == 0 ? NoMatch : Filled;
}

void ProgramsDesk::setSearch(const QString& text)
{
    if (std::exchange(m_search, text) != text)
    {
        order();
    }
}

void ProgramsDesk::setSort(int by)
{
    if (by < ByMemory || by > ByName || std::exchange(m_sort, by) == by)
    {
        return;
    }

    order();
}

void ProgramsDesk::choose(const QString& key)
{
    if (std::exchange(m_chosen, key) != key)
    {
        emit changed();
    }
}

const ProgramsDesk::Row* ProgramsDesk::one() const
{
    const auto it = std::find_if(m_all.begin(), m_all.end(),
                                 [this](const Row& r)
                                 {
                                     return key(r.process) == m_chosen;
                                 });
    return it == m_all.end() ? nullptr : &*it;
}

QString ProgramsDesk::whyNot() const
{
    const Row* r = one();
    return r ? reasonText(QString::fromStdString(r->process.fixed)) : tr("Choose a program first.");
}

// ---------- doing something ----------

QString ProgramsDesk::reasonText(const QString& code)
{
    static const QHash<QString, QString> words
    {
        {
            "own-process",
            tr("This is Updraft itself.")
        },
        {
            "session-process",
            tr("Without it you would be signed out.")
        },
        {
            "system-process",
            tr("The system needs it.")
        },
        {
            "gone",
            tr("It has ended already.")
        },
        {
            "permission",
            tr("It runs with rights you don't have.")
        },
        {
            "busy",
            tr("It is still running. It may be asking you something.")
        },
        {
            "off",
            tr("An administrator has switched this off.")
        },
        {
            "not-listed",
            tr("It is no longer on the list.")
        },
        {
            "wait",
            tr("It was restarted a moment ago. Try again in a minute.")
        },
        {
            "no-service",
            tr("There is no such service here.")
        },
        {
            "did-not-stay",
            tr("It started and ended again.")
        },
        {
            "own-service",
            tr("This is Updraft itself.")
        },
        {
            "system-service",
            tr("The system needs it.")
        }
    };

    return code.isEmpty() ? QString() : words.value(code, tr("It did not work."));
}

void ProgramsDesk::say(const QString& text, int tone)
{
    m_said = text;
    m_saidTone = tone;
    emit changed();
}

void ProgramsDesk::askToEnd(bool force)
{
    const Row* r = one();

    if (!r || !whyNot().isEmpty())
    {
        return;
    }

    m_question =
    {
        (force ? tr("Kill %1?") : tr("End %1?")).arg(clean(r->process.name)),
        force ? tr("It can't save anything first.") : tr("What you have not saved in it may be lost."),
        force ? tr("Kill") : tr("End"),
        [this, p = r->process, force]
        {
        end(p, force);
        }
    };

    emit asked();
}

void ProgramsDesk::confirm()
{
    if (const auto yes = std::exchange(m_question, {}).yes)
    {
        yes();
    }
}

void ProgramsDesk::end(const Process& p, bool force)
{
    const QString name = clean(p.name);
    say(tr("Ending %1").arg(name), int(Tone::Accent));
    QThreadPool::globalInstance()->start(
        [self = QPointer(this), name, end = m_source.end, pid = p.pid, started = p.started, force]
        {
            const QString code = QString::fromStdString(end(pid, started, force));
            QMetaObject::invokeMethod(
                qApp,
                [self, name, code]
                {
                    if (!self)
                    {
                        return;
                    }

                    self->say(code.isEmpty() ? tr("%1 has ended.").arg(name) : tr("%1: %2").arg(name, reasonText(code)),
                              int(code.isEmpty()    ? Tone::Success
                                  : code == u"busy" ? Tone::Warning
                                                    : Tone::Danger));
                    self->look();
                },
                Qt::QueuedConnection);
        });
}

// ---------- the services ----------

void ProgramsDesk::askServices()
{
    m_link->client().call("services", {},
                          [this](const ipc::Reply& r)
                          {
                              if (r.error.empty())
                              {
                                  m_services = r.result;
                              }

                              emit changed();
                          });
}

QVariantList ProgramsDesk::services() const
{
    struct Said
    {
        QString text;
        Tone tone;
    };

    static const std::map<std::string, Said> states
    {
        {
            "running",
            { tr("Running"), Tone::Success }
        },
        {
            "stopped",
            { tr("Stopped"), Tone::Neutral }
        },
        {
            "failed",
            { tr("Failed"), Tone::Danger }
        },
        {
            "busy",
            { tr("Changing"), Tone::Accent }
        },
        {
            "finished",
            { tr("Done"), Tone::Neutral }
        },
        {
            "missing",
            { tr("Not on this computer"), Tone::Neutral }
        }
    };

    const auto& all = m_services["services"].array();
    const bool busy = std::any_of(all.begin(), all.end(),
                                  [](const Json& s)
                                  {
                                      return s["doing"].asBool();
                                  });
    QVariantList out;

    for (const Json& s : all)
    {
        const std::string& state = s["state"].asString();
        const auto it = states.find(state);
        Said now = s["doing"].asBool() ? Said{ tr("Restarting"), Tone::Accent }
                   : it != states.end()
                       ? it->second
                       : Said{ m_services["known"].asBool() ? tr("Unknown") : tr("Looking"), Tone::Neutral };

        if (const QString why = reasonText(QString::fromStdString(s["result"].asString()));
            !why.isEmpty() && !s["doing"].asBool())
        {
            now = { tr("%1. Not restarted: %2").arg(now.text, why), Tone::Danger };
        }

        out << QVariantMap
        {
            {
                "name",
                clean(s["name"].asString())
            },
            {
                "key",
                QString::fromStdString(s["name"].asString())
            },
            {
                "title",
                clean(s["title"].asString())
            },
            {
                "state",
                now.text
            },
            {
                "tone",
                int(now.tone)
            },
            {
                "on",
                !busy && state != "missing"
            },
            {
                "why",
                state == "missing" ? now.text
                : busy             ? tr("One at a time.")
                                   : QString()
            }
        };
    }

    return out;
}

void ProgramsDesk::askToRestart(const QString& service)
{
    m_question =
    {
        tr("Restart %1?").arg(clean(service.toStdString())),
        tr("Whatever uses it is interrupted."),
        tr("Restart"),
        [this, service]
        {
        m_link->client().call("restartService", Json().set("name", service.toStdString()),
                   [this](const ipc::Reply& r)
                   {
                       say(reasonText(QString::fromStdString(r.error)), int(Tone::Danger));
                       askServices();
                   });
        }
    };

    emit asked();
}

} // namespace updraft::ui

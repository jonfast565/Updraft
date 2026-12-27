#include "updraft/fleet_ui/ResultsBoard.h"
#include "updraft/base/Text.h"

#include <QClipboard>
#include <QFileDialog>
#include <QGuiApplication>

#include <algorithm>

namespace updraft::fleet_ui
{

using results::Group;
using results::ResultFile;
using results::Row;
using ui_style::Tone;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

ResultsBoard::ResultsBoard(QObject* parent)
    : QObject(parent),
      m_title(tr("Results")),
      m_groups({ "text", "line", "tone" }),
      m_machines({ "cells", "tone" }),
      m_values({ "cells", "tone" })
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, &ResultsBoard::work);
    m_askPath = [](QString* filter)
    {
        return QFileDialog::getSaveFileName(nullptr, tr("Save results (readable only by you: output can hold secrets)"),
                                            QStringLiteral("results.txt"),
                                            ResultsRead::filters().join(QStringLiteral(";;")), filter);
    };
}

void ResultsBoard::clear(const QString& why, Blank blank)
{
    m_soon.stop();
    m_job.cancel();
    m_report = m_incoming = {};
    m_answer = {};
    m_texts.reset();
    m_filter.only.clear();
    m_why = why;
    m_blank = blank;
    m_title = tr("Results");
    m_progress.clear();
    m_problem.clear();
    m_working = m_ready = false;
    render();
}

void ResultsBoard::setReport(const results::Report& report, ResultsRead::Texts texts, const QString& problem)
{
    m_incoming = report;
    m_texts = std::move(texts);
    m_problem = problem;
    m_tried = m_keysCame;

    if (!report.title.empty())
    {
        m_title = m_called.isEmpty() ? ResultsRead::clean(report.title) : m_called;
    }

    m_progress = report.rows.empty() ? QString() : ResultsRead::progress(report);
    m_progressTone = ResultsRead::progressTone(report);
    m_rings.clear();

    for (const auto& r : report.rings)
    {
        m_rings << ResultsRead::clean(r.name);
    }

    if (!m_rings.isEmpty())
    {
        m_rings.prepend(tr("All rings"));
    }

    if (m_filter.ring >= int(report.rings.size()))
    {
        m_filter.ring = -1;
    }

    m_working = true;

    if (!m_soon.isActive())
    {
        m_soon.start();
    }

    emit changed();
}

void ResultsBoard::onlyMachines(const QStringList& ids)
{
    m_filter.only = ids;

    if (!m_incoming.rows.empty())
    {
        work();
    }
}

// ---- filters ----

QStringList ResultsBoard::outcomes()
{
    QStringList out{ tr("Every outcome") };

    for (const Row::State s : Row::states())
    {
        out << q(Row::stateLabel(s));
    }

    return out;
}

int ResultsBoard::outcome() const
{
    const auto& all = Row::states();
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        if (int(all[i]) == m_filter.state)
        {
            return int(i) + 1;
        }
    }

    return 0;
}

void ResultsBoard::setOutcome(int i)
{
    const auto& all = Row::states();
    m_filter.state = i > 0 && i <= int(all.size()) ? int(all[std::size_t(i - 1)]) : -1;
    again();
}

void ResultsBoard::setIgnoreValues(const QString& list)
{
    if (list == m_ignoreValues)
    {
        return;
    }

    m_ignoreValues = list;
    m_filter.ignore.values = results::IgnoreRules::parse(list.toStdString());
    again();
}

bool ResultsBoard::filtered() const
{
    return !m_filter.find.isEmpty() || m_filter.state >= 0 || m_filter.ring >= 0;
}

void ResultsBoard::clearFilters()
{
    m_filter.find.clear();
    m_filter.state = m_filter.ring = -1;
    again();
}

void ResultsBoard::again()
{
    emit filterChanged();

    if (!m_texts)
    {
        return;
    }

    m_working = true;
    m_soon.start();
}

void ResultsBoard::work()
{
    if (!m_texts)
    {
        return;
    }

    m_working = true;
    m_job.start(
        [this, report = m_incoming, texts = m_texts, filter = m_filter](const std::atomic<bool>& cancelled)
        {
            const auto a = ResultsRead::answer(report, *texts, filter, cancelled);

            if (!a)
            {
                return BackgroundJob::Finish();
            }

            return BackgroundJob::Finish(
                [this, a, report]
                {
                    m_report = report; // together with the rows and groups that point into it
                    m_answer = std::move(*a);
                    m_working = false;
                    m_ready = true;
                    render();
                });
        });
}

// ---- what it is, in one of five ways ----

int ResultsBoard::state() const
{
    if (!m_report.rows.empty())
    {
        return m_answer.which.empty() && filtered() ? NoMatch : m_answer.which.empty() ? Empty : Shown;
    }

    if (m_blank == Blank::Refused || !m_problem.isEmpty())
    {
        return Failed;
    }

    return m_blank == Blank::Asking && !m_ready ? Loading : Empty;
}

QString ResultsBoard::words() const
{
    switch (state())
    {
    case Loading:
        return tr("Loading");
    case NoMatch:
        return tr("No machine matches");
    case Failed:
        return tr("The results can't be shown");
    case Empty:
        return tr("No results yet");
    default:
        return {};
    }
}

QString ResultsBoard::detail() const
{
    switch (state())
    {
    case Failed:
        return m_problem.isEmpty() ? m_why : m_problem;
    case Empty:
        return m_blank == Blank::Nothing ? m_why : tr("It is for no machine the server knows.");
    default:
        return {};
    }
}

QString ResultsBoard::note() const
{
    if (state() != Shown)
    {
        return {};
    }

    QStringList notes;

    if (!m_problem.isEmpty())
    {
        notes << m_problem;
    }

    if (m_answer.which.size() != m_report.rows.size())
    {
        notes << tr("Showing %1 of %2 machines.").arg(m_answer.which.size()).arg(m_report.rows.size());
    }

    if (const std::string s = m_filter.ignore.text(); !s.empty() && byOutput())
    {
        notes << q(s);
    }

    return notes.join(u' ');
}

bool ResultsBoard::has(Row::Text t) const
{
    return std::any_of(m_report.rows.begin(), m_report.rows.end(),
                       [t](const Row& r)
                       {
                           return r.text == t;
                       });
}

QString ResultsBoard::sealNote() const
{
    if (has(Row::Text::Forged))
    {
        return tr("Some output does not come from its machine, or was changed on the way.");
    }

    if (locked())
    {
        return m_tried ? tr("Some output is encrypted, and no key given here opens it.")
                       : tr("Some output is encrypted.");
    }

    if (has(Row::Text::Unchecked))
    {
        return tr("Some output can't be checked: its machine's key is not known here.");
    }

    if (has(Row::Text::Unproven))
    {
        return tr("Some output can't be checked: it may not be from its machine.");
    }

    return byServer() ? tr("Some output was opened by the fleet server, which could have changed it.") : QString();
}

int ResultsBoard::sealTone() const
{
    return int(has(Row::Text::Forged)                                              ? Tone::Danger
               : locked() || has(Row::Text::Unchecked) || has(Row::Text::Unproven) ? Tone::Warning
                                                                                   : Tone::Neutral);
}

// ---- the parts ----

void ResultsBoard::render()
{
    m_summary = m_report.rows.empty() && m_report.pushes.empty()
                    ? QString()
                    : ResultsRead::clean(ResultFile::summaryText(m_report, m_filter.ring));

    if (m_tab == Values && !m_answer.table)
    {
        m_tab = Machines;
    }

    renderGroups();
    renderMachines();
    renderValues();
    emit changed();
}

QStringList ResultsBoard::tabs() const
{
    QStringList out{ tr("Summary"), tr("Groups"), tr("Machines") };

    if (m_answer.table)
    {
        out << tr("Values");
    }

    return out;
}

void ResultsBoard::setTab(int t)
{
    if (t < 0 || t >= tabs().size())
    {
        return;
    }

    m_tab = t;
    emit changed();
}

void ResultsBoard::renderGroups()
{
    QList<QVariantMap> rows;

    for (const Group& g : m_answer.groups)
    {
        const Row& first = m_report.rows[g.rows[0]];
        rows << QVariantMap
        {
            {
                "key",
                q(g.key)
            },
            {
                "text",
                ResultsRead::clean(g.label)
            },
            {
                "line",
                q(Row::stateLabel(first.state))
            },
            {
                "tone",
                int(ResultsRead::toneOf(first.state))
            }
        };
    }

    m_groups.put(rows);

    if (m_groups.rowOf(m_group) < 0)
    {
        m_group = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    }

    readGroup();
}

const Group* ResultsBoard::chosenGroup() const
{
    for (const Group& g : m_answer.groups)
    {
        if (q(g.key) == m_group)
        {
            return &g;
        }
    }

    return nullptr;
}

QString ResultsBoard::whyNotCompare() const
{
    const Group* g = chosenGroup();

    if (!g)
    {
        return tr("Choose a group.");
    }

    if (g == &m_answer.groups.front())
    {
        return tr("This is the largest group.");
    }

    return g->hasText && m_answer.groups.front().hasText ? QString() : tr("There is no output to compare.");
}

void ResultsBoard::readGroup()
{
    const Group* g = chosenGroup();
    const QString keep = m_groupMachines.value(m_groupMachine);
    m_groupMachines.clear();
    m_groupText.clear();

    if (!g)
    {
        return;
    }

    for (const std::size_t i : g->rows)
    {
        m_groupMachines << ResultsRead::clean(m_report.rows[i].name);
    }

    m_groupMachine = int(qMax(qsizetype(0), m_groupMachines.indexOf(keep)));
    const Row& r = m_report.rows[g->rows[std::size_t(m_groupMachine)]];
    m_groupText = m_compare && canCompare()
                      ? ResultsRead::difference(m_report, m_answer.groups.front(), r, m_texts.get())
                      : ResultsRead::outputOf(r, m_texts.get());
}

void ResultsBoard::setGroup(const QString& key)
{
    m_group = key;
    readGroup();
    emit changed();
}

void ResultsBoard::setGroupMachine(int i)
{
    if (i < 0 || i >= m_groupMachines.size())
    {
        return;
    }

    m_groupMachine = i;
    readGroup();
    emit changed();
}

void ResultsBoard::setCompare(bool on)
{
    m_compare = on;
    readGroup();
    emit changed();
}

QString ResultsBoard::keyOf(const Row& r)
{
    return q(r.command + "/" + r.machine);
}

void ResultsBoard::renderMachines()
{
    m_machineTable.rows.clear();

    for (const std::size_t i : m_answer.which)
    {
        const Row& r = m_report.rows[i];

        const QStringList cells
        {
            ResultsRead::clean(r.name), ResultsRead::clean(r.stateText()),
            r.exitCode ? QString::number(*r.exitCode) : QString(), r.seconds ? QString::number(*r.seconds) : QString(),
            ResultsRead::clean(base::Text::join(r.failedChecks, ", ")), q(Row::textName(r.text))
        };

        m_machineTable.rows << QVariantMap
        {
            {
                "key",
                keyOf(r)
            },
            {
                "cells",
                cells
            },
            {
                "tone",
                int(ResultsRead::toneOf(r.state))
            }
        };
    }

    m_machineTable.measure(
        { tr("Machine"), tr("Outcome"), tr("Exit code"), tr("Seconds"), tr("Failed checks"), tr("Output") });
    m_machines.put(m_machineTable.sorted());

    if (m_machines.rowOf(m_machine) < 0)
    {
        m_machine =
            m_machines.count() == 0 ? QString() : m_machines.rows().first().value(QStringLiteral("key")).toString();
    }

    setMachine(m_machine);
}

void ResultsBoard::setMachine(const QString& key)
{
    m_machine = key;
    m_machineText.clear();

    for (const std::size_t i : m_answer.which)
    {
        if (keyOf(m_report.rows[i]) == key)
        {
            m_machineText = ResultsRead::outputOf(m_report.rows[i], m_texts.get());
        }
    }

    emit changed();
}

void ResultsBoard::renderValues()
{
    m_valueTable.rows.clear();

    if (!m_answer.table)
    {
        return m_values.put({});
    }

    QStringList header{ tr("Machine") };

    for (const std::string& c : m_answer.table->columns)
    {
        header << ResultsRead::clean(c);
    }

    for (const auto& e : m_answer.table->entries)
    {
        const Row& r = m_report.rows[e.row];
        QStringList cells{ ResultsRead::clean(r.name) };

        for (const std::string& v : e.values)
        {
            cells << ResultsRead::clean(v);
        }

        m_valueTable.rows << QVariantMap
        {
            {
                "key",
                keyOf(r)
            },
            {
                "cells",
                cells
            },
            {
                "tone",
                int(Tone::None)
            }
        };
    }

    m_valueTable.measure(header);
    m_values.put(m_valueTable.sorted());
}

// ---- tables ----

// Numbers before text, and as numbers.
bool ResultsBoard::before(const QString& a, const QString& b)
{
    bool an = false, bn = false;
    const double x = a.toDouble(&an), y = b.toDouble(&bn);
    return an && bn ? x < y : an != bn ? an : a.localeAwareCompare(b) < 0;
}

void ResultsBoard::Table::turn(int column)
{
    down = sort == column && !down;
    sort = column;
}

QList<QVariantMap> ResultsBoard::Table::sorted() const
{
    QList<QVariantMap> out = rows;

    if (sort < 0)
    {
        return out;
    }

    const auto cell = [this](const QVariantMap& r)
    {
        return r.value(QStringLiteral("cells")).toStringList().value(sort);
    };

    std::stable_sort(out.begin(), out.end(),
                     [&](const QVariantMap& l, const QVariantMap& r)
                     {
                         const QString a = cell(l), b = cell(r);

                         if (a.isEmpty() != b.isEmpty())
                         {
                             return b.isEmpty(); // nothing known is last either way
                         }

                         return down ? before(b, a) : before(a, b);
                     });
    return out;
}

void ResultsBoard::Table::measure(const QStringList& header)
{
    constexpr qsizetype kWidest = 40;
    columns.clear();

    for (qsizetype c = 0; c < header.size(); ++c)
    {
        qsizetype chars = header[c].size() + 2; // and the arrow

        for (const QVariantMap& r : rows)
        {
            chars = qMax(chars, r.value(QStringLiteral("cells")).toStringList().value(c).size());
        }

        columns << QVariantMap
        {
            {
                "text",
                header[c]
            },
            {
                "chars",
                int(qMin(kWidest, chars))
            }
        };
    }

    if (sort >= header.size())
    {
        sort = -1;
    }
}

void ResultsBoard::sortMachines(int column)
{
    m_machineTable.turn(column);
    m_machines.put(m_machineTable.sorted());
    emit changed();
}

void ResultsBoard::sortValues(int column)
{
    m_valueTable.turn(column);
    m_values.put(m_valueTable.sorted());
    emit changed();
}

// ---- taking it along ----

void ResultsBoard::say(const QString& text, Tone tone)
{
    m_said = text;
    m_saidTone = tone;
    emit saidChanged();
}

ResultFile::Options ResultsBoard::options() const
{
    ResultFile::Options o;
    o.grouped = m_tab != Machines;
    o.ignore = m_filter.ignore;
    o.which = m_answer.which;
    return o;
}

QString ResultsBoard::text() const
{
    return canSave() ? ResultsRead::copied(m_report, *m_texts, options()) : QString();
}

void ResultsBoard::copy()
{
    if (!canSave())
    {
        return;
    }

    QGuiApplication::clipboard()->setText(text());
    say(tr("Copied."), Tone::Success);
}

void ResultsBoard::save()
{
    if (!canSave())
    {
        return;
    }

    QString filter = ResultsRead::filters().first();
    if (const QString path = m_askPath(&filter); !path.isEmpty())
    {
        saveTo(path, ResultsRead::formatOf(path, filter));
    }
}

void ResultsBoard::saveTo(const QString& path, ResultFile::Format format)
{
    if (!canSave())
    {
        return;
    }

    ResultFile::Options o = options();
    o.format = format;
    m_saving.start(
        [this, report = m_report, texts = m_texts, o, path](const std::atomic<bool>&)
        {
            bool ok = false;
            const QString message = ResultsRead::save(path, report, *texts, o, &ok);
            return BackgroundJob::Finish(
                [this, ok, message]
                {
                    say(message, ok ? Tone::Success : Tone::Danger);
                    emit saved(ok, message);
                });
        });
}

} // namespace updraft::fleet_ui

#include "updraft/ide_ui/NeedsForm.h"

#include "updraft/ui_style/Theme.h"

#include <algorithm>

namespace updraft::ide_ui
{

using ui_style::Tone;
using uds::FormSource;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

struct Named
{
    const char *id, *text;
};

constexpr Named kRuntimes[] =
{
    {
        "vcredist-x64",
        "Visual C++ (x64)"
    },
    {
        "vcredist-arm64",
        "Visual C++ (ARM64)"
    },
    {
        "vcredist-x86",
        "Visual C++ (x86)"
    },
    {
        "dotnet",
        ".NET"
    },
    {
        "dotnet-desktop",
        ".NET Desktop"
    },
    {
        "aspnetcore",
        "ASP.NET Core"
    }
};

// "macos>=12" in its two parts
std::pair<QString, QString> parts(const std::string& value)
{
    const QString s = q(value);
    const qsizetype at = s.indexOf(QLatin1String(">="));
    return at < 0 ? std::pair{ s, QString() } : std::pair{ s.left(at), s.mid(at + 2) };
}

std::string joined(const QString& name, const QString& version)
{
    const QString v = version.trimmed();
    return (v.isEmpty() ? name.trimmed() : name.trimmed() + QStringLiteral(">=") + v).toStdString();
}

} // namespace

NeedsForm::NeedsForm(Judge judge, std::function<ScriptBuild::Script()> script, QObject* parent)
    : QObject(parent),
      m_judge(std::move(judge)),
      m_build(std::move(script)),
      m_source(std::make_unique<FormSource>(""))
{
    for (const Named& s :
         {
             Named
             {
               "windows",
               "Windows"
             },
             { "macos", "macOS" },
             { "linux", "Linux" },
             { "haiku", "Haiku" }
         })
    {
        m_systems << made({ s.id, s.text, tr("Any version") }, &NeedsForm::systemChange);
    }

    m_sizes << made({ "memory", tr("Memory"), tr("Any, or 4 GB") }, &NeedsForm::sizeChange)
            << made({ "diskspace", tr("Free disk space"), tr("Any, or 500 MB") }, &NeedsForm::sizeChange);
    connect(&m_job, &ui_style::BackgroundJob::finished, this, &NeedsForm::changed);
}

NeedsForm::~NeedsForm() = default;

NeedRow* NeedsForm::made(const NeedRow::Kind& kind, std::optional<Change> (NeedsForm::*change)(const NeedRow&) const)
{
    auto* row = new NeedRow(kind, this);
    connect(row, &NeedRow::typed, this,
            [this, row, change]
            {
                weigh(row, (this->*change)(*row));
            });
    connect(row, &NeedRow::left, this,
            [this, row, change]
            {
                if (const auto c = (this->*change)(*row))
                {
                    ask(*c);
                }
            });
    connect(row, &NeedRow::removed, this,
            [this, row]
            {
                ask(m_source->removeRequirement(row->index()));
            });
    return row;
}

QStringList NeedsForm::runtimes()
{
    QStringList out;

    for (const Named& r : kRuntimes)
    {
        out << QLatin1String(r.text);
    }

    return out;
}

NeedRow* NeedsForm::row(const QString& id) const
{
    for (NeedRow* r : m_systems + m_sizes)
    {
        if (r->id() == id)
        {
            return r;
        }
    }

    return nullptr;
}

// ---- from the script ------------------------------------------------------------------------------------------------

void NeedsForm::setScript(const QString& script)
{
    if (script == m_script)
    {
        return;
    }

    m_script = script;
    m_source = std::make_unique<FormSource>(script.toStdString());
    m_said.clear();
    m_results.clear(); // it was about the script as it was
    fill();
}

bool NeedsForm::hasLine(int line) const
{
    const auto& all = m_source->requirements();
    return std::any_of(all.begin(), all.end(),
                       [line](const Requirement& r)
                       {
                           return r.line == line;
                       });
}

int NeedsForm::only(const char* kind) const
{
    const auto& all = m_source->requirements();
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].kind == kind && all[i].editable && all[i].always)
        {
            return int(i);
        }
    }

    return -1;
}

bool NeedsForm::inForm(int index) const
{
    return index == only("os") || index == only("memory") || index == only("diskspace");
}

void NeedsForm::fill()
{
    const auto& all = m_source->requirements();

    const int os = only("os");
    for (NeedRow* s : std::as_const(m_systems))
    {
        QString version;
        bool on = false;

        if (os >= 0)
        {
            for (const std::string& v : all[std::size_t(os)].values)
            {
                if (const auto [name, from] = parts(v); name.compare(s->id(), Qt::CaseInsensitive) == 0)
                {
                    on = true;
                    version = from;
                }
            }
        }

        s->fill(os, on, {}, version);
    }

    for (NeedRow* s : std::as_const(m_sizes))
    {
        const int at = only(s->id().toLatin1().constData());
        s->fill(at, at >= 0, {}, at < 0 ? QString() : q(all[std::size_t(at)].values.front()));
    }

    fillPrograms();
    emit changed();
}

NeedRow::Kind NeedsForm::kindOf(const Requirement& r)
{
    const bool runtime = r.kind == "runtime" && !r.values.empty(), command = r.kind == "command";

    NeedRow::Kind k
    {
        q(r.kind),
        {},
        tr("Any version"),
        command && r.editable,
        (command || runtime) && r.editable
    };

    if (k.named)
    {
        k.title = tr("Program");
        return k;
    }

    if (runtime)
    {
        const auto known = std::find_if(std::begin(kRuntimes), std::end(kRuntimes),
                                        [&r](const Named& n)
                                        {
                                            return r.values.front() == n.id;
                                        });
        k.title = known == std::end(kRuntimes) ? q(r.values.front()) : QLatin1String(known->text);
    }
    else
    {
        QStringList values;

        for (const std::string& v : r.values)
        {
            values << q(v);
        }

        k.title = tr("%1: %2").arg(r.kind == "check" ? tr("Own check") : q(r.kind), values.join(QStringLiteral(", ")));
    }

    return k;
}

// The rows stay while they stand for the same things: the click that ended an edit may be on one of them.
void NeedsForm::fillPrograms()
{
    const auto& all = m_source->requirements();
    QStringList shape;
    QList<int> indexes;

    for (int i = 0; i < int(all.size()); ++i)
    {
        if (inForm(i))
        {
            continue;
        }

        const NeedRow::Kind k = kindOf(all[std::size_t(i)]);
        shape << QString::number(all[std::size_t(i)].editable) + k.id + k.title;
        indexes << i;
    }

    const bool other = shape != m_shape;
    const QList<NeedRow*> old = other ? std::exchange(m_programs, {}) : QList<NeedRow*>();

    if (other)
    {
        m_shape = shape;

        for (const int i : std::as_const(indexes))
        {
            m_programs << made(kindOf(all[std::size_t(i)]), &NeedsForm::programChange);
        }
    }

    for (int n = 0; n < m_programs.size(); ++n)
    {
        const Requirement& r = all[std::size_t(indexes[n])];
        const auto [name, version] = r.values.empty() ? std::pair<QString, QString>() : parts(r.values.front());
        m_programs[n]->fill(indexes[n], true, name,
                            r.kind == "command"                          ? version
                            : r.kind == "runtime" && r.values.size() > 1 ? q(r.values[1])
                                                                         : QString(),
                            r.editable);
    }

    if (other)
    {
        emit programsChanged();
    }

    for (NeedRow* r : old)
    {
        r->deleteLater();
    }
}

// ---- to the script --------------------------------------------------------------------------------------------------

// The one line of a kind: made, changed, or taken away when there is nothing to ask for.
std::optional<FormSource::Change> NeedsForm::set(const char* kind, const std::vector<std::string>& values) const
{
    const int at = only(kind);
    Requirement r;

    if (at >= 0)
    {
        r = m_source->requirements()[std::size_t(at)];
    }

    if (r.values == values)
    {
        return std::nullopt;
    }

    r.kind = kind;
    r.values = values;
    return values.empty() ? m_source->removeRequirement(at)
           : at < 0       ? m_source->addRequirement(r)
                          : m_source->changeRequirement(at, r);
}

std::optional<FormSource::Change> NeedsForm::systemChange(const NeedRow& row) const
{
    std::vector<std::string> values; // of the others only what is right

    for (const NeedRow* s : m_systems)
    {
        if (s->on())
        {
            values.push_back(joined(s->id(), s != &row && s->wrong() ? QString() : s->least()));
        }
    }

    if (const int at = only("os"); at >= 0)
    { // the same ones in another order or case are left as they were written
        std::vector<std::string> now, then = values;

        for (const std::string& v : m_source->requirements()[std::size_t(at)].values)
        {
            now.push_back(q(v).toLower().toStdString());
        }

        std::sort(now.begin(), now.end());
        std::sort(then.begin(), then.end());

        if (now == then)
        {
            return std::nullopt;
        }
    }

    return set("os", values);
}

std::optional<FormSource::Change> NeedsForm::sizeChange(const NeedRow& row) const
{
    const std::string text = row.least().trimmed().toStdString();
    return set(row.id().toLatin1().constData(),
               text.empty() ? std::vector<std::string>() : std::vector<std::string>{ text });
}

std::optional<FormSource::Change> NeedsForm::programChange(const NeedRow& row) const
{
    if (!row.editable() || !row.measured())
    {
        return std::nullopt;
    }

    Requirement r = m_source->requirements()[std::size_t(row.index())];
    const std::vector<std::string> before = r.values;

    const std::string version = row.least().trimmed().toStdString();
    if (row.named())
    {
        r.values = { joined(row.name(), row.least()) };
    }
    else if (version.empty())
    {
        r.values.resize(1);
    }
    else
    {
        r.values = { r.values.front(), version };
    }

    return r.values == before ? std::nullopt : std::optional(m_source->changeRequirement(row.index(), r));
}

// Of a program the name is looked at by itself first, so that a problem is said where it is.
void NeedsForm::weigh(NeedRow* row, const std::optional<Change>& change) const
{
    const QString why = change ? m_judge(*change) : QString();

    if (why.isEmpty() || !row->named())
    {
        return row->judge({}, why);
    }

    Requirement r = m_source->requirements()[std::size_t(row->index())];
    r.values = { row->name().trimmed().toStdString() };
    const QString name = m_judge(m_source->changeRequirement(row->index(), r));
    row->judge(name, name.isEmpty() ? why : QString());
}

// The script comes back through setScript() while `edited` is emitted.
bool NeedsForm::ask(const Change& change)
{
    m_said = m_judge(change);
    emit changed();

    if (!m_said.isEmpty())
    {
        return false;
    }

    const auto first = change.edits.front();
    emit edited(change.edits);

    if (!first.lines.empty())
    {
        emit lineWanted(first.line + int(first.lines.size()) - 1);
    }

    return true;
}

void NeedsForm::add(const Requirement& r)
{
    letGo();

    if (ask(m_source->addRequirement(r)) && !m_programs.isEmpty())
    {
        emit added();
    }
}

void NeedsForm::addRuntime(int which)
{
    if (which < 0 || which >= int(std::size(kRuntimes)))
    {
        return;
    }

    Requirement r;
    r.kind = "runtime";
    r.values = { kRuntimes[which].id };
    add(r);
}

void NeedsForm::addProgram()
{
    Requirement r;
    r.kind = "command";
    r.values = { "program" };
    add(r);
}

void NeedsForm::commit()
{
    for (NeedRow* r : m_systems + m_sizes)
    {
        r->leave();
    }

    for (qsizetype i = 0; i < m_programs.size(); ++i)
    {
        m_programs[i]->leave(); // one may make them anew
    }
}

void NeedsForm::letGo()
{
    commit();

    for (NeedRow* r : m_systems + m_sizes + m_programs)
    {
        if (r->wrong())
        {
            r->revert();
        }
    }
}

// ---- this computer --------------------------------------------------------------------------------------------------

void NeedsForm::checkHere()
{
    if (m_job.running())
    {
        return;
    }

    commit();
    m_job.start(
        [this, script = m_build()]
        {
            const auto found = ScriptBuild::checkHere(script);
            return std::function<void()>(
                [this, found, text = script.text]
                {
                    if (text == m_script.toStdString())
                    {
                        show(found); // else it was about another one
                    }

                    emit checked();
                });
        });
    emit changed();
}

void NeedsForm::show(const ScriptBuild::Checked& found)
{
    m_results.clear();
    const auto line = [this](const QString& text, Tone tone)
    {
        m_results << QVariantMap
        {
            {
                "text",
                text
            },
            {
                "tone",
                int(tone)
            }
        };
    };

    if (!found.error.empty())
    {
        line(q(found.error), Tone::Danger);
    }
    else if (found.results.empty())
    {
        line(tr("Nothing is required."), Tone::Accent);
    }

    for (const auto& r : found.results)
    {
        line(q(r.met ? r.what + " (here: " + r.found + ")" : r.message), r.met ? Tone::Success : Tone::Danger);
    }

    emit changed();
}

} // namespace updraft::ide_ui

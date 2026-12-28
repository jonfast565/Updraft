#include "updraft/ide_ui/NeedsForm.h"

#include "Named.h"
#include "updraft/ui_style/Theme.h"

#include <QList>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <span>

namespace updraft::ide_ui
{

using ui_style::Tone;
using uds::FormSource;

namespace
{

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

}

QString NeedsForm::q(const std::string& s)
{
    return QString::fromStdString(s);
}

// "macos>=12" in its two parts
std::pair<QString, QString> NeedsForm::parts(const std::string& value)
{
    const QString text = q(value);
    const qsizetype at = text.indexOf(QLatin1String(">="));

    return at < 0 ? std::pair{ text, QString() } : std::pair{ text.left(at), text.mid(at + 2) };
}

std::string NeedsForm::joined(const QString& name, const QString& version)
{
    const QString trimmed = version.trimmed();

    return (trimmed.isEmpty() ? name.trimmed() : name.trimmed() + QStringLiteral(">=") + trimmed).toStdString();
}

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

    auto onTyped = [this, row, change]
    {
        weigh(row, (this->*change)(*row));
    };

    connect(row, &NeedRow::typed, this, std::move(onTyped));

    auto onLeft = [this, row, change]
    {
        if (const auto c = (this->*change)(*row))
        {
            ask(*c);
        }
    };

    connect(row, &NeedRow::left, this, std::move(onLeft));

    auto onRemoved = [this, row]
    {
        ask(m_source->removeRequirement(row->index()));
    };

    connect(row, &NeedRow::removed, this, std::move(onRemoved));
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

    auto hasLine = [line](const Requirement& r)
    {
        return r.line == line;
    };

    return std::ranges::any_of(all, std::move(hasLine));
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

std::optional<QString> NeedsForm::versionOf(const QString& system, const std::vector<std::string>& values)
{
    std::optional<QString> version;

    for (const std::string& value : values)
    {
        if (const auto [name, from] = parts(value); name.compare(system, Qt::CaseInsensitive) == 0)
        {
            version = from;
        }
    }

    return version;
}

void NeedsForm::fill()
{
    const auto& all = m_source->requirements();

    const int os = only("os");
    for (NeedRow* row : std::as_const(m_systems))
    {
        const std::optional<QString> version =
            os >= 0 ? versionOf(row->id(), all[std::size_t(os)].values) : std::nullopt;

        row->fill(os, version.has_value(), {}, version.value_or(QString()));
    }

    for (NeedRow* row : std::as_const(m_sizes))
    {
        const int at = only(row->id().toLatin1().constData());

        row->fill(at, at >= 0, {}, at < 0 ? QString() : q(all[std::size_t(at)].values.front()));
    }

    fillPrograms();
    emit changed();
}

NeedRow::Kind NeedsForm::kindOf(const Requirement& r)
{
    const bool runtime = r.kind == "runtime" && !r.values.empty();

    const bool command = r.kind == "command";
    NeedRow::Kind kind
    {
        q(r.kind),
        {},
        tr("Any version"),
        command && r.editable,
        (command || runtime) && r.editable
    };

    if (kind.named)
    {
        kind.title = tr("Program");
        return kind;
    }

    if (runtime)
    {
        const auto matches = [&r](const Named& n)
        {
            return r.values.front() == n.id;
        };

        const auto known = std::find_if(std::begin(kRuntimes), std::end(kRuntimes), matches);

        kind.title = known == std::end(kRuntimes) ? q(r.values.front()) : QLatin1String(known->text);
    }
    else if (r.kind == "desktop")
    {
        kind.title = tr("Desktop");
    }
    else
    {
        QStringList values;

        for (const std::string& v : r.values)
        {
            values << q(v);
        }

        kind.title =
            tr("%1: %2").arg(r.kind == "check" ? tr("Own check") : q(r.kind), values.join(QStringLiteral(", ")));
    }

    return kind;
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

        const NeedRow::Kind kind = kindOf(all[std::size_t(i)]);

        shape << QString::number(all[std::size_t(i)].editable) + kind.id + kind.title;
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
        const Requirement& requirement = all[std::size_t(indexes[n])];
        const auto [name, version] =
            requirement.values.empty() ? std::pair<QString, QString>() : parts(requirement.values.front());

        m_programs[n]->fill(indexes[n], true, name,
                            requirement.kind == "command"                                    ? version
                            : requirement.kind == "runtime" && requirement.values.size() > 1 ? q(requirement.values[1])
                                                                                             : QString(),
                            requirement.editable);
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

// The one line of a kind: made, changed, or taken away when there is nothing to ask for.
std::optional<FormSource::Change> NeedsForm::set(const char* kind, const std::vector<std::string>& values) const
{
    const int at = only(kind);
    Requirement requirement;

    if (at >= 0)
    {
        requirement = m_source->requirements()[std::size_t(at)];
    }

    if (requirement.values == values)
    {
        return std::nullopt;
    }

    requirement.kind = kind;
    requirement.values = values;
    return values.empty() ? m_source->removeRequirement(at)
           : at < 0       ? m_source->addRequirement(requirement)
                          : m_source->changeRequirement(at, requirement);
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
    {
        // the same ones in another order or case are left as they were written
        std::vector<std::string> now;
        std::vector<std::string> then = values;

        for (const std::string& v : m_source->requirements()[std::size_t(at)].values)
        {
            now.push_back(q(v).toLower().toStdString());
        }

        std::ranges::sort(now);
        std::ranges::sort(then);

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

    Requirement requirement = m_source->requirements()[std::size_t(row.index())];
    const std::vector<std::string> before = requirement.values;

    const std::string version = row.least().trimmed().toStdString();
    if (row.named())
    {
        requirement.values = { joined(row.name(), row.least()) };
    }
    else if (version.empty())
    {
        requirement.values.resize(1);
    }
    else
    {
        requirement.values = { requirement.values.front(), version };
    }

    return requirement.values == before ? std::nullopt
                                        : std::optional(m_source->changeRequirement(row.index(), requirement));
}

// Of a program the name is looked at by itself first, so that a problem is said where it is.
void NeedsForm::weigh(NeedRow* row, const std::optional<Change>& change) const
{
    const QString why = change ? m_judge(*change) : QString();

    if (why.isEmpty() || !row->named())
    {
        return row->judge({}, why);
    }

    Requirement requirement = m_source->requirements()[std::size_t(row->index())];
    requirement.values = { row->name().trimmed().toStdString() };
    const QString name = m_judge(m_source->changeRequirement(row->index(), requirement));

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

    Requirement requirement;
    requirement.kind = "runtime";
    requirement.values = { kRuntimes[which].id };

    add(requirement);
}

void NeedsForm::addProgram()
{
    Requirement requirement;
    requirement.kind = "command";
    requirement.values = { "program" };

    add(requirement);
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

void NeedsForm::checkHere()
{
    if (m_job.running())
    {
        return;
    }

    commit();

    auto err = [this, script = m_build()]
    {
        const auto found = ScriptBuild::checkHere(script);

        auto showFound = [this, found, text = script.text]
        {
            if (text == m_script.toStdString())
            {
                show(found); // else it was about another one
            }

            emit checked();
        };

        return std::function<void()>(std::move(showFound));
    };

    m_job.start(std::move(err));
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

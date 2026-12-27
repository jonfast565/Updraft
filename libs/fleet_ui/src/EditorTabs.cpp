#include "updraft/fleet_ui/EditorTabs.h"

#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet/ScriptTemplate.h"
#include "updraft/fleet_ui/ConsoleCore.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>

namespace updraft::fleet_ui
{

using ui_style::Tone;

QString EditorTabs::patterns()
{
    QStringList out;

    for (const auto& d : fleet::ScriptLanguages::all())
    {
        for (const std::string& e : d.extensions)
        {
            if (const QString p = QStringLiteral("*.") + QString::fromStdString(e); !out.contains(p))
            {
                out << p;
            }
        }
    }

    return out.join(u' ');
}

EditorTabs::EditorTabs(ConsoleCore* core, const QString& draftsDir, QObject* parent)
    : OpenDocuments(parent),
      m_core(core),
      m_draftsDir(draftsDir)
{
    m_askOpen = [](const QString&)
    {
        return QFileDialog::getOpenFileName(nullptr, tr("Open script"), {},
                                            tr("Scripts (%1);;All files (*)").arg(patterns()));
    };

    make();
}

ScriptEditorDesk* EditorTabs::make()
{
    auto* d = new ScriptEditorDesk(m_core, m_draftsDir);
    ScriptSource* s = d->source();
    auto taken = [this, d](const QString& path)
    {
        return isOpen(path, d);
    };

    s->setTaken(std::move(taken));
    connect(s, &ScriptSource::changed, this, &EditorTabs::renamed);
    connect(s, &ScriptSource::recentChanged, this, &EditorTabs::recentChanged);
    auto onFreed = [this, d]
    {
        free(d);
    };

    connect(s, &ScriptSource::freed, this, std::move(onFreed));
    add(d);
    return d;
}

ScriptEditorDesk* EditorTabs::room()
{
    return blank(desk()) ? desk() : make();
}

code_edit::OpenDocuments::About EditorTabs::about(const QObject* desk) const
{
    const ScriptSource* s = static_cast<const ScriptEditorDesk*>(desk)->source();
    return { s->title(), QDir::toNativeSeparators(s->path()), s->modified() };
}

bool EditorTabs::settled(QObject* desk)
{
    return static_cast<ScriptEditorDesk*>(desk)->source()->mayClose();
}

bool EditorTabs::blank(const QObject* desk) const
{
    const auto* d = static_cast<const ScriptEditorDesk*>(desk);
    const ScriptSource* s = d->source();
    return s->path().isEmpty() && s->origin().isEmpty() && !s->modified() && s->body().isEmpty() && !d->ran();
}

QVariantList EditorTabs::recent() const
{
    QVariantList out;

    for (const QString& path : desk()->source()->drafts().recent())
    {
        out << QVariantMap
        {
            {
                "name",
                QFileInfo(path).fileName()
            },
            {
                "folder",
                QFileInfo(path).path()
            },
            {
                "path",
                path
            }
        };
    }

    return out;
}

// Every one of them gets a tab.
void EditorTabs::recover()
{
    if (!desk()->source()->recover())
    {
        return;
    }

    while (make()->source()->recover())
    {
    }

    drop(desk());
    choose(0);
}

void EditorTabs::forget()
{
    for (int i = 0; i < rowCount(); ++i)
    {
        at(i)->forget();
    }
}

void EditorTabs::show(const QStringList& machines)
{
    desk()->choose(machines);
    emit shown();
}

void EditorTabs::openText(const ScriptDesk::Text& text, const QStringList& machines)
{
    emit shown(); // the window is made before its text is put into it

    ScriptEditorDesk* was = desk();
    ScriptEditorDesk* d = room();

    if (const QString why = d->source()->openText(text.interpreter, text.body, text.origin); !why.isEmpty())
    {
        if (d != was)
        {
            drop(d);
            choose(int(desks().indexOf(was)));
        }

        return was->say(why, Tone::Danger);
    }

    d->setLimits(text.limits);
    d->dismiss();
    d->choose(machines);
}

void EditorTabs::startNew()
{
    const QString language = desk()->source()->interpreter();
    make()->source()->newScript(language);
}

void EditorTabs::startFrom(int which)
{
    const auto all = fleet::ScriptTemplate::of(desk()->source()->interpreter().toStdString());

    if (which < 0 || which >= int(all.size()))
    {
        return;
    }

    const fleet::ScriptTemplate& t = all[std::size_t(which)];
    room()->source()->newScript(QString::fromStdString(t.interpreter), t.body);
}

void EditorTabs::open()
{
    if (const QString path = m_askOpen({}); !path.isEmpty())
    {
        openFile(path);
    }
}

// One that can't be opened leaves everything as it was.
void EditorTabs::openFile(const QString& path)
{
    const bool here = showOpen(path);

    if (here && !desk()->source()->outdated())
    {
        return;
    }

    ScriptEditorDesk* was = desk();
    ScriptEditorDesk* d = here ? was : room();
    const QString why = d->source()->openFile(path, was->source()->interpreter());

    if (why.isEmpty())
    {
        return d->dismiss();
    }

    if (d != was)
    {
        drop(d);
        choose(int(desks().indexOf(was)));
    }

    was->say(why, Tone::Danger);
}

} // namespace updraft::fleet_ui

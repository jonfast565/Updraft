#include "updraft/ide_ui/IdeTabs.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace updraft::ide_ui
{

namespace
{

constexpr int kRecent = 8;

}

IdeTabs::IdeTabs(QSettings* settings, QObject* parent)
    : OpenDocuments(parent),
      m_settings(settings),
      m_ask(FileAsk::native())
{
    if (m_settings)
    {
        m_recent = m_settings->value(QStringLiteral("ide/recent")).toStringList().mid(0, kRecent);
    }

    const auto onLeaving = [this](QObject* desk)
    {
        emit previewEnding(static_cast<IdeDesk*>(desk));
    };

    connect(this, &OpenDocuments::leaving, this, onLeaving);
    make();
}

IdeDesk* IdeTabs::make()
{
    auto* d = new IdeDesk(m_settings);
    d->setAsk(m_ask);
    d->setTaken(
        [this, d](const QString& path)
        {
            return isOpen(path, d);
        });
    connect(d, &IdeDesk::fileChanged, this, &IdeTabs::renamed);
    auto onFreed = [this, d]
    {
        free(d);
    };

    connect(d, &IdeDesk::freed, this, std::move(onFreed));
    auto onPreviewMade = [this, d]
    {
        emit previewMade(d);
    };

    connect(d, &IdeDesk::previewMade, this, std::move(onPreviewMade));
    auto onPreviewEnding = [this, d]
    {
        emit previewEnding(d);
    };

    connect(d, &IdeDesk::previewEnding, this, std::move(onPreviewEnding));
    connect(d, &IdeDesk::fileUsed, this, &IdeTabs::used);
    add(d);
    return d;
}

void IdeTabs::used(const QString& path)
{
    QStringList files = m_recent;
    files.removeAll(path);
    files.prepend(path);
    setRecent(files.mid(0, kRecent));
}

void IdeTabs::setRecent(QStringList files)
{
    m_recent = std::move(files);

    if (m_settings)
    {
        m_settings->setValue(QStringLiteral("ide/recent"), m_recent);
    }

    emit recentChanged();
}

void IdeTabs::setAsk(const FileAsk::Ask& ask)
{
    m_ask = ask;

    for (int i = 0; i < rowCount(); ++i)
    {
        at(i)->setAsk(ask);
    }
}

code_edit::OpenDocuments::About IdeTabs::about(const QObject* desk) const
{
    const auto* d = static_cast<const IdeDesk*>(desk);
    return { d->name(), QDir::toNativeSeparators(d->path()), d->modified() };
}

bool IdeTabs::blank(const QObject* desk) const
{
    const auto* d = static_cast<const IdeDesk*>(desk);
    return d->path().isEmpty() && !d->modified() && !d->building();
}

void IdeTabs::startNew()
{
    make();
    emit desk() -> scriptWanted();
}

void IdeTabs::chooseFile()
{
    if (const QString path = m_ask(FileAsk::For::Open, tr("Open script"), QFileInfo(desk()->path()).path());
        !path.isEmpty())
    {
        open(path);
    }
}

// One that can't be opened leaves everything as it was, and one that is gone is not offered again.
void IdeTabs::open(const QString& path)
{
    if (showOpen(path))
    {
        if (desk()->outdated())
        {
            desk()->load(path);
        }

        return used(desk()->path());
    }

    IdeDesk* was = desk();
    IdeDesk* d = blank(was) ? was : make();
    const QString why = d->load(path);

    if (why.isEmpty())
    {
        return;
    }

    if (d != was)
    {
        drop(d);
        choose(int(desks().indexOf(was)));
    }

    was->tell(why);

    if (QStringList files = m_recent; !QFileInfo::exists(path) && files.removeAll(path))
    {
        setRecent(files);
    }
}

} // namespace updraft::ide_ui

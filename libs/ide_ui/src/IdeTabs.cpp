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
    auto* ideDesk = new IdeDesk(m_settings);

    ideDesk->setAsk(m_ask);

    const auto isTaken = [this, ideDesk](const QString& path)
    {
        return isOpen(path, ideDesk);
    };

    ideDesk->setTaken(isTaken);
    connect(ideDesk, &IdeDesk::fileChanged, this, &IdeTabs::renamed);

    auto onFreed = [this, ideDesk]
    {
        free(ideDesk);
    };

    connect(ideDesk, &IdeDesk::freed, this, std::move(onFreed));

    auto onPreviewMade = [this, ideDesk]
    {
        emit previewMade(ideDesk);
    };

    connect(ideDesk, &IdeDesk::previewMade, this, std::move(onPreviewMade));

    auto onPreviewEnding = [this, ideDesk]
    {
        emit previewEnding(ideDesk);
    };

    connect(ideDesk, &IdeDesk::previewEnding, this, std::move(onPreviewEnding));
    connect(ideDesk, &IdeDesk::fileUsed, this, &IdeTabs::used);
    add(ideDesk);
    return ideDesk;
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
    const auto* currentDesk = static_cast<const IdeDesk*>(desk);

    return { currentDesk->name(), QDir::toNativeSeparators(currentDesk->path()), currentDesk->modified() };
}

bool IdeTabs::blank(const QObject* desk) const
{
    const auto* currentDesk = static_cast<const IdeDesk*>(desk);

    return currentDesk->path().isEmpty() && !currentDesk->modified() && !currentDesk->building();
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
    IdeDesk* ideDesk = blank(was) ? was : make();
    const QString why = ideDesk->load(path);

    if (why.isEmpty())
    {
        return;
    }

    if (ideDesk != was)
    {
        drop(ideDesk);
        choose(int(desks().indexOf(was)));
    }

    was->tell(why);

    if (QStringList files = m_recent; !QFileInfo::exists(path) && files.removeAll(path))
    {
        setRecent(files);
    }
}

} // namespace updraft::ide_ui

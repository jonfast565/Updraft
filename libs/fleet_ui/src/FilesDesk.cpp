#include "updraft/fleet_ui/FilesDesk.h"

#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/fleet_forms/SureQuestion.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>

namespace updraft::fleet_ui
{

FilesDesk::FilesDesk(QObject* parent)
    : QObject(parent) // the key that approved the command is the one that opens them
{
    m_askPath = [](const QString& now)
    {
        return QFileDialog::getSaveFileName(nullptr, tr("Save as"), now, tr("Archives (*.tar)"), nullptr,
                                            QFileDialog::DontConfirmOverwrite);
    };

    const auto onChanged = [this]
    {
        say({});
    };

    connect(&m_key, &packager_ui::KeyModel::changed, this, onChanged);
}

void FilesDesk::ask(const CollectedFiles& files, bool pictures)
{
    m_files = files;
    m_hasPictures = pictures;
    m_pictures.clear();
    m_picture = 0;
    m_path = CollectedFiles::suggestedPath(files.machine);
    m_key.begin();
    say({});
    emit asked();
}

void FilesDesk::say(const QString& problem)
{
    m_problem = problem;
    emit changed();
}

void FilesDesk::setPath(const QString& path)
{
    m_path = path;
    say({});
}

QString FilesDesk::pathProblem() const
{
    const QFileInfo to(m_path.trimmed());

    if (m_path.trimmed().isEmpty())
    {
        return tr("Say where to save it.");
    }

    if (to.isRelative())
    {
        return tr("Give the whole path.");
    }

    if (!to.dir().exists())
    {
        return tr("There is no such folder.");
    }

    return to.exists() || to.isSymLink() ? tr("There is already a file with that name.") : QString();
}

QString FilesDesk::whyNot() const
{
    if (const QString why = pathProblem(); !why.isEmpty())
    {
        return why;
    }

    return m_key.ready() ? QString() : tr("Choose the key that approved the command.");
}

void FilesDesk::choosePath()
{
    if (const QString path = m_askPath(m_path); !path.isEmpty())
    {
        setPath(path);
    }
}

std::optional<bundle::BundleReader::Bundle> FilesDesk::opened()
{
    QString why;
    auto opened = m_files.open(m_key.key(), &why);

    if (!opened)
    {
        m_key.offerOther();
    }

    say(why);
    return opened;
}

QStringList FilesDesk::pictures() const
{
    QStringList out;

    for (const auto& p : m_pictures)
    {
        out << p.first;
    }

    return out;
}

void FilesDesk::setPicture(int i)
{
    if (i < 0 || i >= m_pictures.size())
    {
        return;
    }

    m_picture = i;
    emit changed();
}

void FilesDesk::showPictures()
{
    if (!m_key.ready())
    {
        return;
    }

    const auto currentOpened = opened();

    if (!currentOpened)
    {
        return;
    }

    m_pictures = CollectedFiles::picturesIn(*currentOpened);
    m_picture = 0;
    say(m_pictures.isEmpty() ? tr("There is no picture in it.") : QString());
}

void FilesDesk::save()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    const auto currentOpened = opened();

    if (!currentOpened)
    {
        return;
    }

    const QString path = m_path.trimmed();

    if (const QString why = CollectedFiles::save(*currentOpened, path); !why.isEmpty())
    {
        return say(why);
    }

    m_key.accepted(); // whether it is kept for next time changes nothing about these files
    emit saved(path);
    emit finished();
}

void FilesDesk::close()
{
    m_files = {};
    m_pictures.clear();
    m_hasPictures = false;
    emit changed();
}

} // namespace updraft::fleet_ui

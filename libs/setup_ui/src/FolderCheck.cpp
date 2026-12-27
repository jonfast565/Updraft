#include "updraft/setup_ui/FolderCheck.h"

#include "updraft/base/Fs.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>

namespace updraft::setup_ui
{

using base::Fs;

FolderCheck::FolderCheck(const QString& path, qint64 needed, bool asOthers)
    : m_needed(needed)
{
    const std::string trimmed = path.trimmed().toStdString();

    if (Fs::isAbsolute(trimmed))
    {
        m_free = Fs::freeBytes(trimmed);
    }

    m_problem = judge(trimmed, asOthers);
}

QString FolderCheck::judge(const std::string& path, bool asOthers) const
{
    if (path.empty())
    {
        return QObject::tr("Choose a folder.");
    }

    if (!Fs::isAbsolute(path))
    {
        return QObject::tr("Enter the full path of the folder.");
    }

    const QFileInfo there(
        QString::fromStdString(Fs::utf8(Fs::existingParent(path)))); // it, or the closest folder above it
    const QString name = QDir::toNativeSeparators(there.filePath());

    if (there.exists() && !there.isDir())
    {
        return QObject::tr("%1 is a file, not a folder.").arg(name);
    }

    if (!asOthers && there.exists() && !there.isWritable())
    {
        return QObject::tr("You may not write in %1.").arg(name);
    }

    if (m_free >= 0 && m_free < m_needed)
    {
        return QObject::tr("Not enough space: %1 needed, %2 free.")
            .arg(SetupWords::bytes(m_needed), SetupWords::bytes(m_free));
    }

    return {};
}

QString FolderCheck::space() const
{
    return QObject::tr("Required: %1, free: %2").arg(SetupWords::bytes(m_needed), SetupWords::bytes(m_free));
}

} // namespace updraft::setup_ui

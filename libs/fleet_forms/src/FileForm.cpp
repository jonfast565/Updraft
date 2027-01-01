#include "updraft/fleet_forms/FileForm.h"

#include "updraft/files/Names.h"
#include "updraft/files/Places.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/FileJob.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/qt_convert/QtTime.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>

namespace updraft::fleet_ui
{

using files::Names;
using files::Operation;

FileForm::FileForm(QObject* parent)
    : SendForm(parent),
      m_fileRows({ "text", "line" }),
      m_pathRows({ "text", "line" })
{
    m_choose.files = []
    {
        return QFileDialog::getOpenFileNames(nullptr, tr("Files to send"));
    };

    m_choose.folder = []
    {
        return QFileDialog::getExistingDirectory(nullptr, tr("The folder to send"));
    };
}

void FileForm::begin()
{
    m_kind = Kind::Send;
    m_files.clear();
    m_paths.clear();
    m_sentBefore.clear();
    m_path.clear();
    m_to.clear();
    m_replace = false;
    put();
}

void FileForm::use(const Operation& op)
{
    begin();
    m_kind = op.kind;
    m_to = QString::fromStdString(op.to);
    m_replace = op.replace;

    const QStringList names = QtText::fromStd(op.paths);
    if (sends())
    {
        m_sentBefore = names;
    }
    else if (several())
    {
        m_paths = names;
    }
    else
    {
        m_path = names.value(0);
    }

    put();
}

QStringList FileForm::kinds() const
{
    // as they stand in Operation::Kind
    return
    {
        tr("Get files from machines"), tr("Send files to machines"), tr("Copy on the machine"),
        tr("Move on the machine"), tr("Make a folder"), tr("Rename"), tr("Delete")
    };
}

void FileForm::setKind(int kind)
{
    if (kind < 0 || kind > int(Kind::Delete) || kind == int(m_kind))
    {
        return;
    }

    m_kind = Kind(kind);
    m_replace = false; // agreed to for the other one
    emit changed();
}

QStringList FileForm::places() const
{
    QStringList out;

    for (const std::string& place : files::Places::all())
    {
        out << u'{' + QString::fromStdString(place) + QStringLiteral("}/");
    }

    return out;
}

// As people on Windows type it, and without the separator that a chosen place ends with.
std::string FileForm::plain(const QString& typed)
{
    static const QRegularExpression windows(QStringLiteral("^([A-Za-z]:\\\\|\\{[a-z]+\\}\\\\)"));
    QString path = typed.trimmed();

    if (windows.match(path).hasMatch())
    {
        path.replace(u'\\', u'/');
    }

    const bool root = path.size() == 1 || (path.size() == 3 && path[1] == u':');
    while (path.endsWith(u'/') && !root)
    {
        path.chop(1);
    }

    return path.normalized(QString::NormalizationForm_C).toStdString();
}

QString FileForm::problemOf(const QString& path)
{
    const auto here = path.isEmpty() ? std::nullopt : files::Places::filled(plain(path), "linux"); // it has them all

    return path.isEmpty() ? QString()
           : !here        ? tr("No system has that place.")
           : !Names::absolute(*here)
               ? tr("A whole path: /srv/www, C:\\Data or one that begins with a place, such as {logs}.")
               : QString();
}

QString FileForm::pathProblem() const
{
    return problemOf(m_path);
}

QString FileForm::toProblem() const
{
    if (m_to.isEmpty())
    {
        return {};
    }

    if (hasName())
    {
        return Names::part(m_to.toStdString()) ? QString() : tr("This can't be a name.");
    }

    return hasFolder() ? problemOf(m_to) : QString();
}

void FileForm::setPath(const QString& path)
{
    if (path != m_path)
    {
        m_path = path;
        emit changed();
    }
}

void FileForm::setTo(const QString& to)
{
    if (to != m_to)
    {
        m_to = to;
        emit changed();
    }
}

void FileForm::setReplace(bool on)
{
    m_replace = on;
    emit changed();
}

void FileForm::chooseFiles()
{
    add(m_choose.files());
}

void FileForm::chooseFolder()
{
    if (const QString folder = m_choose.folder(); !folder.isEmpty())
    {
        add({ folder });
    }
}

void FileForm::add(const QStringList& files)
{
    for (const QString& file : files)
    {
        m_files << QFileInfo(QDir::cleanPath(QDir::fromNativeSeparators(file))).absoluteFilePath();
    }

    m_files.removeDuplicates();
    put();
}

void FileForm::dropFile(const QString& file)
{
    m_files.removeAll(file);
    put();
}

void FileForm::addPath()
{
    if (m_path.isEmpty() || !pathProblem().isEmpty())
    {
        return;
    }

    m_paths << QString::fromStdString(plain(m_path));
    m_paths.removeDuplicates();
    m_path.clear();
    put();
}

void FileForm::dropPath(const QString& path)
{
    m_paths.removeAll(path);
    put();
}

void FileForm::put()
{
    const QString key = QStringLiteral("key");
    const QString text = QStringLiteral("text");
    const QString line = QStringLiteral("line");
    QList<QVariantMap> mine;
    QList<QVariantMap> theirs;

    for (const QString& file : std::as_const(m_files))
    {
        const QFileInfo info(file);
        const QString size =
            info.isDir() ? tr("Folder") : QLocale().formattedDataSize(info.size(), 1, QLocale::DataSizeIecFormat);
        mine << QVariantMap
        {
            {
                key,
                file
            },
            {
                text,
                info.fileName()
            },
            {
                line,
                size
            }
        };
    }

    for (const QString& path : std::as_const(m_paths))
    {
        theirs << QVariantMap
        {
            {
                key,
                path
            },
            {
                text,
                path
            },
            {
                line,
                QString()
            }
        };
    }

    m_fileRows.put(mine);
    m_pathRows.put(theirs);
    emit changed();
}

Operation FileForm::operation() const
{
    Operation op;
    op.kind = m_kind;
    op.replace = mayReplace() && m_replace;
    op.to = hasFolder() ? plain(m_to) : hasName() ? m_to.toStdString() : std::string();

    for (const QString& file : sends() ? m_files : QStringList())
    {
        op.paths.push_back(QFileInfo(file).fileName().normalized(QString::NormalizationForm_C).toStdString());
    }

    for (const QString& path : several() ? m_paths : QStringList())
    {
        op.paths.push_back(path.toStdString());
    }

    if (!sends() && !m_path.isEmpty()) // typed and not added yet counts, too
    {
        op.paths.push_back(plain(m_path));
    }

    return op;
}

QString FileForm::problem() const
{
    const Operation op = operation();

    if (op.paths.empty())
    {
        return !sends() ? tr("Say which path.")
               : m_sentBefore.isEmpty()
                   ? tr("Choose what to send.")
                   : tr("Choose again what to send: %1.").arg(m_sentBefore.join(QStringLiteral(", ")));
    }

    for (const QString& why : { sends() ? QString() : pathProblem(), toProblem() })
    {
        if (!why.isEmpty())
        {
            return why;
        }
    }

    if ((hasFolder() || hasName()) && m_to.isEmpty())
    {
        return hasName() ? tr("Give the new name.") : tr("Say into which folder.");
    }

    const std::string why = op.problemAnywhere();

    return why.empty() ? QString() : tr("This can't be done: %1.").arg(QString::fromStdString(why));
}

QString FileForm::sentence() const
{
    fleet::FileJob job;
    job.op = operation();

    return QString::fromStdString(job.describe());
}

QString FileForm::takenBy() const
{
    return tr(
        "Machines whose owner turned files on do it, for changes only where changes are on, too. Whoever sits there sees it and can stop it. Names and content are encrypted on this computer for these machines: the fleet server can't read them.");
}

QStringList FileForm::losses() const
{
    if (m_kind == Kind::Delete)
    {
        return { tr("There is no trash: what is deleted is gone for good, folders with everything in them.") };
    }

    return mayReplace() && m_replace ? QStringList{ tr("What has the same name there now is lost.") } : QStringList();
}

BuiltCommand FileForm::build(const Order& o) const
{
    fleet::FileJob job;
    job.op = operation();
    job.back = m_kind == Kind::Get;

    if (o.parcel)
    {
        job.op.paths = o.parcel->files;
        job.parcel = o.parcel->name;
        job.key = o.parcel->key;
        job.size = o.parcel->size;
    }

    return fleet::CommandBuilder::buildFileJob(job, o.target, QtTime::toStd(o.now), o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui

#include "updraft/session_ui/DiskWords.h"

#include "updraft/base/ProgressText.h"
#include "updraft/files/Names.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QStringList>

namespace updraft::fleet_ui
{

using files::FileBook;
using files::Listed;
using files::Operation;
using ui_style::Tone;
using Kind = Operation::Kind;
using State = FileBook::State;

QString DiskWords::root(const std::string& path)
{
    const std::string name = files::Names::last(path);

    return path == "/" ? tr("The disk") : shown(name.empty() ? path : name);
}

QString DiskWords::shown(const std::string& text)
{
    return QString::fromStdString(ApproverLabel::revealed(text));
}

QString DiskWords::reason(const QString& code)
{
    static const QHash<QString, QString> words
    {
        {
            "files-off",
            tr("The machine's owner has not allowed it (files.enabled in its agent's settings).")
        },
        {
            "files-change-off",
            tr("The machine's owner allows looking and getting only (files.change in its agent's settings).")
        },
        {
            "cosign",
            tr("The machine's owner wants two people to approve some commands, so one person may only look and get.")
        },
        {
            "gone",
            tr("It is no longer there.")
        },
        {
            "exists",
            tr("There is one with that name already.")
        },
        {
            "permission",
            tr("The system doesn't let the agent do that.")
        },
        {
            "link",
            tr("The way there leads over a link, and links are not followed.")
        },
        {
            "special",
            tr("It is a device or something like it, not a file.")
        },
        {
            "volume",
            tr("That isn't done across two disks, or to a whole disk.")
        },
        {
            "full",
            tr("There is no room for it.")
        },
        {
            "not-empty",
            tr("The folder is not empty.")
        },
        {
            "not-folder",
            tr("It is not a folder.")
        },
        {
            "failed",
            tr("The system refused it.")
        },
        {
            "in-use",
            tr("Something on the machine is using it.")
        },
        {
            "name",
            tr("The machine's system doesn't allow that name.")
        },
        {
            "own",
            tr("It belongs to Updraft itself.")
        },
        {
            "not-listed",
            tr("The machine's owner allows only certain folders.")
        },
        {
            "system-folder",
            tr("The system needs this folder.")
        },
        {
            "path",
            tr("That is not a path on this machine.")
        },
        {
            "into-itself",
            tr("A folder can't go into itself.")
        },
        {
            "same",
            tr("It is there already.")
        },
        {
            "size",
            tr("It is larger than the machine's owner allows.")
        },
        {
            "disk",
            tr("The disk could not be read or written.")
        },
        {
            "hash",
            tr("It did not arrive as it was sent.")
        },
        {
            "protocol",
            tr("The two sides did not understand each other.")
        },
        {
            "too-many",
            tr("Those are too many at once.")
        },
        {
            "links-left",
            tr("Links in it were left out.")
        },
        {
            "away",
            tr("Nobody came back for it.")
        },
        {
            "unknown",
            tr("This computer no longer knows about it.")
        },
        {
            "removed",
            tr("It was removed.")
        },
        {
            "over",
            tr("It is over already.")
        },
        {
            "more",
            tr("There is more than is shown.")
        }
    };

    return words.value(code, code);
}

QString DiskWords::place(const std::string& place)
{
    static const QHash<QString, QString> words
    {
        {
            "programs",
            tr("Programs")
        },
        {
            "people",
            tr("People's folders")
        },
        {
            "shared",
            tr("Shared")
        },
        {
            "settings",
            tr("Settings")
        },
        {
            "logs",
            tr("Logs")
        },
        {
            "temp",
            tr("Temporary files")
        }
    };

    return words.value(QString::fromStdString(place));
}

QString DiskWords::amount(std::uint64_t items, std::uint64_t bytes)
{
    const QString size = QtText::bytesIec(double(bytes));

    return items == 1 ? tr("1 file or folder, %1").arg(size)
                      : tr("%1 files and folders, %2").arg(QLocale().toString(qulonglong(items)), size);
}

// Every name goes in with the same call: one may have "%2" in it.
QString DiskWords::title(const Listed& o)
{
    const QString name = shown(files::Names::last(o.path));
    const QString what = o.paths > 1 ? tr("%1 and %2 more").arg(name, QString::number(o.paths - 1)) : name;

    const QString to = shown(o.to);
    switch (o.kind)
    {
    case Kind::Get:
        return tr("Get %1").arg(what);
    case Kind::Send:
        return tr("Send %1 to %2").arg(what, to);
    case Kind::Copy:
        return tr("Copy %1 to %2").arg(what, to);
    case Kind::Move:
        return tr("Move %1 to %2").arg(what, to);
    case Kind::MakeFolder:
        return tr("Make the folder %1").arg(shown(o.path));
    case Kind::Rename:
        return tr("Rename %1 to %2").arg(what, to);
    case Kind::Delete:
        return tr("Delete %1").arg(what);
    }

    return what;
}

QString DiskWords::running(const Listed& o)
{
    QStringList parts;

    if (!o.progress.counted)
    {
        return tr("Running");
    }

    if (o.progress.ofBytes > 0)
    {
        parts << tr("%1 of %2")
                     .arg(QtText::bytesIec(double(o.progress.bytes)), QtText::bytesIec(double(o.progress.ofBytes)));
    }
    else
    {
        parts << tr("%1 of %2").arg(QString::number(o.progress.items), QString::number(o.progress.ofItems));
    }

    if (o.speed > 0 && o.state == State::Running)
    {
        parts << tr("%1 a second").arg(QtText::bytesIec(double(o.speed)));
    }

    if (o.state == State::Running && o.secondsLeft() > 0)
    {
        parts << tr("about %1 left").arg(QString::fromStdString(base::ProgressText::duration(double(o.secondsLeft()))));
    }

    return parts.join(QStringLiteral(", "));
}

QString DiskWords::line(const Listed& o)
{
    const QString why = reason(QString::fromStdString(o.code));

    switch (o.state)
    {
    case State::Waiting:
        return o.waitsFor ? tr("Waits for another one with the same files") : tr("Waits for its turn");
    case State::Running:
        return running(o);
    case State::Paused:
        return o.progress.counted ? tr("Paused, %1").arg(running(o)) : tr("Paused");
    case State::Away:
        return tr("Waits for the console of %1").arg(shown(o.by));
    case State::Done:
        return why.isEmpty() ? tr("Done, %1")
                                   .arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(o.changed).time(),
                                                           QLocale::ShortFormat))
                             : tr("Done. %1").arg(why);
    case State::Failed:
        return o.detail.empty() ? why : tr("%1: %2").arg(shown(files::Names::last(o.detail)), why);
    case State::Removed:
        return tr("Removed");
    }

    return why;
}

int DiskWords::tone(const Listed& o)
{
    switch (o.state)
    {
    case State::Running:
        return int(Tone::Accent);
    case State::Done:
        return int(o.code.empty() ? Tone::Success : Tone::Warning);
    case State::Failed:
        return int(Tone::Danger);
    default:
        return int(Tone::Neutral);
    }
}

} // namespace updraft::fleet_ui

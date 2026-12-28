#include "updraft/setup_ui/ActivityLog.h"

#include "updraft/ui_style/Theme.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QUrl>

namespace updraft::setup_ui
{

ActivityLog::ActivityLog(const setup::SetupSession& session, QObject* parent)
    : QAbstractListModel(parent),
      m_session(session)
{
    pickPath = [this]
    {
        const QString name = QString::fromStdString(m_session.program().product) + QStringLiteral("-setup.log");

        return QFileDialog::getSaveFileName(nullptr, QObject::tr("Save log"), QDir::home().filePath(name),
                                            QObject::tr("Log files (*.log *.txt)"));
    };
}

QHash<int, QByteArray> ActivityLog::roleNames() const
{
    return { { LineRole, "line" }, { ToneRole, "tone" } };
}

QVariant ActivityLog::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const QString& line = m_lines[index.row()];

    return role == LineRole || role == Qt::DisplayRole ? QVariant(line)
           : role == ToneRole                          ? QVariant(toneOf(line))
                                                       : QVariant();
}

// Colour only helps the eye along: the words say the same.
int ActivityLog::toneOf(const QString& stamped)
{
    using ui_style::Tone;

    static const QList<std::pair<QLatin1StringView, Tone>> starts
    {
        {
            QLatin1StringView("Error"),
            Tone::Danger
        },
        {
            QLatin1StringView("Rolled back"),
            Tone::Danger
        },
        {
            QLatin1StringView("Could not be undone"),
            Tone::Danger
        },
        {
            QLatin1StringView("Rollback warning"),
            Tone::Danger
        },
        {
            QLatin1StringView("Warning"),
            Tone::Warning
        },
        {
            QLatin1StringView("Cancelled"),
            Tone::Warning
        },
        {
            QLatin1StringView("Installation completed"),
            Tone::Success
        },
        {
            QLatin1StringView("Removal completed"),
            Tone::Success
        }
    };

    const QStringView body = QStringView(stamped).mid(stamped.indexOf(u' ') + 1); // after the time
    for (const auto& [start, tone] : starts)
    {
        if (body.startsWith(start))
        {
            return int(tone);
        }
    }

    return int(Tone::None);
}

void ActivityLog::add(const QString& line)
{
    beginInsertRows({}, int(m_lines.size()), int(m_lines.size()));
    m_lines << QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss ")) +
                   QString::fromStdString(m_session.redact(line.toStdString()));
    endInsertRows();
}

bool ActivityLog::saveTo(const QString& path) const
{
    QFile file(path);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        return false;
    }

    file.write((m_lines.join(u'\n') + u'\n').toUtf8());
    return file.flush() && file.error() == QFileDevice::NoError;
}

void ActivityLog::copy() const
{
    QGuiApplication::clipboard()->setText(m_lines.join(u'\n'));
}

void ActivityLog::save()
{
    const QString path = pickPath();

    if (path.isEmpty())
    {
        return;
    }

    m_problem = saveTo(path) ? QString() : QObject::tr("Could not write %1.").arg(path);
    emit problemChanged();
}

void ActivityLog::openFolder() const
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file()).absolutePath()));
}

} // namespace updraft::setup_ui

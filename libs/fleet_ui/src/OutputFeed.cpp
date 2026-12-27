#include "updraft/fleet_ui/OutputFeed.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/ResultText.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

namespace updraft::fleet_ui
{

using sealed_script::PageReader;
using ui_style::Tone;

OutputFeed::OutputFeed(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    connect(client, &QtFleetClient::keysChanged, this,
            [this](bool given)
            {
                m_tried = m_tried || given;
                again();
            });
}

void OutputFeed::show(const QString& command, const QString& machine)
{
    if (command == m_command && machine == m_machine)
    {
        return;
    }

    m_command = command;
    m_machine = machine;
    m_job = {};
    again();
}

void OutputFeed::setJob(const QJsonObject& job)
{
    if (job == m_job)
    {
        return;
    }

    m_job = job;
    emit changed();
}

void OutputFeed::again()
{
    ++m_generation;
    m_after = 0;
    m_known = m_final = m_cut = m_inFlight = m_judged = m_automatic = false;
    m_sealed.clear();
    m_removed.clear();
    m_problem.clear();
    m_files.clear();
    m_chunks = {};
    emit grew();
    emit changed();

    if (!m_command.isEmpty() && !m_machine.isEmpty())
    {
        fetch();
    }
}

void OutputFeed::poll()
{
    if (!m_command.isEmpty() && !m_machine.isEmpty() && !m_final && !m_inFlight)
    {
        fetch();
    }
}

void OutputFeed::fetch()
{
    m_inFlight = true;
    const QString path =
        QStringLiteral("%1?machine=%2&after=%3")
            .arg(QString::fromStdString(PageReader::outputPath(m_command.toStdString(), m_automatic)), m_machine)
            .arg(m_after);
    m_client->poll(path,
                   [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject& body)
                   {
                       if (!self || generation != m_generation)
                       {
                           return;
                       }

                       m_inFlight = false;

                       const bool doubt =
                           body.value(u"automatic").toBool() || body.value(u"sealed").toString() == u"unproven";
                       if (status == 200 && doubt && !m_judged)
                       {
                           return askWhoApproved();
                       }

                       if (status == 200)
                       {
                           return take(body);
                       }

                       m_final = status == 403; // the role may not read this
                       const QString message = body.value(u"message").toString();
                       m_problem = !message.isEmpty() ? message
                                   : status == 0      ? tr("The fleet server can't be reached.")
                                                      : tr("The output can't be loaded.");
                       emit changed();
                   });
}

// The server calls it automatic, or shows clear text. That is only the reason to look: what was approved, and by whom, decides how it is read.
void OutputFeed::askWhoApproved()
{
    m_inFlight = true;
    m_client->poll(QString::fromStdString(PageReader::envelopePath(m_command.toStdString())),
                   [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject& body)
                   {
                       if (!self || generation != m_generation)
                       {
                           return;
                       }

                       m_inFlight = false;
                       m_judged = status != 0 && status < 500;

                       if (!m_judged)
                       {
                           m_problem = tr("The output can't be loaded.");
                           emit changed();
                           return;
                       }

                       m_automatic =
                           status == 200 && m_client->automatic(m_command.toStdString(), QtJson::fromQt(body));
                       fetch();
                   });
}

void OutputFeed::take(const QJsonObject& page)
{
    m_problem.clear();
    const QJsonArray chunks = page.value(u"chunks").toArray();

    for (const QJsonValue& c : chunks)
    {
        if (c[u"stream"].toString() == u"file")
        {
            m_files += c[u"data"].toString().toLatin1();
        }
        else
        {
            m_chunks.append(c);
        }
    }

    m_after = page.value(u"next").toInteger(m_after);
    m_sealed = page.value(u"sealed").toString(); // before the text it is about is drawn

    if (!chunks.isEmpty())
    {
        emit grew();
    }

    if (page.value(u"more").toBool())
    {
        emit changed();
        return fetch();
    }

    m_known = true;
    m_final = page.value(u"final").toBool();
    m_cut = page.value(u"truncated").toBool();
    m_removed = RemovedText::note(page, tr("The output"));
    emit changed();
}

QString OutputFeed::text() const
{
    QString out;

    for (const QJsonValue& c : m_chunks)
    {
        out += c[u"data"].toString();
    }

    return out;
}

CollectedFiles OutputFeed::files() const
{
    return { m_command, m_machine, m_files, m_client->machineKeys(m_machine) };
}

bool OutputFeed::hasPictures() const
{
    return text().contains(QLatin1String(fleet::Collect::kPictures) + u':');
}

bool OutputFeed::itsRuns() const
{
    return JobControls::standsForRuns(m_job);
}

QString OutputFeed::blank() const
{
    if (itsRuns())
    {
        return tr("Each run has its own output.");
    }

    if (!m_chunks.isEmpty() || m_command.isEmpty() || !m_problem.isEmpty() || !m_removed.isEmpty())
    {
        return {};
    }

    if (!m_sealed.isEmpty() && m_sealed != u"opened" && m_sealed != u"server")
    {
        return {}; // the note says what is known of it
    }

    if (!m_known)
    {
        return tr("Loading");
    }

    return m_final ? tr("It printed nothing.") : tr("Nothing yet.");
}

QString OutputFeed::note() const
{
    if (!m_problem.isEmpty())
    {
        return m_problem;
    }

    QStringList out{ m_removed };

    if (m_known && !m_final)
    {
        out << (JobControls::paused(m_job) ? tr("Paused: output goes on when the job is resumed.")
                                           : tr("Running: new output appears every few seconds."));
    }

    if (m_cut)
    {
        out << tr("Cut short at the agent's limit; the rest was not sent.");
    }

    out << ResultText::reason(m_job);
    out.removeAll(QString());
    return out.join(u' ');
}

int OutputFeed::noteTone() const
{
    return int(m_problem.isEmpty() ? Tone::Neutral : Tone::Danger);
}

QString OutputFeed::sealNoteOf(const QString& sealed, bool tried)
{
    return tried && sealed == u"no-key"
               ? tr("Encrypted. No key given here opens it, only the one that approved the script.")
               : PrivateScripts::noteText(sealed);
}

Tone OutputFeed::sealToneOf(const QString& sealed)
{
    return sealed == u"forged" || sealed == u"missing" || sealed == u"server-part" ? Tone::Danger
           : sealed == u"no-key" || sealed == u"unproven"                          ? Tone::Warning
                                                                                   : Tone::Neutral;
}

} // namespace updraft::fleet_ui

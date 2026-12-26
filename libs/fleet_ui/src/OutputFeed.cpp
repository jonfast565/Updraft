#include "updraft/fleet_ui/OutputFeed.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/ResultText.h"

#include <QPointer>

namespace updraft::fleet_ui {

using ui_style::Tone;

OutputFeed::OutputFeed(QtFleetClient *client, QObject *parent) : QObject(parent), m_client(client)
{
    connect(client, &QtFleetClient::keysChanged, this, [this](bool given) { m_tried = m_tried || given; again(); });
}

void OutputFeed::show(const QString &command, const QString &machine)
{
    if (command == m_command && machine == m_machine) return;
    m_command = command;
    m_machine = machine;
    m_job = {};
    again();
}

void OutputFeed::setJob(const QJsonObject &job)
{
    if (job == m_job) return;
    m_job = job;
    emit changed();
}

void OutputFeed::again()
{
    ++m_generation;
    m_after = 0;
    m_known = m_final = m_cut = m_inFlight = m_automatic = false;
    m_sealed.clear();
    m_removed.clear();
    m_problem.clear();
    m_files.clear();
    m_chunks = {};
    emit grew();
    emit changed();
    if (!m_command.isEmpty() && !m_machine.isEmpty()) fetch();
}

void OutputFeed::poll()
{
    if (!m_command.isEmpty() && !m_machine.isEmpty() && !m_final && !m_inFlight) fetch();
}

bool OutputFeed::automatic() const
{
    const QJsonArray all = m_client->commands();
    return m_automatic || std::any_of(all.begin(), all.end(), [this](const QJsonValue &c) { return c[u"id"].toString() == m_command && c[u"automatic"].isObject(); });
}

void OutputFeed::fetch()
{
    m_inFlight = true;
    const QString path = QStringLiteral("%1/%2/output?machine=%3&after=%4").arg(QLatin1String(automatic() ? "/admin/automation/runs" : "/admin/commands"), m_command, m_machine).arg(m_after);
    m_client->poll(path, [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject &body) {
        if (!self || generation != m_generation) return;
        m_inFlight = false;
        if (status == 200 && body.value(u"automatic").toBool() && !automatic()) {   // asked in the wrong place
            m_automatic = true;
            return fetch();
        }
        if (status == 200) return take(body);
        m_final = status == 403;   // the role may not read this
        const QString message = body.value(u"message").toString();
        m_problem = !message.isEmpty() ? message : status == 0 ? tr("The fleet server can't be reached.") : tr("The output can't be loaded.");
        emit changed();
    });
}

void OutputFeed::take(const QJsonObject &page)
{
    m_problem.clear();
    const QJsonArray chunks = page.value(u"chunks").toArray();
    for (const QJsonValue &c : chunks) {
        if (c[u"stream"].toString() == u"file") m_files += c[u"data"].toString().toLatin1();
        else m_chunks.append(c);
    }
    m_after = page.value(u"next").toInteger(m_after);
    if (!chunks.isEmpty()) emit grew();
    if (page.value(u"more").toBool()) return fetch();
    m_known = true;
    m_final = page.value(u"final").toBool();
    m_cut = page.value(u"truncated").toBool();
    m_removed = RemovedText::note(page, tr("The output"));
    m_sealed = page.value(u"sealed").toString();
    emit changed();
}

QString OutputFeed::text() const
{
    QString out;
    for (const QJsonValue &c : m_chunks) out += c[u"data"].toString();
    return out;
}

CollectedFiles OutputFeed::files() const { return {m_command, m_machine, m_files, m_client->machineKeys(m_machine)}; }
bool OutputFeed::hasPictures() const { return text().contains(QLatin1String(fleet::Collect::kPictures) + u':'); }

QString OutputFeed::blank() const
{
    if (!m_chunks.isEmpty() || m_command.isEmpty() || !m_problem.isEmpty() || !m_removed.isEmpty()) return {};
    if (!m_sealed.isEmpty() && m_sealed != u"opened") return {};   // the note says what is known of it
    if (!m_known) return tr("Loading");
    return m_final ? tr("It printed nothing.") : tr("Nothing yet.");
}

QString OutputFeed::note() const
{
    if (!m_problem.isEmpty()) return m_problem;
    QStringList out{m_removed};
    if (m_known && !m_final) out << (JobControls::paused(m_job) ? tr("Paused: output goes on when the job is resumed.") : tr("Running: new output appears every few seconds."));
    if (m_known && automatic()) out << tr("Opened by the fleet server.");
    if (m_cut) out << tr("Cut short at the agent's limit; the rest was not sent.");
    out << ResultText::reason(m_job);
    out.removeAll(QString());
    return out.join(u' ');
}

int OutputFeed::noteTone() const { return int(m_problem.isEmpty() ? Tone::Neutral : Tone::Danger); }

QString OutputFeed::sealNoteOf(const QString &sealed, bool tried)
{
    return tried && sealed == u"no-key" ? tr("Encrypted. No key given here opens it, only the one that signed the script.") : PrivateScripts::noteText(sealed);
}

Tone OutputFeed::sealToneOf(const QString &sealed)
{
    return sealed == u"forged" || sealed == u"missing" ? Tone::Danger : sealed == u"no-key" ? Tone::Warning : Tone::Neutral;
}

} // namespace updraft::fleet_ui

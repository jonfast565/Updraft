#include "updraft/fleet_ui/RunReview.h"
#include "updraft/base/Text.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet_ui/ConsoleCore.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using code_edit::ScriptText;
using fleet::ScriptLanguages;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

RunReview::RunReview(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_question{}
{
    connect(&m_key, &packager_ui::KeyModel::changed, this,
            [this]
            {
                m_problem.clear();
                emit changed();
            });
    connect(&m_times, &TimesForm::changed, this, &RunReview::changed);
    connect(core->privateScripts(), &PrivateScripts::changed, this, &RunReview::look);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &RunReview::look);
}

void RunReview::ask(const ScriptDesk::Question& question, Answer answer)
{
    if (m_answer)
    {
        return emit asked();
    }

    m_question = question;
    m_answer = std::move(answer);
    m_counted.clear();
    m_problem.clear();
    m_leaveOut = false;
    m_times.begin(question.request.name, question.request.schedule);
    m_key.begin();
    m_core->privateScripts()->refresh();
    look();
    emit asked();
}

// Somebody may vouch for a machine, or it may join, while this is open.
void RunReview::look()
{
    if (!m_answer)
    {
        return;
    }

    const PushTarget& to = m_question.request.target;
    m_question.reach = ScriptReach::of(m_core->client()->machines(), to, q(m_question.request.script.interpreter));
    m_missed = m_core->privateScripts()->offer(to, false).problem;
    m_offer = m_core->privateScripts()->offer(to, m_leaveOut);
    emit changed();
}

// ---- what it says ---------------------------------------------------------------------------------------------------

QString RunReview::language() const
{
    return q(ScriptLanguages::displayName(m_question.request.script.interpreter));
}

QString RunReview::name() const
{
    return m_question.request.name.isEmpty() ? tr("Untitled") : m_question.request.name;
}

QString RunReview::reach() const
{
    return m_question.reach.text(language());
}

QString RunReview::fingerprint() const
{
    return ScriptText::fingerprint(QByteArray::fromStdString(m_question.request.script.body));
}

QVariantList RunReview::facts() const
{
    const ScriptRunRequest& r = m_question.request;
    const fleet::Script& s = r.script;
    QVariantList out;
    const auto add = [&out](const QString& name, const QString& value)
    {
        out << QVariantMap
        {
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    };

    add(tr("Script"), name());
    const auto* def = ScriptLanguages::find(s.interpreter);
    const QString before = def ? q(base::Text::join(def->before, " ")) : QString();
    add(tr("Language"),
        !def ? language()
             : tr("%1, run as %2")
                   .arg(language(), before.isEmpty() ? q(def->program) : q(def->program) + u' ' + before));
    const auto lines = std::count(s.body.begin(), s.body.end(), '\n') + (s.body.empty() || s.body.back() != '\n');
    const bool crlf = s.body.find("\r\n") != std::string::npos;
    add(tr("Size"),
        tr("%1 bytes, %2, lines end in %3")
            .arg(QLocale().toString(qulonglong(s.body.size())), lines == 1 ? tr("1 line") : tr("%1 lines").arg(lines),
                 ScriptText::eolName(crlf ? ScriptText::Eol::Crlf : ScriptText::Eol::Lf)));
    QStringList args;

    for (const std::string& a : s.args)
    {
        args << u'[' + q(a) + u']';
    }

    if (!args.isEmpty())
    {
        add(tr("Arguments"), args.join(u' '));
    }

    for (const fleet::ScriptCheck& c : s.checks)
    {
        add(tr("Check"), LimitsText::check(c));
    }

    add(tr("Time limit"), tr("%1 min").arg(s.timeoutSec / 60));
    add(tr("Valid for"), r.validMinutes < 120 ? tr("%1 min").arg(r.validMinutes) : tr("%1 h").arg(r.validMinutes / 60));
    QStringList groups;

    for (const std::string& g : r.target.groups)
    {
        groups << q(g);
    }

    if (r.target.all)
    {
        add(tr("On"), tr("Every machine"));
    }

    if (!groups.isEmpty())
    {
        add(tr("Host groups"), groups.join(QStringLiteral(", ")));
    }

    QStringList names = m_offer.names; // whom it is encrypted for, as the server lists them now

    const qsizetype more = names.size() - 8;
    if (more > 0)
    {
        names = names.mid(0, 8) << tr("and %1 more").arg(more);
    }

    if (!names.isEmpty())
    {
        add(tr("Machines"), names.join(QStringLiteral(", ")));
    }

    return out;
}

QStringList RunReview::notes() const
{
    const ScriptRunRequest& r = m_question.request;
    QStringList out;
    out << tr("The console can't tell if %1 is allowed. Agents that forbid it refuse.").arg(language());

    if (const auto* def = ScriptLanguages::find(r.script.interpreter); def && def->utf8Bom)
    {
        out << tr("The agent adds the UTF-8 byte order mark PowerShell needs.");
    }

    return out;
}

QStringList RunReview::warnings() const
{
    QStringList out;

    for (const fleet::ScriptWarning& w : m_question.warnings)
    {
        out << q(w.text);
    }

    return out;
}

QString RunReview::second() const
{
    return m_core->needsTwo(fleet::CommandAction::RunScript) ? tr("Waits for a second person's approval.") : QString();
}

// ---- the answer -----------------------------------------------------------------------------------------------------

QString RunReview::whyNot() const
{
    if (counts() && m_counted.trimmed() != QString::number(expected()))
    {
        return tr("Type the number of machines.");
    }

    if (!m_times.problem().isEmpty())
    {
        return tr("Complete the schedule.");
    }

    if (!m_offer.problem.isEmpty())
    {
        return canLeaveOut() ? tr("Not every machine can get it.") : tr("These machines can't get it.");
    }

    return !m_key.ready() ? tr("Choose the approval key.") : QString();
}

void RunReview::setCounted(const QString& text)
{
    m_counted = text;
    emit changed();
}

void RunReview::setLeaveOut(bool on)
{
    m_leaveOut = on;
    look();
}

void RunReview::run()
{
    if (!m_answer || !whyNot().isEmpty())
    {
        return;
    }

    const keys::KeyRef key = m_key.key();

    if (const QString why = m_key.accepted(); !why.isEmpty())
    { // it was to be remembered, and could not be
        m_problem = why;
        return emit changed();
    }

    finish(
    {
        ScriptDesk::Confirmation::Answer::Run,
        key,
        { m_leaveOut && canLeaveOut(), m_offer.ids },
        m_times.schedule()
    });
}

void RunReview::stage()
{
    if (m_answer && canStage())
    {
        finish({ ScriptDesk::Confirmation::Answer::Stage, {}, {}, {} });
    }
}

void RunReview::finish(const ScriptDesk::Confirmation& c)
{
    const Answer answer = std::exchange(m_answer, {}); // it may ask the next question itself
    emit finished();
    answer(c);
}

void RunReview::copyFingerprint() const
{
    QGuiApplication::clipboard()->setText(fingerprint());
}

void RunReview::cancel()
{
    m_answer = {};
    emit finished();
}

void RunReview::close()
{
    m_answer = {};
}

} // namespace updraft::fleet_ui

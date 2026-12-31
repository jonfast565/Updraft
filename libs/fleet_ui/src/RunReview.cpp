#include "updraft/fleet_ui/RunReview.h"

#include "updraft/base/Text.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/LimitsText.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using code_edit::ScriptText;
using fleet::ScriptLanguages;

QString RunReview::q(const std::string& s)
{
    return QString::fromStdString(s);
}

RunReview::RunReview(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_question{}
{
    const auto onChanged = [this]
    {
        m_problem.clear();
        emit changed();
    };

    connect(&m_key, &packager_ui::KeyModel::changed, this, onChanged);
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
    QVariantList out;

    addScript(&out);
    addLimits(&out);
    addTargets(&out);
    return out;
}

void RunReview::addFact(QVariantList* out, const QString& name, const QString& value)
{
    *out << QVariantMap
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
}

void RunReview::addScript(QVariantList* out) const
{
    const fleet::Script& script = m_question.request.script;

    addFact(out, tr("Script"), name());

    const auto* known = ScriptLanguages::find(script.interpreter);
    const QString before = known ? q(base::Text::join(known->before, " ")) : QString();

    addFact(out, tr("Language"),
            !known ? language()
                   : tr("%1, run as %2")
                         .arg(language(), before.isEmpty() ? q(known->program) : q(known->program) + u' ' + before));

    const auto lines = std::ranges::count(script.body, '\n') + (script.body.empty() || script.body.back() != '\n');
    const bool crlf = script.body.find("\r\n") != std::string::npos;

    addFact(out, tr("Size"),
            tr("%1 bytes, %2, lines end in %3")
                .arg(QLocale().toString(qulonglong(script.body.size())),
                     lines == 1 ? tr("1 line") : tr("%1 lines").arg(lines),
                     ScriptText::eolName(crlf ? ScriptText::Eol::Crlf : ScriptText::Eol::Lf)));

    QStringList args;

    for (const std::string& argument : script.args)
    {
        args << u'[' + q(argument) + u']';
    }

    if (!args.isEmpty())
    {
        addFact(out, tr("Arguments"), args.join(u' '));
    }
}

void RunReview::addLimits(QVariantList* out) const
{
    const ScriptRunRequest& request = m_question.request;
    const fleet::Script& script = request.script;

    for (const fleet::ScriptCheck& check : script.checks)
    {
        addFact(out, tr("Check"), LimitsText::check(check));
    }

    addFact(out, tr("Time limit"), tr("%1 min").arg(script.timeoutSec / 60));
    addFact(out, tr("Valid for"),
            request.validMinutes < 120 ? tr("%1 min").arg(request.validMinutes)
                                       : tr("%1 h").arg(request.validMinutes / 60));
}

void RunReview::addTargets(QVariantList* out) const
{
    const ScriptRunRequest& request = m_question.request;
    QStringList groups;

    for (const std::string& group : request.target.groups)
    {
        groups << q(group);
    }

    if (request.target.all)
    {
        addFact(out, tr("On"), tr("Every machine"));
    }

    if (!groups.isEmpty())
    {
        addFact(out, tr("Host groups"), groups.join(QStringLiteral(", ")));
    }

    QStringList names = m_offer.names; // whom it is encrypted for, as the server lists them now

    const qsizetype more = names.size() - 8;
    if (more > 0)
    {
        names = names.mid(0, 8) << tr("and %1 more").arg(more);
    }

    if (!names.isEmpty())
    {
        addFact(out, tr("Machines"), names.join(QStringLiteral(", ")));
    }
}

QStringList RunReview::notes() const
{
    const ScriptRunRequest& request = m_question.request;
    QStringList out;

    out << tr("The console can't tell if %1 is allowed. Agents that forbid it refuse.").arg(language());

    if (const auto* def = ScriptLanguages::find(request.script.interpreter); def && def->utf8Bom)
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
    return m_core->sender()->needsTwo(fleet::CommandAction::RunScript) ? tr("Waits for a second person's approval.")
                                                                       : QString();
}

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
    {
        // it was to be remembered, and could not be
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

#include "updraft/ui/KeepUpdatedDesk.h"

#include "updraft/base/Process.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>

namespace updraft::ui
{

using base::Json;

namespace
{

constexpr const char* kAsked = "keepUpdated/asked";
constexpr int kLookMs = 30000;

} // namespace

KeepUpdatedDesk::KeepUpdatedDesk(QObject* parent)
    : QObject(parent),
      m_program(AgentHelper::installed())
{
    m_wait.setSingleShot(true);
    connect(&m_wait, &QTimer::timeout, this, &KeepUpdatedDesk::look);
}

Json KeepUpdatedDesk::ask(const std::string& program, bool own)
{
    base::Process::Options options;
    options.timeoutMs = kLookMs;
    const auto result = base::Process::run(program, { "keep-updated", "--look", own ? "--user" : "--system" }, options);

    return Json::parse(result.output).value_or(Json());
}

// An agent that is there needs a moment to answer; one that answers is set up.
void KeepUpdatedDesk::start(std::unique_ptr<QSettings> settings, int afterMs)
{
    m_settings = std::move(settings);
    m_wait.start(afterMs);
}

void KeepUpdatedDesk::look()
{
    if (m_program.empty() || (m_answers && m_answers()))
    {
        return;
    }

    auto lookInBackground =
        [self = QPointer(this), look = m_look, program = m_program, own = AgentHelper::isOwn(m_program)]
    {
        const Json said = look(program, own);

        auto tell = [self, said]
        {
            if (self)
            {
                self->looked(said);
            }
        };

        QMetaObject::invokeMethod(qApp, std::move(tell), Qt::QueuedConnection);
    };

    QThreadPool::globalInstance()->start(std::move(lookInBackground));
}

// "unreadable": only an administrator may see whether it is set up. The agent doesn't answer, so it hardly is; updraftd
// looks again with an administrator's rights before it writes anything.
void KeepUpdatedDesk::looked(const Json& said)
{
    const std::string why = said["why"].isString() ? said["why"].asString() : "unknown";

    m_offered = why.empty() || why == "unreadable";
    m_needsToken = !said["open"].asBool();
    emit changed();

    if (!offered() || !m_settings || m_settings->value(kAsked).toBool())
    {
        return;
    }

    emit asksNow();
    begin();
}

void KeepUpdatedDesk::setToken(const QString& token)
{
    if (token == m_token)
    {
        return;
    }

    m_token = token;
    m_refused.clear();
    emit changed();
}

QString KeepUpdatedDesk::whyNot() const
{
    if (m_busy)
    {
        return tr("Checking");
    }

    return m_needsToken && m_token.trimmed().isEmpty() ? tr("Fill in the token.") : QString();
}

void KeepUpdatedDesk::begin()
{
    m_token.clear();
    m_refused.clear();
    emit changed();
    emit asked();
}

void KeepUpdatedDesk::leave()
{
    m_token.clear();
    remember();
    emit changed();
}

void KeepUpdatedDesk::remember()
{
    if (m_settings)
    {
        m_settings->setValue(kAsked, true);
    }
}

void KeepUpdatedDesk::turnOn()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    AgentHelper::Job job
    {
        m_program,
        "keep-updated",
        "--request",
        { asksFirst() ? "--system" : "--user" },
        Json().set("token", m_needsToken ? m_token.trimmed().toStdString() : std::string()).dump(),
        tr("Updraft wants to keep itself up to date.").toStdString(),
        asksFirst()
    };

    m_busy = true;
    m_refused.clear();
    emit changed();

    auto then = [self = QPointer(this)](const AgentHelper::Result& result)
    {
        if (self)
        {
            self->answered(result);
        }
    };

    AgentHelper::start(m_run, std::move(job), std::move(then));
}

void KeepUpdatedDesk::answered(const AgentHelper::Result& result)
{
    m_busy = false;

    if (!result.ok)
    {
        m_refused = result.denied           ? QString()
                    : result.output.empty() ? tr("It did not work.")
                                            : QString::fromStdString(result.output).remove(QStringLiteral("error: "));
        emit changed();
        return;
    }

    m_token.clear();
    m_offered = false;
    remember();
    emit changed();
    emit turnedOn();
}

} // namespace updraft::ui

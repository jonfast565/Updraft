#include "updraft/setup_ui/SetupRun.h"

#include "updraft/setup/ElevatedInstall.h"
#include "updraft/setup_ui/SetupWords.h"

#include <QThread>

#include <algorithm>

namespace updraft::setup_ui
{

// Passes on what the interpreter says; everything arrives on the window's thread.
class SetupRun::RunHost : public uds::Host
{
public:
    explicit RunHost(SetupRun& run)
        : m_run(run)
    {}

    void detail(const std::string& text) override { emit m_run.line(SetupWords::q(text)); }

    void prerequisite(const std::string& what) override { emit m_run.prerequisite(SetupWords::q(what)); }

    void progress(int index, int count, const std::string& what) override
    {
        emit m_run.step(index, count, SetupWords::q(what));

        if (const std::string stepLine = setup::LoggingHost::stepLine(index, count, what); !stepLine.empty())
        {
            detail(stepLine);
        }
    }

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        emit m_run.stepProgress(done, total, SetupWords::q(item));
    }

    bool cancelled() override { return m_run.m_stop; }

    std::string messageBox(const std::string& type, const std::string& text, const std::string& standard) override
    {
        return m_run.m_session.options().silent ? standard : m_run.m_question.ask(type, text, standard);
    }

private:
    SetupRun& m_run;
};

SetupRun::SetupRun(setup::SetupSession& session, Mode mode, ActivityLog* log, QObject* parent)
    : QObject(parent),
      m_session(session),
      m_mode(mode)
{
    connect(this, &SetupRun::line, log, &ActivityLog::add);
}

SetupRun::~SetupRun()
{
    m_stop = true;
    m_question.giveUp();

    if (m_thread)
    {
        m_thread->wait();
    }
}

void SetupRun::start()
{
    if (m_thread)
    {
        return;
    }

    const auto key = [this]
    {
        work();
    };

    m_thread.reset(QThread::create(key));
    m_thread->start();
    emit changed();
}

void SetupRun::stop()
{
    if (!running() || m_stop)
    {
        return;
    }

    m_stop = true;
    m_question.giveUp();
    emit changed();
}

void SetupRun::work()
{
    if (m_mode != Mode::Uninstall && !m_session.program().requirements.empty())
    {
        const auto needs = m_session.requirements();

        const auto matches = [this](const uds::RequirementStatus& r)
        {
            return r.willInstall && m_session.concerns(r);
        };

        emit packages(1 + int(std::ranges::count_if(needs, matches)));
    }

    RunHost host(*this);
    const uds::RunResult result = setup::ElevatedInstall::isNeeded(m_session)
                                      ? setup::ElevatedInstall::run(m_session, &host)
                                  : m_mode == Mode::Uninstall ? m_session.uninstall(&host)
                                                              : m_session.install(&host);

    for (const std::string& l : setup::LoggingHost::resultLines(result, m_mode == Mode::Uninstall))
    {
        host.detail(l);
    }

    auto finishRun = [this, result]
    {
        m_result = result;
        m_finished = true;
        emit changed();
        emit ended(result.ok);
    };

    QMetaObject::invokeMethod(this, std::move(finishRun), Qt::QueuedConnection);
}

} // namespace updraft::setup_ui

#include "updraft/setup_ui/SetupRun.h"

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

        if (const std::string l = setup::LoggingHost::stepLine(index, count, what); !l.empty())
        {
            detail(l);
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

    m_thread.reset(QThread::create(
        [this]
        {
            work();
        }));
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
        emit packages(1 + int(std::count_if(needs.begin(), needs.end(),
                                            [](const uds::RequirementStatus& r)
                                            {
                                                return r.willInstall;
                                            })));
    }

    RunHost host(*this);
    const uds::RunResult r = m_mode == Mode::Uninstall ? m_session.uninstall(&host) : m_session.install(&host);

    for (const std::string& l : setup::LoggingHost::resultLines(r, m_mode == Mode::Uninstall))
    {
        host.detail(l);
    }

    QMetaObject::invokeMethod(
        this,
        [this, r]
        {
            m_result = r;
            m_finished = true;
            emit changed();
            emit ended(r.ok);
        },
        Qt::QueuedConnection);
}

} // namespace updraft::setup_ui

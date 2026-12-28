#include "updraft/terminal/HostSession.h"

#include <algorithm>
#include <utility>

namespace updraft::terminal
{

using M = Messages;

HostSession::HostSession(Options options, Events events)
    : m_opt(std::move(options)),
      m_events(std::move(events)),
      m_line({ fleet::SessionProof::Use::Terminal, m_opt.session, m_opt.viewerKey, m_opt.machineId, m_opt.limits },
             this->events())
{}

HostSession::~HostSession()
{
    m_line.close();
}

session::HostLine::Events HostSession::events()
{
    session::HostLine::Events events;

    events.received = [this](const std::string& plain)
    {
        received(plain);
    };

    events.begin = [this]
    {
        startShell();
    };

    events.stopping = [this]
    {
        stopping();
    };

    events.finish = [this](const std::string& reason)
    {
        return finish(reason);
    };

    events.ended = [this]
    {
        if (m_events.ended)
        {
            m_events.ended(m_summary);
        }
    };

    return events;
}

// The shell is taken down in finish(), never on the thread of whoever ends the session.
void HostSession::stopping()
{
    {
        const std::lock_guard lock(m_lock);

        m_over = true;

        if (m_pty)
        {
            m_pty->hangUp();
        }
    }

    m_wake.notify_all();
}

void HostSession::startShell()
{
    Pty::Options options;
    options.program = m_opt.shell.program;
    options.args = m_opt.shell.args;
    options.environment = m_opt.shell.environment(m_opt.environment);
    options.workingDir = m_opt.shell.home;

    {
        const std::lock_guard lock(m_lock);

        options.cols = m_ready->cols;
        options.rows = m_ready->rows;
    }

    std::string why;
    std::shared_ptr<Pty> pty = Pty::start(options, &why);

    if (!pty)
    {
        return end("start");
    }

    {
        const std::lock_guard lock(m_lock);

        m_pty = pty;
        m_line.setLive();
        m_summary.started = true;

        if (m_ready->cols != options.cols || m_ready->rows != options.rows)
        {
            pty->resize(m_ready->cols, m_ready->rows);
        }

        if (m_over)
        {
            pty->hangUp(); // it ended meanwhile
        }
    }

    send(M::Welcome
    {
        std::uint32_t(m_opt.limits.longest.count() / 1000),
        m_opt.shell.account,
        m_opt.shell.program
    });

    if (m_events.live)
    {
        m_events.live();
    }

    const auto work = [this]
    {
        readShell();
    };

    m_reader = std::thread(work);

    const auto listener = [this]
    {
        writeShell();
    };

    m_writer = std::thread(listener);
}

// Output is never left out: when the console is behind, the shell waits, as at any terminal.
void HostSession::readShell()
{
    std::string piece;
    bool over = false;

    for (;;)
    {
        std::size_t room = 0;

        {
            std::unique_lock lock(m_lock);

            const auto rule = [this]
            {
                return m_over || m_sent - m_acked < M::kWindow;
            };

            m_wake.wait(lock, rule);

            if (m_over)
            {
                break;
            }

            room = std::size_t(std::min<std::uint64_t>(M::kChunk, M::kWindow - (m_sent - m_acked)));
        }

        if (!m_pty->read(&piece, room))
        {
            break;
        }

        {
            const std::lock_guard lock(m_lock);

            m_sent += piece.size();
        }

        send(M::Output
        {
            piece
        });
    }

    {
        const std::lock_guard lock(m_lock);

        over = m_over;
    }

    if (over)
    {
        while (m_pty->read(&piece, M::kChunk))
        {
        } // to the end: a shell being closed may wait for its last words to be read

        return;
    }

    const std::optional<int> code = m_pty->exitCode();

    {
        const std::lock_guard lock(m_lock);

        m_summary.exitCode = code;
    }

    if (code)
    {
        send(M::Exit
        {
            *code
        });
    }

    end("exited");
}

void HostSession::writeShell()
{
    std::uint64_t done = 0;
    for (;;)
    {
        std::string piece;

        {
            std::unique_lock lock(m_lock);

            const auto rule = [this]
            {
                return m_over || !m_input.empty();
            };

            m_wake.wait(lock, rule);

            if (m_over)
            {
                return;
            }

            piece = m_input.substr(0, M::kChunk);
        }

        if (!m_pty->write(piece))
        {
            return; // the reader sees the end
        }

        done += piece.size();

        {
            const std::lock_guard lock(m_lock);

            m_input.erase(0, piece.size());
        }

        send(M::Ack
        {
            done
        });
    }
}

std::string HostSession::finish(const std::string& reason)
{
    if (m_reader.joinable())
    {
        m_reader.join();
    }

    if (m_writer.joinable())
    {
        m_writer.join();
    }

    std::shared_ptr<Pty> pty;

    {
        const std::lock_guard lock(m_lock);

        m_summary.reason = reason;

        if (m_summary.started)
        {
            m_summary.seconds = m_line.seconds();
        }

        m_summary.typed = m_received;
        m_summary.printed = m_sent;
        pty = std::move(m_pty);
    }

    pty.reset(); // the shell is gone before anyone is told so
    return Wire::encode(M::Bye
    {
        reason
    });
}

void HostSession::received(const std::string& plain)
{
    const auto wire = Wire::decode(plain);

    if (!wire)
    {
        return end("protocol");
    }

    const bool early = std::holds_alternative<M::Ready>(*wire) || std::holds_alternative<M::Ping>(*wire) ||
                       std::holds_alternative<M::Bye>(*wire);
    bool ready = false;

    {
        const std::lock_guard lock(m_lock);

        if (m_over)
        {
            return;
        }

        ready = m_ready.has_value();
    }

    if (!ready && !early)
    {
        return end("protocol");
    }

    const auto handleMessage = [this](const auto& x)
    {
        on(x);
    };

    std::visit(handleMessage, *wire);
}

void HostSession::on(const M::Ready& m)
{
    {
        const std::lock_guard lock(m_lock);

        if (!m_ready)
        {
            m_ready = m;
            m_line.begin();
            return;
        }
    }

    end("protocol");
}

void HostSession::on(const M::Resize& m)
{
    const std::lock_guard lock(m_lock);
    *m_ready = { m.cols, m.rows };

    if (m_pty)
    {
        m_pty->resize(m.cols, m.rows);
    }
}

void HostSession::on(const M::Input& m)
{
    {
        const std::lock_guard lock(m_lock);

        m_received += m.data.size();
        m_input += m.data;

        if (m_input.size() <= M::kWindow)
        {
            m_wake.notify_all();
            return;
        }
    }

    end("protocol"); // more than it may have on its way
}

void HostSession::on(const M::Ack& m)
{
    {
        const std::lock_guard lock(m_lock);

        if (m.total >= m_acked && m.total <= m_sent)
        {
            m_acked = m.total;
            m_wake.notify_all();
            return;
        }
    }

    end("protocol");
}

} // namespace updraft::terminal

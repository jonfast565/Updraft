#include "updraft/agent_install/InstallLogStream.h"

#include "updraft/base/Crypto.h"

namespace updraft::agent
{

ScriptRunner::Options InstallLogStream::optionsFor(std::size_t maxOutput,
                                                   const std::function<void(ScriptChunk)>& onChunk)
{
    ScriptRunner::Options options;
    options.maxOutput = maxOutput;
    options.onChunk = onChunk;

    return options;
}

InstallLogStream::InstallLogStream(Job job, std::size_t maxOutput, Sink sink)
    : m_job(std::move(job)),
      m_sink(std::move(sink)),
      m_options(optionsFor(maxOutput,
                           [this](ScriptChunk c)
                           {
                               base::Json json;

                               json.set("type", "command_output")
                                   .set("machine", m_job.machine)
                                   .set("command", m_job.log)
                                   .set("seq", c.seq)
                                   .set("stream", c.stream)
                                   .set("data", c.data);
                               m_sink(json);
                           })),
      m_chunks(m_options)
{}

std::string InstallLogStream::newLogId()
{
    return "job-" + base::Crypto::toHex(base::Crypto::randomBytes(8));
}

base::Json InstallLogStream::record(const std::string& state) const
{
    base::Json json;

    json.set("type", "install_log")
        .set("machine", m_job.machine)
        .set("log", m_job.log)
        .set("product", m_job.product)
        .set("version", m_job.version)
        .set("kind", m_job.kind)
        .set("state", state);

    if (state != "running" && state != "paused")
    {
        json.set("bytes", m_chunks.bytes()).set("truncated", m_chunks.truncated());
    }

    return json;
}

void InstallLogStream::begin()
{
    m_sink(record("running"));
}

void InstallLogStream::line(const std::string& text, bool error)
{
    if (m_ended)
    {
        return;
    }

    m_chunks.add(error ? "err" : "out", text + "\n");
    m_chunks.tick();
}

void InstallLogStream::tick()
{
    if (!m_ended)
    {
        m_chunks.tick();
    }
}

void InstallLogStream::setPaused(bool paused)
{
    if (m_ended)
    {
        return;
    }

    m_chunks.finish(); // the line that says why goes before the state
    m_sink(record(paused ? "paused" : "running"));
}

// The last lines go before the end record, so the server has the whole log when it learns the job is over.
void InstallLogStream::end(const std::string& state)
{
    if (m_ended)
    {
        return;
    }

    m_chunks.finish();
    m_ended = true;
    m_sink(record(state));
}

} // namespace updraft::agent

#include "updraft/legacy/Progress.h"

#include "updraft/legacy/Files.h"

#include <algorithm>

namespace updraft::legacy
{

void Progress::reach(std::int64_t bytes)
{
    m_done = bytes;

    if (m_total <= 0)
    {
        return;
    }

    const int now =
        m_from + int(double(m_to - m_from) * double(std::clamp<std::int64_t>(bytes, 0, m_total)) / double(m_total));

    if (now == m_said)
    {
        return;
    }

    m_said = now;
    m_host.progress(now);
}

std::unique_ptr<Stream> Progress::counted(Host& host, std::unique_ptr<Stream> in, std::int64_t total, int from, int to)
{
    class Counted : public Stream
    {
    public:
        Counted(std::unique_ptr<Stream> in, Progress progress)
            : m_in(std::move(in)),
              m_progress(progress)
        {}

        std::ptrdiff_t read(char* to, std::size_t max) override
        {
            const std::ptrdiff_t n = m_in->read(to, max);

            if (n > 0)
            {
                m_progress.add(n);
            }

            return n;
        }

        bool write(const char*, std::size_t) override { return false; }

        bool finish() override { return m_in->finish(); }

    private:
        std::unique_ptr<Stream> m_in;
        Progress m_progress;
    };

    if (!in)
    {
        return nullptr;
    }

    return std::make_unique<Counted>(std::move(in), Progress(host, total, from, to));
}

} // namespace updraft::legacy

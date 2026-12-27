#include "updraft/legacy/Progress.h"

#include "updraft/legacy/Files.h"

#include <algorithm>
#include <charconv>
#include <utility>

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

bool Bars::working(const std::string& what)
{
    if (what.empty())
    {
        return false;
    }

    const bool other = m_text != what || m_percent != -1;
    m_text = what;
    m_percent = -1;
    return other;
}

bool Bars::progress(int percent)
{
    const int now = std::clamp(percent, -1, 100);
    return !m_text.empty() && std::exchange(m_percent, now) != now;
}

int Bars::all() const
{
    const int here = m_step.from + (m_step.to - m_step.from) * std::max(0, m_percent) / 100;
    return ((m_step.number - 1) * 100 + here) / std::max(1, m_step.of);
}

std::string Bars::said() const
{
    const std::string which =
        several() ? " (" + std::to_string(m_step.number) + " of " + std::to_string(m_step.of) + ")" : std::string();
    return m_text + which + "..." + (m_percent < 0 ? std::string() : " " + std::to_string(m_percent) + "%");
}

std::string Bars::ini() const
{
    std::string out;

    for (const int n : { m_percent, m_step.number, m_step.of, m_step.from, m_step.to })
    {
        out += std::to_string(n) + " ";
    }

    return out + m_text + "\n";
}

std::optional<Bars> Bars::read(std::string_view ini)
{
    constexpr std::size_t kMostText = 200;

    if (ini.empty() || ini.back() != '\n')
    {
        return std::nullopt;
    }

    ini.remove_suffix(1);
    int n[5] = {};

    for (int& one : n)
    {
        const auto [end, error] = std::from_chars(ini.data(), ini.data() + ini.size(), one);

        if (error != std::errc() || end == ini.data() + ini.size() || *end != ' ')
        {
            return std::nullopt;
        }

        ini.remove_prefix(std::size_t(end - ini.data()) + 1);
    }

    const auto [percent, number, of, from, to] = n;

    const bool sound = percent >= -1 && percent <= 100 && number >= 1 && number <= of && of <= 10000 && from >= 0 &&
                       from <= to && to <= 100;
    if (!sound || ini.empty() || ini.size() > kMostText || ini.find('\n') != std::string_view::npos)
    {
        return std::nullopt;
    }

    Bars b;
    b.m_text = ini;
    b.m_percent = percent;
    b.m_step = { number, of, from, to };
    return b;
}

ProgressFile::~ProgressFile()
{
    if (m_written)
    {
        m_host.remove(m_path);
    }
}

void ProgressFile::working(const std::string& what)
{
    if (m_bars.working(what))
    {
        write();
    }
}

void ProgressFile::progress(int percent)
{
    const bool first = m_bars.percent() < 0; // the window can stop guessing
    if (m_bars.progress(percent) && (first || m_host.uptimeSeconds() != m_when))
    {
        write();
    }
}

// An extra: where it cannot be written, the window shows that something is going on, but not how far it is.
void ProgressFile::write()
{
    std::string ignored;
    m_when = m_host.uptimeSeconds();
    m_written = Files::write(m_host, m_path, m_bars.ini(), &ignored) || m_written;
}

} // namespace updraft::legacy

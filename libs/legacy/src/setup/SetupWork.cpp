#include "updraft/legacy/SetupWork.h"

#include "updraft/legacy/Computer.h"
#include "updraft/legacy/InstallerSystem.h"
#include "updraft/stuffit/Stream.h"

namespace updraft::legacy
{

void SetupWork::working(const std::string& what)
{
    if (!what.empty())
    {
        m_what = what;
        m_path.clear();
        m_percent = m_filePercent = -1;
        note(what);
    }

    tell();
}

void SetupWork::progress(int percent)
{
    if (percent != m_percent)
    {
        m_percent = percent;
        tell();
    }
}

void SetupWork::file(const std::string& path, int percent)
{
    if (path == m_path && percent == m_filePercent)
    {
        return;
    }

    m_path = path;
    m_filePercent = percent;
    tell();
}

void SetupWork::note(const std::string& line)
{
    m_lines.push_back(line);
}

std::string SetupWork::fileLine() const
{
    const std::size_t cut = m_path.find_last_of("/\\:");

    return m_path.empty() ? std::string() : "File: " + m_path.substr(cut == std::string::npos ? 0 : cut + 1);
}

std::string SetupWork::allLine() const
{
    return m_percent < 0 ? m_what : m_what + ": " + std::to_string(m_percent) + " %";
}

std::string SetupWork::folder(Host& host, const InstallerSystem& system)
{
    const std::string own = system.logFolder();

    return own.empty() ? host.computer()->places(true)["TEMP"] : own;
}

std::string SetupWork::text(const char* end) const
{
    std::string out;

    for (const std::string& line : m_lines)
    {
        out += line + end;
    }

    return out;
}

std::string SetupWork::write(Host& host, const std::string& folder) const
{
    if (folder.empty())
    {
        return {};
    }

    const Paths::Style style = host.paths().style();
    const char* end = style == Paths::Style::Windows ? "\r\n" : style == Paths::Style::Classic ? "\r" : "\n";
    const std::string path = host.paths().join(folder, kFile);
    const auto out = host.open(path, true);
    const std::string text = Charset::fromUtf8(this->text(end), host.charset());

    return out && out->write(text.data(), text.size()) && out->finish() ? path : std::string();
}

void SetupWork::tell() const
{
    if (changed)
    {
        changed();
    }
}

} // namespace updraft::legacy

#include "updraft/lite/Cli.h"

#include "updraft/lite/Files.h"

namespace updraft::lite {

namespace {
constexpr const char *kUsage = "Usage: check | install PRODUCT | install-all | status";
}

const char *Cli::explain(int code)
{
    switch (code) {
    case Busy: return "Updraft is already working. Try again in a while.";
    case NoAccess: return "Only an administrator can do that.";
    case Exposed: return "Updraft does nothing while others can change its folder. Only administrators may.";
    default: return "";
    }
}

int Cli::run(const std::vector<std::string> &args)
{
    m_error.clear();
    m_checked.clear();
    m_engine.reset();
    const std::string verb = args.empty() ? std::string() : args[0];
    const bool named = verb == "install";
    if ((verb != "check" && verb != "status" && verb != "install-all" && !named) || args.size() != (named ? 2u : 1u)) return fail(kUsage, Usage);
    if (!open()) return Failed;
    if (verb == "status") return Ok;
    m_host.working("Checking");
    if (!check()) return Failed;
    if (named) {
        std::string why;
        return m_engine->install(args[1], &why) ? int(Ok) : fail(args[1] + ": " + why);
    }
    if (verb == "install-all") m_engine->installAll();
    else m_engine->installAutomatic();
    return Ok;
}

bool Cli::open()
{
    std::string why;
    const Paths paths = m_host.paths();
    const auto bytes = Files::read(m_host, paths.join(m_folder, "config.jsn"), Config::kMaxBytes, &why);
    auto config = bytes ? Config::fromJson(*bytes, paths, &why) : std::nullopt;
    if (!config) { m_error = why; return false; }
    m_engine.emplace(m_host, std::move(*config), m_folder);
    if (m_engine->open(&m_error)) return true;
    m_engine.reset();
    return false;
}

bool Cli::check()
{
    if (!m_engine->check(&m_error)) return false;
    m_checked = m_engine->clock();
    return true;
}

std::string Cli::oneLine(const std::string &s)
{
    std::string out = s;
    for (char &c : out)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return out;
}

std::string Cli::output() const
{
    std::string out = m_error.empty() ? std::string() : oneLine(m_error) + "\n";
    if (!m_engine) return out;
    for (const ProductStatus &s : m_engine->status()) {
        out += s.name + "  " + (s.installed.empty() ? "-" : s.installed);
        if (!s.available.empty()) out += " -> " + s.available;
        out += "  " + oneLine(s.message) + (s.restart && s.message != "Restart to finish" ? " (restart needed)" : "") + "\n";
    }
    return out + "Machine: " + m_engine->machineId() + "\n";
}

} // namespace updraft::lite

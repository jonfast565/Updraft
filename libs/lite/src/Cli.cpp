#include "updraft/lite/Cli.h"

#include "updraft/lite/CentralSettings.h"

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
    if (verb == "status") return open(false) ? Ok : Failed;
    if (!openAndTalk()) return Failed;
    m_host.working("Checking");
    int code = Ok;
    std::string why;
    if (!check()) code = Failed;
    else if (named) code = m_engine->install(args[1], &why) ? int(Ok) : fail(args[1] + ": " + why);
    else if (verb == "install-all") m_engine->installAll();
    else m_engine->installAutomatic();
    // How it went, and signed commands; settings that come now are for the next time.
    int rounds = 3;
    do {
        m_engine->obey();
        m_engine->talk(rounds-- > 0);
    } while (m_engine->hasOrders());
    return code;
}

bool Cli::open(bool starting)
{
    m_engine.reset();
    auto config = CentralSettings::load(m_host, m_folder, starting, &m_error);
    if (!config) return false;
    m_engine.emplace(m_host, std::move(*config), m_folder);
    if (m_engine->open(&m_error)) return true;
    m_engine.reset();
    return false;
}

bool Cli::openAndTalk()
{
    if (!open(true)) return false;
    return !m_engine->talk() || open(true);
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

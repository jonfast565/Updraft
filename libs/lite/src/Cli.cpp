#include "updraft/lite/Cli.h"

#include "updraft/lite/Files.h"

namespace updraft::lite {

namespace {
constexpr const char *kUsage = "Usage: check | status | install PRODUCT | install-all | pause | resume | skip PRODUCT | unskip PRODUCT | "
                                 "later PRODUCT window|2026-12-20T02:00 | channel PRODUCT NAME | rollback PRODUCT | reinstall PRODUCT";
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

const Cli::Verb *Cli::find(const std::vector<std::string> &args)
{
    using Args = std::vector<std::string>;
    static constexpr Verb kVerbs[] = {
        {"check", 1, Order::After, [](Engine &e, const Args &, std::string *) { e.installAutomatic(); return true; }},
        {"install", 2, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.install(a[1], why); }},
        {"install-all", 1, Order::After, [](Engine &e, const Args &, std::string *) { e.installAll(); return true; }},
        {"pause", 1, Order::First, [](Engine &e, const Args &, std::string *why) { return e.pause(true, why); }},
        {"resume", 1, Order::First, [](Engine &e, const Args &, std::string *why) { return e.pause(false, why); }},
        {"skip", 2, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.skip(a[1], why); }},
        {"unskip", 2, Order::First, [](Engine &e, const Args &a, std::string *why) { return e.offerAgain(a[1], why); }},
        {"later", 3, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.later(a[1], a[2], why); }},
        {"channel", 3, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.setChannel(a[1], a[2], why); }},
        {"rollback", 2, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.rollBack(a[1], why); }},
        {"take-over", 2, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.takeOver(a[1], why); }},
        {"reinstall", 2, Order::After, [](Engine &e, const Args &a, std::string *why) { return e.reinstall(a[1], why); }},
    };
    for (const Verb &v : kVerbs)
        if (!args.empty() && args[0] == v.name) return args.size() == v.words ? &v : nullptr;
    return nullptr;
}

int Cli::run(const std::vector<std::string> &args)
{
    m_error.clear();
    m_checked.clear();
    m_engine.reset();
    const bool status = args.size() == 1 && args[0] == "status";
    const Verb *verb = find(args);
    if (!verb && !status) return fail(kUsage, Usage);
    if (!open(args[0] == "take-over")) return Failed;
    if (status) return Ok;
    const std::string about = args.size() > 1 ? args[1] + ": " : std::string();
    std::string why;
    if (verb->order == Order::First && !verb->act(*m_engine, args, &why)) return fail(about + why);
    m_host.working("Checking");
    if (!check()) return Failed;
    if (verb->order == Order::After) return verb->act(*m_engine, args, &why) ? int(Ok) : fail(about + why);
    m_engine->installAutomatic();   // nothing, while paused
    return Ok;
}

bool Cli::answersVersion(const std::vector<std::string> &args, int *code)
{
    if (args.size() != 2 || args[0] != "is-version") return false;
    *code = args[1] == Engine::version().toString() ? int(Ok) : int(Failed);
    return true;
}

bool Cli::open(bool takesOver)
{
    std::string why;
    const Paths paths = m_host.paths();
    const auto bytes = Files::read(m_host, paths.join(m_folder, "config.jsn"), Config::kMaxBytes, &why);
    auto config = bytes ? Config::fromJson(*bytes, paths, &why, m_host.speaksHttps()) : std::nullopt;
    if (!config) { m_error = why; return false; }
    m_engine.emplace(m_host, std::move(*config), m_folder);
    if (takesOver) m_engine->takesOver();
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

#include "updraft/legacy/Cli.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/FileLine.h"
#include "updraft/legacy/JoinByCode.h"
#include "updraft/legacy/OwnFile.h"

namespace updraft::legacy
{

namespace
{

constexpr const char* kUsage =
    "Usage: check | status | install PRODUCT | install-all | pause | resume | skip PRODUCT | unskip PRODUCT | "
    "later PRODUCT window|2026-12-20T02:00 | channel PRODUCT NAME | rollback PRODUCT | reinstall PRODUCT | software | get PACKAGE | remove PACKAGE | ask PACKAGE [NOTE] | "
    "ask-help slow|program|device|network|account|other [NOTE] | stop-files NUMBER | settings FILE SHA256 | join FILE SHA256 | join-code CODE";

}

const char* Cli::explain(int code)
{
    switch (code)
    {
    case Busy:
        return "Updraft is already working. Try again in a while.";
    case NoAccess:
        return "Only an administrator can do that.";
    case Exposed:
        return "Updraft won't run while anyone but administrators can change its folder.";
    default:
        return "";
    }
}

const Cli::Verb* Cli::find(const std::vector<std::string>& args)
{
    using Args = std::vector<std::string>;

    static constexpr Verb kVerbs[] =
    {
        {
            "check",
            1,
            Order::After,
            [](Engine& e, const Args&, std::string*)
            {
                e.installAutomatic();
                return true;
            }
        },
        {
            "install",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.install(a[1], why);
            }
        },
        {
            "install-all",
            1,
            Order::After,
            [](Engine& e, const Args&, std::string*)
            {
                e.installAll();
                return true;
            }
        },
        {
            "pause",
            1,
            Order::First,
            [](Engine& e, const Args&, std::string* why)
            {
                return e.pause(true, why);
            }
        },
        {
            "resume",
            1,
            Order::First,
            [](Engine& e, const Args&, std::string* why)
            {
                return e.pause(false, why);
            }
        },
        {
            "skip",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.skip(a[1], why);
            }
        },
        {
            "unskip",
            2,
            Order::First,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.offerAgain(a[1], why);
            }
        },
        {
            "later",
            3,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.later(a[1], a[2], why);
            }
        },
        {
            "channel",
            3,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.setChannel(a[1], a[2], why);
            }
        },
        {
            "rollback",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.rollBack(a[1], why);
            }
        },
        {
            "take-over",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.takeOver(a[1], why);
            }
        },
        {
            "replace",
            3,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.replaceBy(a[1], a[2], why);
            }
        },
        {
            "software",
            1,
            Order::After,
            [](Engine&, const Args&, std::string*)
            {
                return true;
            }
        },
        {
            "get",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.get(a[1], why);
            }
        },
        {
            "remove",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.remove(a[1], why);
            }
        },
        {
            "ask",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.ask(a[1], {}, why);
            }
        },
        {
            "ask",
            3,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.ask(a[1], a[2], why);
            }
        },
        {
            "ask-help",
            2,
            Order::Alone,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.askForHelp(a[1], {}, why);
            }
        },
        {
            "ask-help",
            3,
            Order::Alone,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.askForHelp(a[1], a[2], why);
            }
        },
        {
            "reinstall",
            2,
            Order::After,
            [](Engine& e, const Args& a, std::string* why)
            {
                return e.reinstall(a[1], why);
            }
        },
    };

    for (const Verb& v : kVerbs)
    {
        if (args.size() == v.words && args[0] == v.name)
        {
            return &v;
        }
    }

    return nullptr;
}

int Cli::run(const std::vector<std::string>& args)
{
    const int code = work(args);

    if (code != Usage && !takesOver(args[0]))
    {
        OwnFile::show(m_host, m_folder);
    }

    return code;
}

// Before anything else is read: a file that is no good is changed like any other. The check that follows works with the
// new one.
int Cli::change(const std::vector<std::string>& args)
{
    const std::string why = (args[0] == "join" ? &OwnFile::join : &OwnFile::apply)(m_host, m_folder, args[1], args[2]);

    if (why.empty())
    {
        return work({ "check" });
    }

    open(false);
    return fail("The settings are as they were: " + why, NotSaved);
}

Waiting Cli::hear()
{
    return m_engine ? m_engine->hear() : Waiting();
}

bool Cli::isDue() const
{
    return m_engine && m_engine->isDue();
}

bool Cli::plans() const
{
    return m_engine && m_engine->plans();
}

void Cli::refresh()
{
    if (!m_engine || !m_engine->isCurrent())
    {
        open(false);
    }
}

int Cli::work(const std::vector<std::string>& args)
{
    m_error.clear();
    m_checked.clear();
    m_engine.reset();
    m_listsSoftware = args.size() == 1 && args[0] == "software";

    const bool status = args.size() == 1 && args[0] == "status";

    if (args.size() == 3 && (args[0] == "settings" || args[0] == "join"))
    {
        return change(args);
    }

    if (args.size() == 2 && args[0] == "join-code")
    {
        const std::string why = JoinByCode::run(m_host, m_folder, args[1]);

        return why.empty() ? work({ "check" }) : fail("This computer could not join: " + why, NotSaved);
    }

    const Verb* verb = find(args);

    if (!verb && !status)
    {
        return fail(kUsage, Usage);
    }

    if (status)
    {
        return open(false) ? Ok : Failed;
    }

    const bool over = takesOver(args[0]);

    if (over ? !open(false, true) : !openAndTalk())
    {
        return Failed;
    }

    const std::string about = args.size() > 1 ? args[1] + ": " : std::string();

    std::string why;
    if (verb->order == Order::First && !verb->act(*m_engine, args, &why))
    {
        return fail(about + why);
    }

    m_host.working("Checking");

    const int code = checkWith(*verb, args, about);

    if (over)
    {
        m_engine->talk(false); // the fleet hears of the new version now, not with the next check
        return code;
    }

    if (code == Ok && (args[0] == "check" || args[0] == "software"))
    {
        m_engine->fetchIcons();
    }

    obeyAndTalk();
    return code;
}

int Cli::checkWith(const Verb& verb, const std::vector<std::string>& args, const std::string& about)
{
    std::string why;

    if (verb.order == Order::Alone)
    {
        const bool done = verb.act(*m_engine, args, &why);

        check(); // only for what the window shows
        return done ? int(Ok) : fail(why);
    }

    if (!check())
    {
        return Failed;
    }

    if (verb.order == Order::After)
    {
        return verb.act(*m_engine, args, &why) ? int(Ok) : fail(about + why);
    }

    m_engine->installAutomatic(); // nothing, while paused
    return Ok;
}

// How it went, and signed commands; settings that come now are for the next time.
void Cli::obeyAndTalk()
{
    int rounds = 3;
    do
    {
        m_engine->obey();
        m_engine->talk(rounds-- > 0);
    } while (m_engine->hasOrders());
}

// As the C library over there takes it apart: a quote in a word has a backslash before it, and so has every backslash
// right before a quote.
std::string Cli::commandLine(const std::vector<std::string>& words)
{
    std::string line;

    for (const std::string& word : words)
    {
        if (!line.empty())
        {
            line += ' ';
        }

        if (!word.empty() && word.find_first_of(" \t\"") == std::string::npos)
        {
            line += word;
            continue;
        }

        line += quoted(word);
    }

    return line;
}

std::string Cli::quoted(const std::string& word)
{
    std::string out = "\"";
    std::size_t slashes = 0;

    for (const char c : word)
    {
        if (c == '"')
        {
            out.append(slashes + 1, '\\');
        }

        slashes = c == '\\' ? slashes + 1 : 0;
        out += c;
    }

    out.append(slashes, '\\');
    return out + '"';
}

bool Cli::stopsFiles(Host& host, const std::string& folder, const std::vector<std::string>& args, int* code)
{
    FileLine::Wished wished;

    if (args.size() != 2 || args[0] != "stop-files" || !base::Text::toUInt64(args[1], &wished.number))
    {
        return false;
    }

    std::string why;

    *code = FileLine::ask(host, folder, wished, &why) ? int(Ok) : int(NoAccess);

    return true;
}

bool Cli::answersVersion(const std::vector<std::string>& args, int* code)
{
    if (args.size() != 2 || args[0] != "is-version")
    {
        return false;
    }

    *code = args[1] == Engine::version().toString() ? int(Ok) : int(Failed);

    return true;
}

bool Cli::open(bool starting, bool takesOver)
{
    m_engine.reset();

    auto config = CentralSettings::load(m_host, m_folder, starting, &m_error);

    if (!config)
    {
        return false;
    }

    m_engine = Engine::make(m_host, std::move(*config), m_folder);

    if (takesOver)
    {
        m_engine->takesOver();
    }

    if (m_engine->open(&m_error))
    {
        return true;
    }

    m_engine.reset();
    return false;
}

bool Cli::openAndTalk()
{
    if (m_error = JoinByCode::finish(m_host, m_folder); !m_error.empty())
    {
        return false;
    }

    if (!open(true))
    {
        return false;
    }

    return !m_engine->talk() || open(true);
}

bool Cli::check()
{
    if (!m_engine->check(&m_error) && !m_engine->nothingYet())
    {
        return false;
    }

    if (m_engine->nothingYet())
    {
        m_error.clear();
    }

    m_checked = m_engine->clock();
    return true;
}

std::string Cli::oneLine(const std::string& s)
{
    std::string out = s;

    for (char& c : out)
    {
        if (static_cast<unsigned char>(c) < 0x20)
        {
            c = ' ';
        }
    }

    return out;
}

std::string Cli::output() const
{
    std::string out = m_error.empty() ? std::string() : oneLine(m_error) + "\n";

    if (!m_engine)
    {
        return out;
    }

    if (m_listsSoftware)
    {
        return out + softwareList();
    }

    for (const ProductStatus& s : m_engine->status())
    {
        out += s.name + "  " + (s.installed.empty() ? "-" : s.installed);

        if (!s.available.empty())
        {
            out += " -> " + s.available;
        }

        out += "  " + oneLine(s.message) + (s.restart && s.message != "Restart to finish" ? " (restart needed)" : "") +
               "\n";
    }

    if (m_engine->nothingYet())
    {
        out += "The fleet has published nothing yet\n";
    }

    return out + "Machine: " + m_engine->machineId() + "\n";
}

std::string Cli::softwareList() const
{
    std::string out;

    for (const SoftwareStatus& s : m_engine->software())
    {
        out += s.id + "  " + (s.installed.empty() ? s.version.empty() ? "-" : s.version : s.installed) + "  " +
               s.state + "  " + oneLine(s.name);

        if (s.state == "unavailable")
        {
            out += ": " + SoftwareOffer::text(s.install);
        }

        if (s.denied && s.install == "approval")
        {
            out += ": an administrator said no";
        }

        out += "\n";
    }

    return out.empty() ? "The catalogue has no software for this computer.\n" : out;
}

} // namespace updraft::legacy

#include "updraft/base/CommandLine.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <iostream>

namespace updraft::base
{

CommandLine::CommandLine(std::string program, std::string description)
    : m_program(std::move(program)),
      m_description(std::move(description))
{}

CommandLine& CommandLine::add(Option o)
{
    m_options.push_back(std::move(o));
    return *this;
}

CommandLine& CommandLine::positionals(std::size_t min, std::size_t max, std::string syntax)
{
    m_minPos = min;
    m_maxPos = std::max(min, max);
    m_syntax = std::move(syntax);
    return *this;
}

CommandLine& CommandLine::sayVersion()
{
    m_saysVersion = true;
    return *this;
}

const CommandLine::Option* CommandLine::find(std::string_view name) const
{
    const auto it = std::find_if(m_options.begin(), m_options.end(),
                                 [&](const Option& o)
                                 {
                                     return o.name == name;
                                 });
    return it == m_options.end() ? nullptr : &*it;
}

const CommandLine::Option* CommandLine::findAlias(std::string_view alias) const
{
    for (const Option& o : m_options)
    {
        if (std::find(o.aliases.begin(), o.aliases.end(), alias) != o.aliases.end())
        {
            return &o;
        }
    }

    return nullptr;
}

bool CommandLine::isSet(std::string_view name) const
{
    return std::any_of(m_given.begin(), m_given.end(),
                       [&](const auto& g)
                       {
                           return g.first == name;
                       });
}

std::string CommandLine::value(std::string_view name) const
{
    for (auto it = m_given.rbegin(); it != m_given.rend(); ++it)
    {
        if (it->first == name)
        {
            return it->second;
        }
    }

    const Option* o = find(name);
    return o ? o->defaultValue : std::string();
}

std::vector<std::string> CommandLine::values(std::string_view name) const
{
    std::vector<std::string> out;

    for (const auto& [k, v] : m_given)
    {
        if (k == name)
        {
            out.push_back(v);
        }
    }

    return out;
}

void CommandLine::set(const std::string& name, const std::vector<std::string>& values)
{
    std::erase_if(m_given,
                  [&](const auto& g)
                  {
                      return g.first == name;
                  });

    for (const std::string& v : values)
    {
        m_given.emplace_back(name, v);
    }
}

bool CommandLine::give(const Option& o, const std::string& shown, std::string value, std::string* err)
{
    if (isSet(o.name) && !o.repeatable)
    {
        *err = shown + " given twice";
        return false;
    }

    m_given.emplace_back(o.name, std::move(value));
    return true;
}

// One "--name[=value]" at args[*i]; a value that is not attached is the next argument.
bool CommandLine::takeLong(std::string_view arg, std::size_t* i, const std::vector<std::string>& args, std::string* err)
{
    const std::size_t eq = arg.find('=');
    const std::string name(arg.substr(2, eq == std::string_view::npos ? std::string_view::npos : eq - 2));
    const Option* o = find(name);

    if (!o)
    {
        *err = "unknown option --" + name;
        return false;
    }

    if (o->valueName.empty())
    {
        if (eq != std::string_view::npos)
        {
            *err = "--" + name + " takes no value";
            return false;
        }

        return give(*o, "--" + name, "1", err);
    }

    if (eq != std::string_view::npos)
    {
        return give(*o, "--" + name, std::string(arg.substr(eq + 1)), err);
    }

    if (*i + 1 >= args.size())
    {
        *err = "--" + name + " needs a value (" + o->valueName + ")";
        return false;
    }

    return give(*o, "--" + name, args[++*i], err);
}

// One "-x", "-x value" or "-xvalue" at args[*i].
bool CommandLine::takeShort(std::string_view arg, std::size_t* i, const std::vector<std::string>& args,
                            std::string* err)
{
    const std::string alias(arg.substr(1, 1)), shown = "-" + alias;
    const Option* o = findAlias(alias);

    if (!o)
    {
        *err = "unknown option " + shown;
        return false;
    }

    if (o->valueName.empty())
    {
        if (arg.size() > 2)
        {
            *err = shown + " takes no value";
            return false;
        }

        return give(*o, shown, "1", err);
    }

    if (arg.size() > 2)
    {
        return give(*o, shown, std::string(arg.substr(2)), err);
    }

    if (*i + 1 >= args.size())
    {
        *err = shown + " needs a value (" + o->valueName + ")";
        return false;
    }

    return give(*o, shown, args[++*i], err);
}

bool CommandLine::parse(const std::vector<std::string>& args, std::string* err)
{
    m_given.clear();
    m_positional.clear();
    m_help = m_version = false;

    bool optionsEnded = false;
    for (std::size_t i = 0; i < args.size(); ++i)
    {
        const std::string_view arg = args[i];

        if (optionsEnded || arg == "-" || arg.empty() || arg[0] != '-')
        {
            m_positional.push_back(args[i]);
            continue;
        }

        if (arg == "--")
        {
            optionsEnded = true;
            continue;
        }

        if (arg == "--help" || arg == "-h")
        {
            m_help = true;
            continue;
        }

        if (m_saysVersion && arg == "--version")
        {
            m_version = true;
            continue;
        }

        if (!(arg[1] == '-' ? takeLong(arg, &i, args, err) : takeShort(arg, &i, args, err)))
        {
            return false;
        }
    }

    if (m_help || m_version)
    {
        return true;
    }

    if (m_positional.size() > m_maxPos && m_maxPos == 0)
    {
        *err = "unexpected argument " + m_positional.front();
        return false;
    }

    if (m_positional.size() < m_minPos || m_positional.size() > m_maxPos)
    {
        *err = "expected " +
               (m_minPos == m_maxPos ? std::to_string(m_minPos)
                                     : std::to_string(m_minPos) + ".." + std::to_string(m_maxPos)) +
               " argument(s), got " + std::to_string(m_positional.size());
        return false;
    }

    return true;
}

bool CommandLine::parse(int argc, const char* const* argv, std::string* err)
{
    return parse(std::vector<std::string>(argv + std::min(argc, 1), argv + std::max(argc, 0)), err);
}

bool CommandLine::answered() const
{
    if (m_help)
    {
        std::cout << helpText();
    }
    else if (m_version)
    {
        std::cout << BuildVersion::line(m_program) << '\n';
    }

    return m_help || m_version;
}

std::string CommandLine::helpText() const
{
    std::string out = "Usage: " + m_program + " [options]" + (m_syntax.empty() ? "" : " " + m_syntax) + "\n" +
                      m_description + "\n\nOptions:\n";
    const auto left = [](const Option& o)
    {
        std::string s;

        for (const std::string& a : o.aliases)
        {
            s += "-" + a + ", ";
        }

        return s + "--" + o.name + (o.valueName.empty() ? "" : " <" + o.valueName + ">");
    };

    std::size_t width = 10;

    for (const Option& o : m_options)
    {
        width = std::max(width, left(o).size());
    }

    out += "  -h, --help" + std::string(width + 4 - 10, ' ') + "Show this help.\n";

    if (m_saysVersion)
    {
        out += "  --version" + std::string(width + 4 - 9, ' ') + "Show the version.\n";
    }

    for (const Option& o : m_options)
    {
        const std::string l = left(o);
        out += "  " + l + std::string(width + 4 - l.size(), ' ') + o.help + "\n";
    }

    return out;
}

bool CommandLine::confirmed(const std::string& question)
{
    std::cout << question << " [y/N] " << std::flush;
    std::string answer;

    if (!std::getline(std::cin, answer))
    {
        return false;
    }

    answer = Text::lower(Text::trimmed(answer));
    return answer == "y" || answer == "yes";
}

} // namespace updraft::base

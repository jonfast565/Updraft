#include "updraft/base/CommandLine.h"

#include <algorithm>

namespace updraft::base {

CommandLine::CommandLine(std::string program, std::string description) : m_program(std::move(program)), m_description(std::move(description)) {}

CommandLine &CommandLine::add(Option o)
{
    m_options.push_back(std::move(o));
    return *this;
}

const CommandLine::Option *CommandLine::find(std::string_view name) const
{
    const auto it = std::find_if(m_options.begin(), m_options.end(), [&](const Option &o) { return o.name == name; });
    return it == m_options.end() ? nullptr : &*it;
}

bool CommandLine::isSet(std::string_view name) const
{
    return std::any_of(m_given.begin(), m_given.end(), [&](const auto &g) { return g.first == name; });
}

std::string CommandLine::value(std::string_view name) const
{
    for (const auto &[k, v] : m_given)
        if (k == name) return v;
    const Option *o = find(name);
    return o ? o->defaultValue : std::string();
}

// One "--name[=value]" at argv[*i]; a value that is not attached is the next argument.
bool CommandLine::take(std::string_view arg, int *i, int argc, const char *const *argv, std::string *err)
{
    const std::size_t eq = arg.find('=');
    const std::string name(arg.substr(2, eq == std::string_view::npos ? std::string_view::npos : eq - 2));
    const Option *o = find(name);
    if (!o) { *err = "unknown option --" + name; return false; }
    if (isSet(name)) { *err = "--" + name + " given twice"; return false; }
    if (o->valueName.empty()) {
        if (eq != std::string_view::npos) { *err = "--" + name + " takes no value"; return false; }
        m_given.emplace_back(name, "1");
        return true;
    }
    if (eq != std::string_view::npos) {
        m_given.emplace_back(name, std::string(arg.substr(eq + 1)));
        return true;
    }
    if (*i + 1 >= argc) { *err = "--" + name + " needs a value (" + o->valueName + ")"; return false; }
    m_given.emplace_back(name, argv[++*i]);
    return true;
}

bool CommandLine::parse(int argc, const char *const *argv, std::string *err)
{
    m_given.clear();
    m_help = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") { m_help = true; continue; }
        if (arg.size() < 3 || arg.substr(0, 2) != "--") { *err = "unexpected argument " + std::string(arg); return false; }
        if (!take(arg, &i, argc, argv, err)) return false;
    }
    return true;
}

std::string CommandLine::helpText() const
{
    std::string out = "Usage: " + m_program + " [options]\n" + m_description + "\n\nOptions:\n  -h, --help";
    std::size_t width = 10;
    for (const Option &o : m_options) width = std::max(width, o.name.size() + (o.valueName.empty() ? 2 : o.valueName.size() + 5));
    out += std::string(width + 4 - 10, ' ') + "Show this help.\n";
    for (const Option &o : m_options) {
        const std::string left = "--" + o.name + (o.valueName.empty() ? "" : " <" + o.valueName + ">");
        out += "  " + left + std::string(width + 4 - left.size(), ' ') + o.help + "\n";
    }
    return out;
}

} // namespace updraft::base

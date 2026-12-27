#include "CodeWriter.h"

#include <algorithm>

namespace conventions {

void CodeWriter::add(const Item &item)
{
    const std::vector<std::string> spaces = joined(item.namespaces);
    if (spaces != m_namespaces) {
        leave(0, 0);
    }
    std::size_t same = 0;
    while (same < std::min(m_conditions.size(), item.conditions.size()) &&
           m_conditions[same] == item.conditions[same]) {
        ++same;
    }
    const bool other = same + 1 == m_conditions.size() && same + 1 == item.conditions.size() &&
                       item.conditions[same] == "!(" + m_conditions[same] + ")";
    if (other && spaces == m_namespaces) {
        m_text += "#else\n";
        m_conditions[same] = item.conditions[same];
    } else {
        leave(same, m_namespaces.size());
    }
    if (m_namespaces.empty() && !spaces.empty()) {
        for (const std::string &space : spaces) {
            const std::string line = space.starts_with("extern") ? space : space.empty() ? "namespace" : "namespace " + space;
            m_text += line + " {\n\n";
        }
        m_namespaces = spaces;
    }
    for (std::size_t i = m_conditions.size(); i < item.conditions.size(); ++i) {
        m_text += opening(item.conditions[i]) + "\n";
        m_conditions.push_back(item.conditions[i]);
    }
    const bool isShort = item.text.find('\n') == std::string::npos && item.kind != ItemKind::Type;
    m_text += item.text + (isShort ? "\n" : "\n\n");
}

std::string CodeWriter::text()
{
    leave(0, 0);
    return std::move(m_text);
}

void CodeWriter::leave(std::size_t conditions, std::size_t namespaces)
{
    for (; m_conditions.size() > conditions; m_conditions.pop_back()) {
        m_text += "#endif\n";
    }
    if (namespaces == 0) {
        for (; !m_namespaces.empty(); m_namespaces.pop_back()) {
            const std::string &name = m_namespaces.back();
            m_text += name.empty() || name.starts_with("extern") ? "\n}\n" : "\n} // namespace " + name + "\n";
        }
    }
}

std::string CodeWriter::opening(const std::string &condition)
{
    const auto simple = [&](const std::string &head, std::size_t tail) {
        const bool fits = condition.starts_with(head) && condition.ends_with(std::string(tail, ')'));
        const std::string name = fits ? condition.substr(head.size(), condition.size() - head.size() - tail) : "";
        return name.find_first_of("()&|! ") == std::string::npos ? name : std::string();
    };
    if (const std::string name = simple("defined(", 1); !name.empty()) {
        return "#ifdef " + name;
    }
    if (const std::string name = simple("!defined(", 1); !name.empty()) {
        return "#ifndef " + name;
    }
    if (const std::string name = simple("!(defined(", 2); !name.empty()) {
        return "#ifndef " + name;
    }
    if (const std::string name = simple("!(!defined(", 2); !name.empty()) {
        return "#ifdef " + name;
    }
    return "#if " + condition;
}

// updraft and agent -> updraft::agent
std::vector<std::string> CodeWriter::joined(const std::vector<std::string> &namespaces)
{
    std::vector<std::string> out;
    for (const std::string &name : namespaces) {
        const bool alone = name.empty() || name.starts_with("extern");
        if (alone || out.empty() || out.back().empty() || out.back().starts_with("extern")) {
            out.push_back(name);
        } else {
            out.back() += "::" + name;
        }
    }
    return out;
}

} // namespace conventions

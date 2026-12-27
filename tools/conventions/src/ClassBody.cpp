#include "ClassBody.h"

#include "TokenReader.h"

#include <stdexcept>

namespace conventions {

ClassBody::ClassBody(std::string text) : m_text(std::move(text))
{
    const std::vector<Token> tokens = TokenReader::read(m_text);
    int depth = 0;
    bool isHead = true;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const Token &token = tokens[i];
        if (isHead && depth == 0 && m_lastAccess.empty() && (token.is("struct") || token.is("class"))) {
            m_isStruct = token.is("struct");
            m_lastAccess = m_isStruct ? "public" : "private";
        }
        if (token.is("{") || token.is("(")) {
            if (depth == 0 && isHead && token.is("{")) {
                m_open = token.end();
                isHead = false;
            }
            ++depth;
        } else if (token.is("}") || token.is(")")) {
            --depth;
            if (depth == 0 && !isHead) {
                m_close = token.begin;
                return;
            }
        }
        const bool access = token.is("public") || token.is("private") || token.is("protected") ||
                            token.is("signals") || token.is("Q_SIGNALS");
        if (access && depth == 1 && !isHead) {
            m_lastAccess = i + 1 < tokens.size() && tokens[i + 1].is(":") ? std::string(token.text) : "slots";
        }
    }
    throw std::runtime_error("no class body in " + m_text.substr(0, 80));
}

std::string ClassBody::with(const std::string &aliases, const std::string &shared, const std::string &helpers) const
{
    const std::string head = m_text.substr(0, m_open);
    const std::string tail = m_text.substr(m_open);
    if (m_isStruct || shared.empty()) {
        return head + "\n" + aliases + shared + helpers + tail;
    }
    const std::size_t first = tail.find_first_not_of(" \n");
    const std::string_view rest = std::string_view(tail).substr(first);
    const bool says = rest.starts_with("public:") || rest.starts_with("private:") || rest.starts_with("}");
    std::string body = "\n" + aliases + (aliases.empty() ? "" : "\n") + "public:\n" + shared;
    if (!helpers.empty() || !says) {
        body += "\nprivate:\n" + helpers;
    }
    return head + body + tail;
}

std::string ClassBody::withPrivate(const std::string &code) const
{
    const std::string label = m_isStruct || m_lastAccess == "private" ? "\n" : "\nprivate:\n";
    return m_text.substr(0, m_close) + label + code + m_text.substr(m_close);
}

} // namespace conventions

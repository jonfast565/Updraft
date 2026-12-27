// +--------------------------------------------------------------------------------------------------+
// | File:        Protocol.h                                                                          |
// | Description: The messages of the Model Context Protocol over HTTP, for a server with tools and   |
// |              nothing else.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/mcp/Outcome.h"
#include "updraft/mcp/Tool.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::mcp
{

// The messages of the Model Context Protocol over HTTP, for a server with tools and nothing else. Each POST holds one
// message and is answered with one JSON object; nothing is remembered between two of them.
//
// Two generations of the protocol share the address. Since 2026-07-28 every request says itself which version it speaks
// and what the client can do (params._meta), and repeats its method and tool in headers, which have to agree. Before
// that a client introduced itself first (initialize): it is answered, without a session, so what follows stands for
// itself here too.
class UPDRAFT_MCP_EXPORT Protocol
{
public:
    static constexpr const char* kNewest = "2026-07-28";
    static const std::vector<std::string>& versions(); // the newest first
    static constexpr int kHeaderMismatch = -32020;
    static constexpr int kUnsupported = -32022;
    static constexpr int kParse = -32700;
    static constexpr int kInvalid = -32600;
    static constexpr int kNoMethod = -32601;
    static constexpr int kParams = -32602;

    struct About
    {
        std::string name;
        std::string version;
        std::string instructions;
    };

    struct Answer
    {
        int status = 200;
        base::Json body;
    }; // body null: none

    using Header = std::function<std::string(const std::string& name)>; // by its lower-case name, "" when absent

    // A tool that is to be called. `answer()` makes the message for what came of it.
    class UPDRAFT_MCP_EXPORT Call
    {
    public:
        std::string tool;
        base::Json arguments = base::Json::Object{};
        Answer answer(const Outcome& o) const;

    private:
        friend class Protocol;
        base::Json m_id;
        bool m_modern = false;
        About m_about;
    };

    // Either an answer to send, or a call to make.
    struct Step
    {
        std::optional<Answer> answer;
        std::optional<Call> call;
    };

    explicit Protocol(About about)
        : m_about(std::move(about))
    {}

    // `tools`: what this client may use. A call names one of them, and its arguments are as the tool describes them.
    Step take(std::string_view body, const Header& header, const std::vector<Tool>& tools) const;

    static constexpr int kPage = 100; // tools in one answer to tools/list

private:
    struct Asked
    {
        base::Json id;
        std::string method;
        base::Json params;
        bool modern = false;
    };

    static base::Json words(const std::vector<std::string>& all);
    static base::Json who(const Protocol::About& a);
    static bool isId(const base::Json& id);

    static Answer error(const base::Json& id, int code, const std::string& why, int status = 400, base::Json data = {});
    static Answer unsupported(const Asked& a, const std::string& version);
    static std::optional<Answer> wrongHeaders(const Asked& a, const Header& header);
    static std::string
    plain(const std::string& header); // a header's value, decoded when it had to be written as base64
    static base::Json result(base::Json body, bool modern, const About& about);
    std::optional<Answer> refuse(const Asked& a, const Header& header) const;
    Answer discover(const Asked& a) const;
    Answer initialize(const Asked& a) const;
    static Answer listed(const Asked& a, const std::vector<Tool>& tools, const About& about);
    Step call(const Asked& a, const std::vector<Tool>& tools) const;

    About m_about;
};

} // namespace updraft::mcp

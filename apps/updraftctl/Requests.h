// +--------------------------------------------------------------------------------------------------+
// | File:        Requests.h                                                                          |
// | Description: Turns an updraftctl sub-command and its arguments into the request to send, from a  |
// |              table.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Request.h"
#include "updraft/base/CommandLine.h"

#include <charconv>
#include <cstdio>
#include <functional>
#include <map>

using namespace updraft;

class Requests
{
    // A whole decimal number, else 0 (as QString::toInt).
    static int toInt(const std::string& s)
    {
        int v = 0;
        const auto result = std::from_chars(s.data(), s.data() + s.size(), v);

        return result.ec == std::errc() && result.ptr == s.data() + s.size() ? v : 0;
    }

public:
    // nullopt: the sub-command or its arguments are wrong.
    static std::optional<Request> of(const std::vector<std::string>& pos, const base::CommandLine& p);

private:
    using Make = std::function<std::optional<Request>(const std::vector<std::string>&, const base::CommandLine&)>;

    static Make plain(const char* method);

    static Make limited(const char* method);

    // PRODUCT [VERSION]
    static Make product(const char* method);

    // JOB (an install job number, as jobs lists it) or the id of the signed command whose work it is
    static Make work(const char* method);

    static std::optional<Request> install(const std::vector<std::string>& pos, const base::CommandLine& p);
    static std::optional<Request> approve(const std::vector<std::string>& pos, const base::CommandLine& line);

    // One number, which is the parameter `name`.
    static Make numbered(const char* method, const char* name);

    static const std::map<std::string, Make>& table();
};

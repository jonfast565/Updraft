// +--------------------------------------------------------------------------------------------------+
// | File:        Endpoint.h                                                                          |
// | Description: One address of the admin API: who may call it, and what its answer is worth to the  |
// |              console and updraftctl.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Access.h"
#include "updraft/accounts/ServerWord.h"

#include <string_view>

namespace updraft::accounts
{

// One address of the admin API: who may call it, and what its answer is worth to the console and updraftctl.
struct Endpoint
{
    // All of it is asked for: one without its worth does not compile.
    constexpr Endpoint(std::string_view m, std::string_view p, Access a, ServerWord::Proof answer, std::string_view g)
        : method(m),
          pattern(p),
          access(a),
          proof(answer),
          guard(g)
    {}

    // "*" in a pattern stands for one path segment
    std::string_view method;
    std::string_view pattern;
    Access access;
    ServerWord::Proof proof;
    std::string_view guard; // who checks the answer; or what keeps a lie in it from being approved by somebody
};

} // namespace updraft::accounts

// +--------------------------------------------------------------------------------------------------+
// | File:        EnvBackend.h                                                                        |
// | Description: Strategy for persistent environment changes (PATH entries / variables).             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpEnv.h"
#include "updraft/uds_runtime/Export.h"

#include <string>

namespace updraft::uds
{

// Strategy for persistent environment changes (PATH entries / variables). One implementation per OS family;
// POSIX snippet files ship in this library, the Windows registry backend arrives with M3 via registerEnvBackend().
class UPDRAFT_UDS_RUNTIME_EXPORT EnvBackend
{
public:
    virtual ~EnvBackend() = default;
    virtual bool changePath(OpEnv& env, const std::string& how /*append|prepend|remove*/, const std::string& scope,
                            const std::string& dir, std::string* err) = 0;
    virtual bool changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name,
                           const std::string& value, std::string* err) = 0;
    static bool validVarName(const std::string& name); // [A-Za-z_][A-Za-z0-9_]*
};

} // namespace updraft::uds

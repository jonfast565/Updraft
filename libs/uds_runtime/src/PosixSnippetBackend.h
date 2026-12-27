// +--------------------------------------------------------------------------------------------------+
// | File:        PosixSnippetBackend.h                                                               |
// | Description: Strategy implementation for macOS and Linux (managed snippet files, see the file    |
// |              comment).                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/EnvBackend.h"

namespace updraft::uds
{

// Strategy implementation for macOS and Linux (managed snippet files, see the file comment).
class PosixSnippetBackend : public EnvBackend
{
public:
    bool changePath(OpEnv& env, const std::string& how, const std::string& scope, const std::string& dirIn,
                    std::string* err) override;

    bool changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name, const std::string& value,
                   std::string* err) override;
};

} // namespace updraft::uds

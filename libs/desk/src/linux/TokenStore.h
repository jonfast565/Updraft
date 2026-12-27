// +--------------------------------------------------------------------------------------------------+
// | File:        TokenStore.h                                                                        |
// | Description: The single-use tokens that let the portal skip its dialog when the person agreed to |
// |              that there: one for seeing, one for controlling, in a file only this user can read. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/desk/Display.h"

#include <string>

namespace updraft::desk
{

// The single-use tokens that let the portal skip its dialog when the person agreed to that there: one for seeing, one
// for controlling, in a file only this user can read.
class TokenStore
{
public:
    explicit TokenStore(std::string file)
        : m_file(std::move(file))
    {}

    std::string load(Scope scope) const;
    void save(Scope scope, const std::string& token) const; // "" forgets it

private:
    base::Json all() const;
    std::string m_file;
};

} // namespace updraft::desk

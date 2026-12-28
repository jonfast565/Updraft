// +--------------------------------------------------------------------------------------------------+
// | File:        KeyRef.h                                                                            |
// | Description: Which key to approve with, without the key itself: none yet, the saved one, or a    |
// |              file someone picked.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/Export.h"

#include <string>

namespace updraft::keys
{

// Which key to approve with, without the key itself: none yet, the saved one, or a file someone picked.
class UPDRAFT_KEYS_EXPORT KeyRef
{
public:
    KeyRef() = default;

    static KeyRef saved()
    {
        KeyRef key;
        key.m_kind = Kind::Saved;

        return key;
    }

    static KeyRef file(std::string path)
    {
        KeyRef key;
        key.m_kind = path.empty() ? Kind::None : Kind::File;
        key.m_path = std::move(path);

        return key;
    }

    bool none() const { return m_kind == Kind::None; }

    bool isSaved() const { return m_kind == Kind::Saved; }

    const std::string& path() const { return m_path; } // "" unless it is a file

private:
    enum class Kind
    {
        None,
        Saved,
        File
    };
    Kind m_kind = Kind::None;
    std::string m_path;
};

} // namespace updraft::keys

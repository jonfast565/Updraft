// +--------------------------------------------------------------------------------------------------+
// | File:        FormFields.h                                                                        |
// | Description: The fields of a form, as a browser sends one and as OAuth writes its requests       |
// |              (application/x-www-form-urlencoded): in a body or behind a '?'.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// The fields of a form, as a browser sends one and as OAuth writes its requests (application/x-www-form-urlencoded): in
// a body or behind a '?'. Read strictly, all or nothing: '+' is a space, an escape has two hex digits, a name comes
// once, and text is UTF-8 without control characters.
class UPDRAFT_BASE_EXPORT FormFields
{
public:
    static constexpr std::size_t kMost = 64;
    static std::optional<FormFields> parse(std::string_view raw, std::string* why);
    std::string value(const std::string& name) const; // "" when absent

    bool has(const std::string& name) const { return m_fields.contains(name); }

    std::size_t size() const { return m_fields.size(); }

private:
    static bool decode(std::string_view raw, std::string* out);
    std::map<std::string, std::string> m_fields;
};

} // namespace updraft::base

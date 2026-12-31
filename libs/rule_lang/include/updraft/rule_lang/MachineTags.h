// +--------------------------------------------------------------------------------------------------+
// | File:        MachineTags.h                                                                       |
// | Description: What operators write about a machine on the server: tags and a note.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// What operators write about a machine on the server: tags and a note. They are the server's word, not the machine's
// and not signed, so a signed command never targets a tag: it names the machines that had it when it was signed.
class UPDRAFT_RULE_LANG_EXPORT MachineTags
{
public:
    static constexpr std::size_t kMaxTags = 20;
    static constexpr std::size_t kMaxTagChars = 40;
    static constexpr std::size_t kMaxNoteChars = 500;
    static constexpr std::string_view kFactPrefix = "tag.";
    static constexpr std::string_view kFactSuffix = ".set";
    static constexpr const char* kTagRule = "a tag is at most 40 lower-case letters, digits, '.', '_' or '-'";

    static bool valid(std::string_view tag);
    static bool validNote(std::string_view note);    // lines of plain text
    static std::string tidy(std::string_view typed); // "My Lab" -> "my-lab": still to be checked
    static std::string fact(std::string_view tag);   // "lab" -> "tag.lab.set"

    static bool isFact(std::string_view key) { return key.starts_with(kFactPrefix); }

    // A list of valid tags, each once; false (and why) for anything else. Null is an empty list.
    static bool read(const base::Json& list, std::vector<std::string>* out, std::string* why);
    static std::string condition(const std::vector<std::string>& anyOf); // in the rule language
};

} // namespace updraft::fleet

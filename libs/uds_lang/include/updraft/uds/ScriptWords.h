// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptWords.h                                                                       |
// | Description: The language's own words apart from its commands (OpTable).                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// The language's own words apart from its commands (OpTable). The compiler and the editor read the same lists.
class UPDRAFT_UDS_LANG_EXPORT ScriptWords
{
public:
    static const std::vector<std::string>& builtinVariables(); // upper case, without the registers $0..$9, $R0..$R9
    static const std::vector<std::string>& readOnlyVariables();
    static const std::vector<std::string>& callbacks();
    static const std::vector<std::string>& pageTypes();
    static const std::vector<std::string>& fieldKinds();

    // As they are usually written, for editors.
    static const std::vector<std::string>& directives();             // outside sections and functions
    static const std::vector<std::string>& blockWords();             // inside them, besides the commands
    static const std::vector<std::string>& flowWords();              // ${If} ...
    static const std::vector<std::string>& predicates();             // ${IsWindows} ...
    static const std::vector<std::string>& preprocessor();           // with the '!'
    static std::vector<std::string> flags(std::string_view command); // of a command or directive, with the '/'
    static const std::vector<std::string>& firstArgument(std::string_view command); // when it is one of a few words
};

} // namespace updraft::uds

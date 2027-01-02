// +--------------------------------------------------------------------------------------------------+
// | File:        SettingCheck.h                                                                      |
// | Description: What the agent will not take, although it is of the right type: a relative path, an |
// |              address with a password in it.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingsFor.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::settings
{

// What the agent will not take, although it is of the right type: a relative path, an address with a password in it. ""
// = good.
class UPDRAFT_SETTINGS_EXPORT SettingCheck
{
public:
    static std::string value(const std::string& path, const base::Json& v, SettingsFor whom = SettingsFor::Agents);
    static std::string text(const std::string& path, const std::string& one,
                            SettingsFor whom = SettingsFor::Agents);       // one text, or one of several
    static std::vector<std::string> known(const SettingsSchema::Entry& e); // the words a list may have, or usually has
    static std::vector<std::string> choices(const SettingsSchema::Entry& e, SettingsFor whom); // of a Choice
    static std::string hint(const std::string& path, SettingsFor whom = SettingsFor::Agents);

    // The rules behind the texts of more than one setting.
    static bool absolute(const std::string& path); // on any system: the machine may be another one
    static std::string path(const std::string& p);
    static std::string folder(const std::string& p); // as its system writes it, a classic Mac and RISC OS too
    static std::string folderOrNone(const std::string& p);
    static std::string pattern(const std::string& p);
    static std::string time(const std::string& t);
    static std::string moment(const std::string& t);
    static std::string address(const std::string& t); // one IP address of a machine
    static std::string ipv4(const std::string& t);
    static std::string peer(const std::string& t);
    static std::string repo(const std::string& t);
    static std::string source(const std::string& t);
    static std::string host(const std::string& t);
    static std::string segment(const std::string& t); // a name that can be part of an update server's address
    // Letters, digits and `more`, at most `most` of them; `first`: what of `more` may also begin it.
    static bool word(std::string_view text, std::string_view more, std::size_t most, std::string_view first);
    static std::string sentence(std::string why); // "Bad time." of a parser's "bad time"

private:
    static bool letter(char c);
    static bool drive(std::string_view p);
    static bool share(std::string_view p);
    static std::string program(const std::string& t);
    static std::string service(const std::string& t);
    static std::string api(const std::string& t);
    static std::string interfaceName(const std::string& t);
};

} // namespace updraft::settings

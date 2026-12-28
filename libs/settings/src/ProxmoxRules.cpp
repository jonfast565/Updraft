#include "ProxmoxRules.h"

namespace updraft::settings
{

std::string ProxmoxRules::token(const std::string& t)
{
    const std::size_t at = t.find('@');
    const std::size_t bang = t.find('!');
    const std::size_t equals = t.find('=');
    const bool order = at != std::string::npos && bang != std::string::npos && equals != std::string::npos &&
                       at < bang && bang < equals;
    const bool good = order && Rules::word(t.substr(0, at), "-_.+", 64, "-_.+") &&
                      Rules::word(t.substr(at + 1, bang - at - 1), "-_.", 32, "-_.") &&
                      Rules::word(t.substr(bang + 1, equals - bang - 1), "-_.", 64, "-_.") &&
                      Rules::word(t.substr(equals + 1), "-", 128, "-");

    return good ? "" : "As user@realm!name=secret.";
}

} // namespace updraft::settings

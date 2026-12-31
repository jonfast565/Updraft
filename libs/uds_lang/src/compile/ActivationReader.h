// +--------------------------------------------------------------------------------------------------+
// | File:        ActivationReader.h                                                                  |
// | Description: `Activation`: the license server a package asks before it installs.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LineReader.h"
#include "updraft/uds/ActivationIR.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// `Activation`: the license server a package asks before it installs.
class ActivationReader : public LineReader
{
public:
    explicit ActivationReader(ScriptUnit& unit)
        : LineReader(unit)
    {}

    // Activation "url" /page id /key VAR [/out "A|B"] [/timeout s] [/offline allow|deny] [/deactivate auto|URL]
    // URLs are read with base::Url (ASCII, RFC 3986) and written back in its form.
    void read(const Line& l, const Words& t);
    void finish(); // its page and its field exist by then

private:
    enum class FlagResult
    {
        Ok,
        Bad,
        Unknown
    }; // Bad: reported here; Unknown: reported by the caller

    bool activationFlags(const Line& l, const Words& t, ActivationIR* a, std::vector<std::string>* pos);
    FlagResult activationFlag(const Line& l, const std::string& fl, const Word& v, ActivationIR* a);
    static bool allowedUrl(const std::string& text);
    // ".../v1/activate" -> ".../v1/deactivate", query and fragment kept
    bool deactivateAuto(const Line& l, const std::string& activateUrl, ActivationIR* a);

    int m_file = 0;
    int m_line = 0;
};

} // namespace updraft::uds

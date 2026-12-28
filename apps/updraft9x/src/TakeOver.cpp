#include "TakeOver.h"

#include "NtFeatures.h"
#include "Win9xHost.h"

namespace updraft::win9x
{

std::string TakeOver::folder()
{
    const std::string here = Win9xHost::programFolder();
    const std::size_t cut = here.rfind('\\');

    return cut != std::string::npos && lstrcmpiA(here.c_str() + cut + 1, "next") == 0 ? here.substr(0, cut)
                                                                                      : std::string();
}

} // namespace updraft::win9x

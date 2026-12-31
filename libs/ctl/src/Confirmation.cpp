#include "Confirmation.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Vms.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>

bool Confirmation::given(const updraft::fleet::Vms& vms, const std::vector<std::string>& confirmed)
{
    for (const auto& e : vms.vms)
    {
        if (!updraft::fleet::Vms::needsConfirmation(e.op) ||
            std::ranges::find(confirmed, e.snapshot) != confirmed.end())
        {
            continue;
        }

        std::cerr << updraft::fleet::Vms::warning(e) << "\nType the snapshot's name (" << e.snapshot
                  << ") to go on: " << std::flush;

        std::string answer;
        if (std::getline(std::cin, answer) && updraft::base::Text::trimmed(answer) == e.snapshot)
        {
            continue;
        }

        std::cerr << "\nnot confirmed: nothing was approved or sent (--confirm " << e.snapshot
                  << " answers this in a script)\n";
        return false;
    }

    return true;
}

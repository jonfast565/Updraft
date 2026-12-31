// Signed vm commands on a real hypervisor, through the runner that the agent uses: create, start, picture, suspend,
// snapshot, copy, stop, delete, and what it has to refuse. It makes VMs in a folder of its own and removes them again,
// so it is opt-in: UPDRAFT_VM_TRIAL=qemu, virtualbox or fusion. QEMU wants a short TMPDIR for its control socket.
#include "support/Test.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/fleet/Vms.h"
#include "VmTrial.h"

#include <cstdlib>
#include <string>
#include <vector>

using namespace updraft;
using fleet::VmEntry;
using Op = VmEntry::Op;
using Said = std::vector<std::string>;

class TstVmTrial
{
public:
    void aWholeLife()
    {
        const char* hypervisor = std::getenv("UPDRAFT_VM_TRIAL");

        if (!hypervisor)
        {
            UPDRAFT_SKIP("set UPDRAFT_VM_TRIAL=qemu, virtualbox or fusion where that is installed");
        }

        VmTrial trial(hypervisor);
        const std::string one = trial.name("one");
        const std::string two = trial.name("two");
        const std::string three = trial.name("three");

        // nothing that isn't ours, and nothing the owner didn't name
        UPDRAFT_COMPARE(trial.refusal(trial.entry(Op::Delete, one)), std::string("not-ours"));

        VmEntry elsewhere = trial.create(one, 1);
        elsewhere.network = "other";

        UPDRAFT_COMPARE(trial.refusal(elsewhere), std::string("network"));

        // stopped, with a picture only once it runs
        VmEntry first = trial.create(one, 1);
        first.start = false;

        trial.does({ first });
        REQUIRE((trial.power(one) == vm_hosts::VmPower::Stopped));
        UPDRAFT_COMPARE(trial.refusal(trial.create(one, 2)), std::string("exists"));

        trial.does({ trial.entry(Op::Start, one) });
        REQUIRE((trial.power(one) == vm_hosts::VmPower::Running));
        UPDRAFT_COMPARE(trial.pictureType(one).empty(), false);

        if (trial.suspends())
        {
            trial.does({ trial.entry(Op::Suspend, one) });
            REQUIRE((trial.power(one) == vm_hosts::VmPower::Suspended));
            trial.does({ trial.entry(Op::Resume, one) });
            REQUIRE((trial.power(one) == vm_hosts::VmPower::Running));
        }

        // a running one is not copied, and what comes after it in the command isn't done
        const Said refused = trial.run({ trial.copy(two, one, 2), trial.entry(Op::Stop, one) });

        REQUIRE(refused[0] != "applied");
        REQUIRE((trial.power(one) == vm_hosts::VmPower::Running));
        UPDRAFT_COMPARE(trial.owned(), std::size_t(1));

        trial.does({ trial.entry(Op::Stop, one), trial.copy(two, one, 2) });
        REQUIRE((trial.power(one) == vm_hosts::VmPower::Stopped));
        REQUIRE((trial.power(two) == vm_hosts::VmPower::Running));

        // from an image, by an agent that was started anew
        trial.restart();
        UPDRAFT_COMPARE(trial.owned(), std::size_t(2));

        VmEntry last = trial.create(three, 3);
        last.image = "small";

        trial.does({ last });
        REQUIRE((trial.power(three) == vm_hosts::VmPower::Running));

        if (trial.snapshots())
        {
            VmEntry shot = trial.entry(Op::Snapshot, one);
            shot.snapshot = "before";

            trial.does({ shot });
            shot.op = Op::Revert;
            trial.does({ shot });
            shot.op = Op::DeleteSnapshot;
            trial.does({ shot });
        }

        trial.does({ trial.entry(Op::Delete, one), trial.entry(Op::Delete, two), trial.entry(Op::Delete, three) });
        UPDRAFT_COMPARE(trial.owned(), std::size_t(0));
        UPDRAFT_COMPARE(trial.left(), std::string());
    }
};

UPDRAFT_CASE(TstVmTrial, aWholeLife)

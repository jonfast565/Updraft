#include "CollectPush.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/keys/ApprovalKey.h"

#include <ostream>
#include <string>

bool CollectPush::read()
{
    m_collect = { m_p.values("entry"), m_p.values("vm") };

    if (m_p.values("entry").empty() && m_p.values("vm").empty())
    {
        return wrong(
            "collect needs --entry NAME (a name in the machine's collect.entries) or --vm NAME (a picture of its screen)");
    }

    return true;
}

updraft::fleet::BuiltCommand CollectPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildCollect(m_collect, frame.target, frame.now, frame.last, frame.minutes);
}

void CollectPush::sayNext(const std::string& id, const Frame& frame, std::ostream& say) const
{
    say << "then save them: updraftctl fleet files --server " << shownServer() << " --command " << id << " --machine "
        << oneMachine(frame.target) << (updraft::keys::ApprovalKey::available({}) ? "" : " --key FILE")
        << " --out FILE.tar\n";
}

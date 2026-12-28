#include "FleetFolder.h"

#include "support/TestFleet.h"

using namespace updraft;

FleetFolder::FleetFolder(const test::TestFleet& f)
{
    std::string err;

    REQUIRE(base::Fs::makeDirs(m_dir.filePath("updates")));

    for (const auto& [name, text] :
    {
        std::pair<std::string, std::string>{ "root.pem", f.root.front().pem() },
        { "updates/trust.json", f.json() },
        { "updates/trust.json.sig", f.sig() }
    })
    {
        REQUIRE(base::Fs::writeFileAtomic(m_dir.filePath(name), text));
    }

    REQUIRE_MESSAGE(m_trust.start({ m_dir.filePath("root.pem"), m_dir.filePath("updates/trust.json") }, &err), err);
}

#include "TrustFolder.h"

#include "support/ThisComputer.h"
#include "updraft/base/Fs.h"
#include "updraft/publish/PolicyEditor.h"

#include <QClipboard>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

TrustFolder::TrustFolder(int alexHasDays)
{
    fleet.lasts = kAge + std::chrono::hours(24) * alexHasDays;
    fleet.enter("alex", Account::Kind::Person, rights, "Alex from IT", alex);
    fleet.lasts = std::chrono::hours(24) * 90;
    fleet.start += kAge;
    fleet.person("olga", { "command:run-script" });
    REQUIRE(base::Fs::makeDirs(updates()));

    for (const auto& [name, text] :
         { std::pair<std::string, std::string>{ "trust.json", fleet.json() }, { "trust.json.sig", fleet.sig() } })
    {
        REQUIRE(base::Fs::writeFileAtomic(updates() + "/" + name, text));
    }

    REQUIRE(base::Fs::writeFileAtomic(at("root.pem"), fleet.root.front().pem()));
    REQUIRE(base::Fs::writeFileAtomic(at("root.key"), base::Crypto::toBase64(fleet.rootPair.secretKey)));
    REQUIRE(
        base::Fs::writeFileAtomic(at("other.key"), base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey)));
    test::ThisComputer::know(fleet);
}

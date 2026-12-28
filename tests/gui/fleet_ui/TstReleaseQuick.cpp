// A release made on the console's Packager page goes to the fleet server the console is signed in to.
#include "ReleaseQuickBench.h"

using namespace updraft;

class TstReleaseQuick
{
public:
    void aReleaseGoesToTheServer()
    {
        ReleaseQuickBench bench;

        bench.go();
        bench.open();
        REQUIRE((bench.output->consoles() && bench.output->onServer() && !bench.output->server().isEmpty()));
        bench.publish();
        REQUIRE_MESSAGE(bench.packager->message().endsWith("is approved and on the fleet server."),
                        qPrintable(bench.packager->message()));
        REQUIRE(!bench.packager->canShow()); // nothing of it is on this computer
        REQUIRE(base::Fs::readFile(bench.path("updates/releases/tidy/v1.0.0/manifest.json"), 1 << 20));
    }

    void whoMayNotPublishIsTold()
    {
        ReleaseQuickBench bench;

        REQUIRE(bench.packager->output()->consoles());
        bench.open();
        REQUIRE(bench.packager->whyNot().contains("Sign in"));
        bench.go("vera");
        UPDRAFT_TRY(!bench.packager->whyNot().isEmpty() && !bench.packager->whyNot().contains("Sign in"), 5000);
        bench.packager->make();
        REQUIRE((!bench.packager->busy() && bench.packager->question().isEmpty()));
    }
};

UPDRAFT_CASE(TstReleaseQuick, aReleaseGoesToTheServer)
UPDRAFT_CASE(TstReleaseQuick, whoMayNotPublishIsTold)

// A release made on the console's Packager page goes to the fleet server the console is signed in to.
#include "ReleaseQuickBench.h"

using namespace updraft;

class TstReleaseQuick
{
public:
    void aReleaseGoesToTheServer()
    {
        ReleaseQuickBench b;
        b.go();
        b.open();
        REQUIRE((b.output->consoles() && b.output->onServer() && !b.output->server().isEmpty()));
        b.publish();
        REQUIRE_MESSAGE(b.packager->message().endsWith("is approved and on the fleet server."),
                        qPrintable(b.packager->message()));
        REQUIRE(!b.packager->canShow()); // nothing of it is on this computer
        REQUIRE(base::Fs::readFile(b.path("updates/releases/tidy/v1.0.0/manifest.json"), 1 << 20));
    }

    void whoMayNotPublishIsTold()
    {
        ReleaseQuickBench b;
        REQUIRE(b.packager->output()->consoles());
        b.open();
        REQUIRE(b.packager->whyNot().contains("Sign in"));
        b.go("vera");
        UPDRAFT_TRY(!b.packager->whyNot().isEmpty() && !b.packager->whyNot().contains("Sign in"), 5000);
        b.packager->make();
        REQUIRE((!b.packager->busy() && b.packager->question().isEmpty()));
    }
};

UPDRAFT_CASE(TstReleaseQuick, aReleaseGoesToTheServer)
UPDRAFT_CASE(TstReleaseQuick, whoMayNotPublishIsTold)

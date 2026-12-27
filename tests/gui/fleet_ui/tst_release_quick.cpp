// A release made on the console's Packager page goes to the fleet server the console is signed in to.
#include "CatalogueWorld.h"

#include <QSignalSpy>

using namespace updraft;
using namespace updraft::fleet_ui;
using packager_ui::OutputModel;
using packager_ui::PackagerDesk;
using test::World;

namespace
{

struct Bench : World
{
    PackagerDesk* packager = desk()->packager();
    OutputModel* output = packager->output();

    void open() const
    {
        const std::string script = path("tidy 1.0.sh");
        REQUIRE(base::Fs::writeFileAtomic(script, "#!/bin/sh\nexit 0\n"));
        QSignalSpy looked(packager, &PackagerDesk::looked);
        packager->open(QString::fromStdString(script));
        REQUIRE(looked.wait(20000));
        output->setRelease(true);
        output->setPlace(OutputModel::FleetServer);
    }

    void publish() const
    {
        REQUIRE_MESSAGE(packager->whyNot().isEmpty(), qPrintable(packager->whyNot()));
        QSignalSpy finished(packager, &PackagerDesk::finished);
        packager->make();
        REQUIRE((!packager->busy() && packager->questionVerb() == "Publish"));
        packager->answer(true);
        REQUIRE(finished.wait(60000));
    }
};

} // namespace

class TstReleaseQuick
{
public:
    void aReleaseGoesToTheServer()
    {
        Bench b;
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
        Bench b;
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

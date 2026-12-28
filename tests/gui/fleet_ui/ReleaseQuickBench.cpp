#include "ReleaseQuickBench.h"

#include <QSignalSpy>

using namespace updraft;

void ReleaseQuickBench::open() const
{
    const std::string script = path("tidy 1.0.sh");

    REQUIRE(base::Fs::writeFileAtomic(script, "#!/bin/sh\nexit 0\n"));

    QSignalSpy looked(packager, &packager_ui::PackagerDesk::looked);

    packager->open(QString::fromStdString(script));
    REQUIRE(looked.wait(20000));
    output->setRelease(true);
    output->setPlace(packager_ui::OutputModel::FleetServer);
}

void ReleaseQuickBench::publish() const
{
    REQUIRE_MESSAGE(packager->whyNot().isEmpty(), qPrintable(packager->whyNot()));

    QSignalSpy finished(packager, &packager_ui::PackagerDesk::finished);

    packager->make();
    REQUIRE((!packager->busy() && packager->questionVerb() == "Publish"));
    packager->answer(true);
    REQUIRE(finished.wait(60000));
}

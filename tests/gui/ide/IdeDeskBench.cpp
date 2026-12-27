#include "IdeDeskBench.h"

#include "../support/QtTestUtil.h"
#include "support/Test.h"
#include "updraft/ide_ui/FileAsk.h"

#include <QFileInfo>
#include <QByteArray>
#include <QtQml/qqmlregistration.h>

using namespace updraft;

IdeDeskBench::IdeDeskBench(const char* script)
{
    const auto ask = [this](ide_ui::FileAsk::For, const QString&, const QString&)
    {
        ++dialogs;
        return chosen;
    };

    d.setAsk(ask);
    REQUIRE(test::writeFile(path(), QByteArray(script)));
    UPDRAFT_COMPARE(d.load(path()), QString());
    UPDRAFT_COMPARE(d.name(), QString("form.uds"));
}

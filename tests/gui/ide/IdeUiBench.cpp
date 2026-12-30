#include "IdeUiBench.h"

#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "support/Test.h"
#include "updraft/setup_ui/SetupWindow.h"

#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPoint>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;

IdeUiBench::IdeUiBench(const char* script)
{
    const auto ask = [this](ide_ui::FileAsk::For, const QString&, const QString&)
    {
        return chosen;
    };

    ide.tabs()->setAsk(ask);
    REQUIRE(test::writeFile(dir.filePath("form.uds"), QByteArray(script)));
    ide.tabs()->open(dir.filePath("form.uds"));
    ide.show();
    UPDRAFT_TRY(w->isActive(), 5000);

    if (QGuiApplication::platformName() == "offscreen")
    {
        QCursor::setPos(w->mapToGlobal(QPoint(500, 300)));
    }

    QTest::mouseMove(w, { 500, 300 }); // off the first tab, whose tip would be in the pictures
}

void IdeUiBench::snap(const char* name, bool small) const
{
    test::QuickLook::snapBoth(w, QLatin1String(name));

    if (!small)
    {
        return;
    }

    const QSize was = w->size();

    UPDRAFT_COMPARE(test::QuickLook::version(w), "Updraft " + quick_style::Theme::version());
    w->resize(w->minimumSize());
    test::Wait::wait(80);
    UPDRAFT_COMPARE(test::QuickLook::version(w), quick_style::Theme::version());
    test::QuickLook::snapBoth(w, QLatin1String(name) + QStringLiteral("-small"));
    w->resize(was);
    test::Wait::wait(80);
}

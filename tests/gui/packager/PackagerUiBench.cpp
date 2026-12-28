#include "PackagerUiBench.h"

#include "../support/QuickLook.h"

#include <QDropEvent>
#include <QFileOpenEvent>
#include <QMimeData>

using namespace updraft;

void PackagerUiBench::write(const QString& text) const
{
    QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(w, Qt::Key_Backspace);

    for (const QChar c : text)
    {
        QTest::keyClick(w, c.toLatin1());
    }

    test::QuickLook::settle();
}

void PackagerUiBench::tabTo(const QString& name) const
{
    for (int i = 0; i < 40 && focused() != name; ++i)
    {
        key(Qt::Key_Tab);
    }

    UPDRAFT_COMPARE(focused(), name);

    const QQuickItem* at = w->activeFocusItem(); // and it is in sight

    const auto inSight = [this, at]
    {
        const QRectF where = at->mapRectToScene(QRectF(0, 0, at->width(), at->height()));

        return where.top() >= 0 && where.bottom() <= w->height();
    };

    REQUIRE_MESSAGE(test::Wait::waitFor(inSight, 5000), qPrintable(name)); // the form may still be scrolling
}

void PackagerUiBench::look(const QString& name) const
{
    UPDRAFT_COMPARE(test::QuickLook::unnamed(w), QString());
    test::QuickLook::snapBoth(w, name);

    if (qEnvironmentVariableIsEmpty("UPDRAFT_SCREENSHOTS"))
    {
        return;
    }

    const QSize was = w->size();

    w->resize(w->minimumSize());
    test::Wait::wait(100);
    test::QuickLook::snapBoth(w, name + "-small");
    w->resize(was);
    test::Wait::wait(100);
}

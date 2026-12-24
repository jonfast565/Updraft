#include "updraft/quick_style/Graphics.h"

#include <QCoreApplication>
#include <QProcess>
#include <QQuickWindow>

namespace updraft::quick_style {

namespace {
constexpr char kBackend[] = "QT_QUICK_BACKEND";
bool failed = false;
QString program;   // kept from while the application was there
}

Graphics::Graphics(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) m_arguments << QString::fromLocal8Bit(argv[i]);
}

Graphics::~Graphics()
{
    if (!failed) return;
    qputenv(kBackend, "software");   // inherited by the new process, and so it does not try a third time
    QProcess::startDetached(program, m_arguments);
}

bool Graphics::software() { return qgetenv(kBackend) == "software"; }

void Graphics::watch(QQuickWindow *window)
{
    QObject::connect(window, &QQuickWindow::sceneGraphError, window, [](QQuickWindow::SceneGraphError, const QString &why) {
        qWarning("graphics: %s", qPrintable(why));
        if (failed || software()) return;
        failed = true;
        program = QCoreApplication::applicationFilePath();
        QCoreApplication::quit();
    }, Qt::QueuedConnection);
}

} // namespace updraft::quick_style

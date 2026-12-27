#include "updraft/quick_style/Graphics.h"

#include <QCoreApplication>
#include <QProcess>
#include <QQuickWindow>

#include <algorithm>

namespace updraft::quick_style
{

namespace
{

constexpr char kBackend[] = "QT_QUICK_BACKEND";
bool failed = false;
QString program; // kept from while the application was there

}

Graphics::Graphics(int argc, char** argv, const QStringList& again)
    : m_arguments(again)
{
#ifdef Q_OS_HAIKU
    // OpenGL is drawn by the processor there as well, by a driver that crashes now and then in a thread of its own.
    if (!qEnvironmentVariableIsSet(kBackend))
    {
        qputenv(kBackend, "software");
    }
#endif

#ifdef Q_OS_LINUX
    // What only prints a line needs no screen, and over SSH there is none.
    const bool prints = std::any_of(argv + 1, argv + argc,
                                    [](const char* a)
                                    {
                                        return !qstrcmp(a, "--version") || !qstrcmp(a, "--help");
                                    });
    if (prints && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
    {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
#endif

    for (int i = 1; i < argc; ++i)
    {
        if (const QString a = QString::fromLocal8Bit(argv[i]); !again.contains(a))
        {
            m_arguments << a;
        }
    }
}

Graphics::~Graphics()
{
    if (!failed)
    {
        return;
    }

    qputenv(kBackend, "software"); // inherited by the new process, and so it does not try a third time
    QProcess::startDetached(program, m_arguments);
}

bool Graphics::software()
{
    return qgetenv(kBackend) == "software";
}

void Graphics::watch(QQuickWindow* window)
{
    QObject::connect(
        window, &QQuickWindow::sceneGraphError, window,
        [](QQuickWindow::SceneGraphError, const QString& why)
        {
            qWarning("graphics: %s", qPrintable(why));

            if (failed || software())
            {
                return;
            }

            failed = true;
            program = QCoreApplication::applicationFilePath();
            QCoreApplication::quit();
        },
        Qt::QueuedConnection);
}

} // namespace updraft::quick_style

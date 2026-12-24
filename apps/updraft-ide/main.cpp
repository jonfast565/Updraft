// updraft-ide: writes installer scripts and designs their pages.
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QMessageBox>
#include <QSettings>

using updraft::ide_ui::IdeWindow;

// Scripts opened from outside: on the command line, or with the app's icon (macOS).
class Opener : public QObject {
public:
    explicit Opener(IdeWindow *window) : m_window(window) {}
    void open(const QString &file) const
    {
        if (!m_window->mayReplace()) return;
        if (const QString why = m_window->openFile(QFileInfo(file).absoluteFilePath()); !why.isEmpty()) QMessageBox::warning(m_window, QStringLiteral("Open"), why);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *e) override
    {
        if (e->type() != QEvent::FileOpen) return QObject::eventFilter(watched, e);
        open(static_cast<QFileOpenEvent *>(e)->file());
        return true;
    }

private:
    IdeWindow *m_window;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft IDE");
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(updraft::ui_style::ideIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addPositionalArgument("script", "Script to open", "[script.uds]");
    p.process(app);

    QSettings settings;
    IdeWindow window(&settings);
    Opener opener(&window);
    app.installEventFilter(&opener);
    window.show();
    if (const QStringList files = p.positionalArguments(); !files.isEmpty()) opener.open(files.first());
    return app.exec();
}

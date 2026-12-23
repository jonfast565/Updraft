#include "PackagerWindow.h"

#include "updraft/ui_style/Theme.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QMenuBar>
#include <QVBoxLayout>

using updraft::packager_ui::PackagerView;

PackagerWindow::PackagerWindow(QSettings *settings) : m_view(new PackagerView)
{
    setWindowTitle(QStringLiteral("Updraft Packager"));
    auto *inside = new QWidget;
    auto *l = new QVBoxLayout(inside);
    l->setContentsMargins(20, 16, 20, 16);
    l->addWidget(m_view);
    setCentralWidget(inside);
    m_view->setSettings(settings);
    QMenu *file = menuBar()->addMenu(QStringLiteral("File"));
    file->addAction(QStringLiteral("Choose File…"), QKeySequence::Open, m_view->dropArea()->file(), &QPushButton::click);
    file->addAction(QStringLiteral("Choose Folder…"), QKeySequence(QStringLiteral("Ctrl+Shift+O")), m_view->dropArea()->folder(), &QPushButton::click);
    file->addAction(QStringLiteral("Start Over"), QKeySequence::New, m_view, &PackagerView::startOver);
    file->addSeparator();
    file->addAction(QStringLiteral("Quit"), QKeySequence::Quit, qApp, &QApplication::quit);
    resize(640, 680);
    applyStyle();
    qApp->installEventFilter(this);
}

void PackagerWindow::applyStyle() { setStyleSheet(updraft::ui_style::styleSheet(palette())); }

void PackagerWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) applyStyle();
}

bool PackagerWindow::eventFilter(QObject *watched, QEvent *e)
{
    if (e->type() != QEvent::FileOpen) return QMainWindow::eventFilter(watched, e);
    m_view->open(static_cast<QFileOpenEvent *>(e)->file());
    return true;
}

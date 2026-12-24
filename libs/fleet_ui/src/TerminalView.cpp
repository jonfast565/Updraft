#include "updraft/fleet_ui/TerminalView.h"

#include "updraft/ui_style/Theme.h"

#include <QPainter>
#include <QScrollBar>

namespace updraft::fleet_ui {

TerminalView::TerminalView(QWidget *parent) : QAbstractScrollArea(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setAttribute(Qt::WA_InputMethodEnabled);
    setAccessibleName(tr("Terminal"));
    verticalScrollBar()->setAccessibleName(tr("The terminal's history"));
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    viewport()->setMouseTracking(true);
    setMinimumSize(320, 160);
    connect(&m_pane, &TerminalPane::changed, viewport(), qOverload<>(&QWidget::update));
    connect(&m_pane, &TerminalPane::scrolled, this, &TerminalView::updateScroll);
    connect(&m_pane, &TerminalPane::keyboardReleased, this, &QWidget::clearFocus);
    connect(&m_pane, &TerminalPane::typed, this, &TerminalView::typed);
    connect(&m_pane, &TerminalPane::pasteRequested, this, &TerminalView::pasteRequested);
    connect(&m_pane, &TerminalPane::resized, this, &TerminalView::resized);
    connect(&m_pane, &TerminalPane::titleChanged, this, &TerminalView::titleChanged);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, &m_pane, &TerminalPane::setTop);
}

void TerminalView::setActive(bool on)
{
    m_pane.setActive(on);
    if (hasFocus()) emit capturingChanged(on);
}

void TerminalView::updateScroll()
{
    QScrollBar *bar = verticalScrollBar();
    const QSignalBlocker quiet(bar);   // a new range alone must not move the pane
    bar->setPageStep(m_pane.screen().rows());
    bar->setRange(0, m_pane.maxTop());
    bar->setValue(m_pane.top());
}

void TerminalView::resizeEvent(QResizeEvent *) { m_pane.setSize(viewport()->size()); }

void TerminalView::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    m_pane.paint(p, hasFocus(), ui_style::toneColor(ui_style::Tone::Accent, palette()));
}

bool TerminalView::event(QEvent *e)
{
    const bool asks = e->type() == QEvent::ShortcutOverride;
    if (!asks && e->type() != QEvent::KeyPress) return QAbstractScrollArea::event(e);
    const auto &k = *static_cast<QKeyEvent *>(e);
    if (asks ? !m_pane.takes(k) : !m_pane.key(k)) return QAbstractScrollArea::event(e);
    e->accept();
    return true;
}

void TerminalView::inputMethodEvent(QInputMethodEvent *e)
{
    m_pane.inputMethod(*e);
    e->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery q) const
{
    if (q == Qt::ImEnabled) return m_pane.active();
    if (q == Qt::ImCursorRectangle) return m_pane.cursorRect().toRect();
    return QAbstractScrollArea::inputMethodQuery(q);
}

void TerminalView::focusInEvent(QFocusEvent *e)
{
    QAbstractScrollArea::focusInEvent(e);
    emit capturingChanged(capturing());
    viewport()->update();
}

void TerminalView::focusOutEvent(QFocusEvent *e)
{
    QAbstractScrollArea::focusOutEvent(e);
    emit capturingChanged(false);
    viewport()->update();
}

bool TerminalView::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::ContextMenu) return true;
    return QAbstractScrollArea::viewportEvent(e);
}

} // namespace updraft::fleet_ui

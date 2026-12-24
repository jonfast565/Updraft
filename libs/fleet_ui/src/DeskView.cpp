#include "updraft/fleet_ui/DeskView.h"

#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui {

DeskView::DeskView(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("The other machine's screen"));
    setMinimumSize(320, 180);
    connect(&m_pane, &DeskPane::input, this, &DeskView::input);
    connect(&m_pane, &DeskPane::changed, this, qOverload<>(&DeskView::update));
    connect(&m_pane, &DeskPane::sized, this, &DeskView::showSize);
    connect(&m_pane, &DeskPane::keyboardReleased, this, [this] { clearFocus(); });
}

QString DeskView::releaseKeys() { return QStringLiteral("Ctrl+Alt+Shift+Esc"); }

void DeskView::setControl(bool on)
{
    m_pane.setControl(on);
    if (hasFocus()) emit capturingChanged(on);
}

void DeskView::setFit(bool fit)
{
    m_pane.setFit(fit);
    showSize();
}

void DeskView::showSize()
{
    if (m_pane.fit()) setMinimumSize(320, 180);
    else if (hasPicture()) setMinimumSize(m_pane.actualSize().toSize());
    updateGeometry();
}

QSize DeskView::sizeHint() const { return hasPicture() ? m_pane.actualSize().toSize() : QSize(960, 540); }

void DeskView::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    m_pane.setSize(size(), devicePixelRatioF());
}

void DeskView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    m_pane.paint(p, hasFocus(), ui_style::toneColor(ui_style::Tone::Accent, palette()));
}

void DeskView::wheelEvent(QWheelEvent *e)
{
    if (!m_pane.wheel(*e)) return QWidget::wheelEvent(e);
    e->accept();
}

// Every key is taken before the console's own shortcuts see it.
bool DeskView::event(QEvent *e)
{
    if (e->type() == QEvent::DevicePixelRatioChange) m_pane.setSize(size(), devicePixelRatioF());
    if (m_pane.control() && e->type() == QEvent::ShortcutOverride) { e->accept(); return true; }
    if ((e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) && m_pane.key(*static_cast<QKeyEvent *>(e), e->type() == QEvent::KeyPress)) {
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

void DeskView::focusInEvent(QFocusEvent *e)
{
    QWidget::focusInEvent(e);
    emit capturingChanged(capturing());
    update();
}

void DeskView::focusOutEvent(QFocusEvent *e)
{
    m_pane.releaseAll();
    QWidget::focusOutEvent(e);
    emit capturingChanged(false);
    update();
}

} // namespace updraft::fleet_ui

#include "updraft/fleet_ui/DeskView.h"

#include "updraft/desk/KeyMap.h"
#include "updraft/ui_style/Theme.h"

#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>

namespace updraft::fleet_ui {

using desk::InputEvent;
using fleet::Keys;

// The names cover what a layout may move about only roughly, so they are the second choice.
std::optional<std::uint16_t> DeskKeys::byName(int k, bool keypad)
{
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return std::uint16_t(0x04 + k - Qt::Key_A);
    if (keypad && k >= Qt::Key_0 && k <= Qt::Key_9) return std::uint16_t(k == Qt::Key_0 ? 0x62 : 0x59 + k - Qt::Key_1);
    if (k >= Qt::Key_1 && k <= Qt::Key_9) return std::uint16_t(0x1E + k - Qt::Key_1);
    if (k >= Qt::Key_F1 && k <= Qt::Key_F12) return std::uint16_t(0x3A + k - Qt::Key_F1);
#ifdef Q_OS_MACOS
    constexpr std::uint16_t kControlKey = Keys::kMeta, kMetaKey = Keys::kCtrl;   // Qt calls the Command key Control here
#else
    constexpr std::uint16_t kControlKey = Keys::kCtrl, kMetaKey = Keys::kMeta;
#endif
    static const QHash<int, std::uint16_t> names{
        {Qt::Key_0, 0x27}, {Qt::Key_Return, 0x28}, {Qt::Key_Enter, 0x58}, {Qt::Key_Escape, 0x29}, {Qt::Key_Backspace, 0x2A}, {Qt::Key_Tab, 0x2B},
        {Qt::Key_Backtab, 0x2B}, {Qt::Key_Space, 0x2C}, {Qt::Key_Minus, 0x2D}, {Qt::Key_Equal, 0x2E}, {Qt::Key_BracketLeft, 0x2F},
        {Qt::Key_BracketRight, 0x30}, {Qt::Key_Backslash, 0x31}, {Qt::Key_Semicolon, 0x33}, {Qt::Key_Apostrophe, 0x34}, {Qt::Key_QuoteLeft, 0x35},
        {Qt::Key_Comma, 0x36}, {Qt::Key_Period, 0x37}, {Qt::Key_Slash, 0x38}, {Qt::Key_CapsLock, 0x39}, {Qt::Key_Print, 0x46},
        {Qt::Key_ScrollLock, 0x47}, {Qt::Key_Pause, 0x48}, {Qt::Key_Insert, 0x49}, {Qt::Key_Home, 0x4A}, {Qt::Key_PageUp, 0x4B},
        {Qt::Key_Delete, 0x4C}, {Qt::Key_End, 0x4D}, {Qt::Key_PageDown, 0x4E}, {Qt::Key_Right, 0x4F}, {Qt::Key_Left, 0x50}, {Qt::Key_Down, 0x51},
        {Qt::Key_Up, 0x52}, {Qt::Key_NumLock, 0x53}, {Qt::Key_Menu, 0x65}, {Qt::Key_Control, kControlKey}, {Qt::Key_Shift, Keys::kShift},
        {Qt::Key_Alt, Keys::kAlt}, {Qt::Key_AltGr, Keys::kRightAlt}, {Qt::Key_Meta, kMetaKey}};
    const auto it = names.find(k);
    return it == names.end() ? std::nullopt : std::optional<std::uint16_t>(*it);
}

std::optional<std::uint16_t> DeskKeys::usage(const QKeyEvent &e)
{
    std::optional<std::uint16_t> at;
    if (e.nativeScanCode() != 0) {
#if defined(Q_OS_MACOS)
        at = desk::KeyMap::fromMac(e.nativeVirtualKey());
#elif defined(Q_OS_WIN)
        at = desk::KeyMap::fromWindowsScan(e.nativeScanCode());
#else
        if (e.nativeScanCode() > 8) at = desk::KeyMap::fromEvdev(e.nativeScanCode() - 8);
#endif
    }
    return at ? at : byName(e.key(), e.modifiers().testFlag(Qt::KeypadModifier));
}

DeskView::DeskView(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("The other machine's screen"));
    setMinimumSize(320, 180);
}

QString DeskView::releaseKeys() { return QStringLiteral("Ctrl+Alt+Shift+Esc"); }

void DeskView::setPicture(const desk::ImagePtr &image)
{
    const QSize before = m_image.size();
    auto *keep = new desk::ImagePtr(image);   // the pixels live as long as the QImage that shows them
    m_image = QImage(image->pixels(), image->width(), image->height(), image->stride(), QImage::Format_RGB32,
                     [](void *p) { delete static_cast<desk::ImagePtr *>(p); }, keep);
    if (!m_fit && before != m_image.size()) setFit(false);
    update();
}

void DeskView::setText(const QString &text)
{
    m_image = {};
    m_text = text;
    update();
}

void DeskView::setControl(bool on)
{
    if (!on) releaseAll();
    m_control = on;
    if (hasFocus()) emit capturingChanged(on);
}

void DeskView::setFit(bool fit)
{
    m_fit = fit;
    if (fit) setMinimumSize(320, 180);
    else if (!m_image.isNull()) setMinimumSize(m_image.size() / devicePixelRatioF());
    updateGeometry();
    update();
}

QSize DeskView::sizeHint() const { return m_image.isNull() ? QSize(960, 540) : m_image.size() / devicePixelRatioF(); }

QRectF DeskView::pictureRect() const
{
    if (m_image.isNull()) return {};
    QSizeF s = QSizeF(m_image.size()) / devicePixelRatioF();
    if (m_fit) s.scale(size(), Qt::KeepAspectRatio);
    return {QPointF((width() - s.width()) / 2, (height() - s.height()) / 2), s};
}

void DeskView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0x17, 0x1a, 0x1f));
    if (m_image.isNull()) {
        p.setPen(QColor(0xc9, 0xd1, 0xd9));
        p.drawText(rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, m_text);
        return;
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(pictureRect(), m_image);
    if (!capturing()) return;
    p.setPen(QPen(ui_style::toneColor(ui_style::Tone::Accent, palette()), 2));   // the keyboard is there now
    p.drawRect(rect().adjusted(1, 1, -1, -1));
}

void DeskView::moveTo(QPointF at)
{
    const QRectF r = pictureRect();
    if (r.isEmpty() || !m_control) return;
    emit input(InputEvent::move(m_display, std::clamp((at.x() - r.x()) / r.width(), 0.0, 1.0), std::clamp((at.y() - r.y()) / r.height(), 0.0, 1.0)));
}

void DeskView::button(Qt::MouseButton b, bool down)
{
    static const QHash<int, desk::MouseButton> buttons{{Qt::LeftButton, desk::MouseButton::Left}, {Qt::RightButton, desk::MouseButton::Right},
        {Qt::MiddleButton, desk::MouseButton::Middle}, {Qt::BackButton, desk::MouseButton::Back}, {Qt::ForwardButton, desk::MouseButton::Forward}};
    const auto it = buttons.find(b);
    if (it == buttons.end() || (down && !m_control) || (!down && !m_buttons.remove(b))) return;
    if (down) m_buttons.insert(b);
    emit input(InputEvent::press(*it, down));
}

void DeskView::mousePressEvent(QMouseEvent *e)
{
    if (!m_control || !pictureRect().contains(e->position())) return;
    moveTo(e->position());
    button(e->button(), true);
}

void DeskView::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_buttons.contains(e->button())) moveTo(e->position());
    button(e->button(), false);
}

void DeskView::mouseMoveEvent(QMouseEvent *e)
{
    if (pictureRect().contains(e->position()) || !m_buttons.isEmpty()) moveTo(e->position());
}

void DeskView::wheelEvent(QWheelEvent *e)
{
    if (!m_control) return QWidget::wheelEvent(e);
    m_wheel += e->angleDelta();
    const QPoint notches(m_wheel.x() / 40, m_wheel.y() / 40);   // a notch is 120, and three lines
    m_wheel -= notches * 40;
    if (!notches.isNull()) emit input(InputEvent::scroll(-notches.x(), -notches.y()));
    e->accept();
}

// Every key is taken before the console's own shortcuts see it.
bool DeskView::event(QEvent *e)
{
    if (m_control && e->type() == QEvent::ShortcutOverride) { e->accept(); return true; }
    if (m_control && (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease)) {
        key(*static_cast<QKeyEvent *>(e), e->type() == QEvent::KeyPress);
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

void DeskView::key(const QKeyEvent &e, bool down)
{
    const Qt::KeyboardModifiers all = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
#ifdef Q_OS_MACOS
    const bool ctrl = e.modifiers().testFlag(Qt::MetaModifier);   // the key that says Ctrl
    const bool back = ctrl && (e.modifiers() & all & ~Qt::ControlModifier) == (Qt::AltModifier | Qt::ShiftModifier);
#else
    const bool back = (e.modifiers() & all) == all;
#endif
    if (down && back && e.key() == Qt::Key_Escape) { clearFocus(); return; }
    const auto usage = DeskKeys::usage(e);
    if (!usage || (e.isAutoRepeat() && !down)) return;
    if (!down && !m_keys.remove(*usage)) return;
    if (down) m_keys.insert(*usage);
    emit input(InputEvent::key(*usage, down));
#ifdef Q_OS_MACOS
    // macOS does not report a key let go while Command is down
    if (down && !Keys::modifier(*usage) && e.modifiers().testFlag(Qt::ControlModifier)) {
        m_keys.remove(*usage);
        emit input(InputEvent::key(*usage, false));
    }
#endif
}

void DeskView::releaseAll()
{
    for (const int usage : std::as_const(m_keys)) emit input(InputEvent::key(std::uint16_t(usage), false));
    m_keys.clear();
    const QSet<int> buttons = m_buttons;
    for (const int b : buttons) button(Qt::MouseButton(b), false);
}

void DeskView::focusInEvent(QFocusEvent *e)
{
    QWidget::focusInEvent(e);
    emit capturingChanged(capturing());
    update();
}

void DeskView::focusOutEvent(QFocusEvent *e)
{
    releaseAll();
    QWidget::focusOutEvent(e);
    emit capturingChanged(false);
    update();
}

} // namespace updraft::fleet_ui

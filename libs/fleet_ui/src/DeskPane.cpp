#include "updraft/fleet_ui/DeskPane.h"

#include "updraft/desk/KeyMap.h"

#include <QHash>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using desk::InputEvent;
using fleet::Keys;

// The names cover what a layout may move about only roughly, so they are the second choice.
std::optional<std::uint16_t> DeskKeys::byName(int k, bool keypad)
{
    if (k >= Qt::Key_A && k <= Qt::Key_Z)
    {
        return std::uint16_t(0x04 + k - Qt::Key_A);
    }

    if (keypad && k >= Qt::Key_0 && k <= Qt::Key_9)
    {
        return std::uint16_t(k == Qt::Key_0 ? 0x62 : 0x59 + k - Qt::Key_1);
    }

    if (k >= Qt::Key_1 && k <= Qt::Key_9)
    {
        return std::uint16_t(0x1E + k - Qt::Key_1);
    }

    if (k >= Qt::Key_F1 && k <= Qt::Key_F12)
    {
        return std::uint16_t(0x3A + k - Qt::Key_F1);
    }

#ifdef Q_OS_MACOS
    constexpr std::uint16_t kControlKey = Keys::kMeta, kMetaKey = Keys::kCtrl; // Qt calls the Command key Control here
#else
    constexpr std::uint16_t kControlKey = Keys::kCtrl, kMetaKey = Keys::kMeta;
#endif

    static const QHash<int, std::uint16_t> names
    {
        {
            Qt::Key_0,
            0x27
        },
        {
            Qt::Key_Return,
            0x28
        },
        {
            Qt::Key_Enter,
            0x58
        },
        {
            Qt::Key_Escape,
            0x29
        },
        {
            Qt::Key_Backspace,
            0x2A
        },
        {
            Qt::Key_Tab,
            0x2B
        },
        {
            Qt::Key_Backtab,
            0x2B
        },
        {
            Qt::Key_Space,
            0x2C
        },
        {
            Qt::Key_Minus,
            0x2D
        },
        {
            Qt::Key_Equal,
            0x2E
        },
        {
            Qt::Key_BracketLeft,
            0x2F
        },
        {
            Qt::Key_BracketRight,
            0x30
        },
        {
            Qt::Key_Backslash,
            0x31
        },
        {
            Qt::Key_Semicolon,
            0x33
        },
        {
            Qt::Key_Apostrophe,
            0x34
        },
        {
            Qt::Key_QuoteLeft,
            0x35
        },
        {
            Qt::Key_Comma,
            0x36
        },
        {
            Qt::Key_Period,
            0x37
        },
        {
            Qt::Key_Slash,
            0x38
        },
        {
            Qt::Key_CapsLock,
            0x39
        },
        {
            Qt::Key_Print,
            0x46
        },
        {
            Qt::Key_ScrollLock,
            0x47
        },
        {
            Qt::Key_Pause,
            0x48
        },
        {
            Qt::Key_Insert,
            0x49
        },
        {
            Qt::Key_Home,
            0x4A
        },
        {
            Qt::Key_PageUp,
            0x4B
        },
        {
            Qt::Key_Delete,
            0x4C
        },
        {
            Qt::Key_End,
            0x4D
        },
        {
            Qt::Key_PageDown,
            0x4E
        },
        {
            Qt::Key_Right,
            0x4F
        },
        {
            Qt::Key_Left,
            0x50
        },
        {
            Qt::Key_Down,
            0x51
        },
        {
            Qt::Key_Up,
            0x52
        },
        {
            Qt::Key_NumLock,
            0x53
        },
        {
            Qt::Key_Menu,
            0x65
        },
        {
            Qt::Key_Control,
            kControlKey
        },
        {
            Qt::Key_Shift,
            Keys::kShift
        },
        {
            Qt::Key_Alt,
            Keys::kAlt
        },
        {
            Qt::Key_AltGr,
            Keys::kRightAlt
        },
        {
            Qt::Key_Meta,
            kMetaKey
        }
    };

    const auto it = names.find(k);
    return it == names.end() ? std::nullopt : std::optional<std::uint16_t>(*it);
}

std::optional<std::uint16_t> DeskKeys::usage(const QKeyEvent& e)
{
    std::optional<std::uint16_t> at;

    if (e.nativeScanCode() != 0)
    {
#if defined(Q_OS_MACOS)
        at = desk::KeyMap::fromMac(e.nativeVirtualKey());
#elif defined(Q_OS_WIN)
        at = desk::KeyMap::fromWindowsScan(e.nativeScanCode());
#else
        if (e.nativeScanCode() > 8)
        {
            at = desk::KeyMap::fromEvdev(e.nativeScanCode() - 8);
        }
#endif
    }

    return at ? at : byName(e.key(), e.modifiers().testFlag(Qt::KeypadModifier));
}

DeskPane::DeskPane(QObject* parent)
    : QObject(parent)
{
    m_answer.setSingleShot(true);
    m_answer.setInterval(1000);
    connect(&m_answer, &QTimer::timeout, this,
            [this]
            {
                m_unanswered = true;
                lookAtPointer();
            });
    connect(this, &DeskPane::changed, this, &DeskPane::lookAtPointer);
}

void DeskPane::lookAtPointer()
{
    const Shows now = shows();
    if (std::exchange(m_shows, now) != now)
    {
        emit pointerChanged();
    }
}

DeskPane::Shows DeskPane::shows() const
{
    if (!m_control || !hasPicture() || !pictureRect().contains(m_pointer))
    {
        return Shows::Own;
    }

    if (!m_theirs.apart || !m_theirs.visible)
    {
        return m_unanswered ? Shows::Own : Shows::Nothing;
    }

    if (m_theirs.strayed)
    {
        return Shows::Nothing;
    }

    return m_cursor ? Shows::Theirs : Shows::Own;
}

std::optional<QCursor> DeskPane::cursor() const
{
    if (m_shows == Shows::Own)
    {
        return std::nullopt;
    }

    return m_shows == Shows::Theirs ? m_cursor : QCursor(Qt::BlankCursor);
}

// ---------- the other machine's pointer, where it comes by itself

void DeskPane::setDisplay(int index, int width)
{
    m_display = index;
    m_displayWidth = width;
}

void DeskPane::setPointerApart(bool apart)
{
    m_theirs = {};
    m_theirs.apart = apart;
    makeCursor();
    emit changed();
}

void DeskPane::setPointerLook(const std::shared_ptr<const desk::Pointer::Look>& look)
{
    const desk::Image& i = *look->image;
    m_theirs.image = QImage(i.pixels(), i.width(), i.height(), i.stride(), QImage::Format_ARGB32_Premultiplied).copy();
    m_theirs.hot = { look->hotX, look->hotY };
    makeCursor();
    emit changed();
}

void DeskPane::setPointerAt(bool visible, double x, double y)
{
    constexpr double kSame = 0.002; // positions are rounded on their way
    const QPointF off = QPointF(x, y) - m_theirs.at;
    m_theirs.strayed = m_theirs.strayed || std::abs(off.x()) > kSame || std::abs(off.y()) > kSame;
    m_theirs.visible = visible;
    m_theirs.at = { x, y };
    emit changed();
}

// As large as it would be in the picture, but never too small to follow.
double DeskPane::pointerScale() const
{
    const int across = m_displayWidth > 0 ? m_displayWidth : m_image.width();
    return across > 0 ? std::max(0.5, pictureRect().width() / across) : 1;
}

void DeskPane::makeCursor()
{
    m_cursor.reset();

    if (!m_theirs.image.isNull() && hasPicture())
    {
        const double scale = pointerScale();
        const QSize size = (QSizeF(m_theirs.image.size()) * scale * m_ratio).toSize().expandedTo({ 1, 1 });
        QPixmap p = QPixmap::fromImage(m_theirs.image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        p.setDevicePixelRatio(m_ratio);
        m_cursor = QCursor(p, int(m_theirs.hot.x() * scale), int(m_theirs.hot.y() * scale));
    }

    if (m_shows == Shows::Theirs)
    {
        emit pointerChanged();
    }

    lookAtPointer();
}

bool DeskPane::drawsPointer() const
{
    return m_theirs.apart && m_theirs.visible && !m_theirs.image.isNull() && m_shows != Shows::Theirs;
}

void DeskPane::setPicture(const desk::ImagePtr& image)
{
    m_answer.stop();
    m_unanswered = false;
    const QSize before = m_image.size();
    auto* keep = new desk::ImagePtr(image); // the pixels live as long as the QImage that shows them
    m_image = QImage(
        image->pixels(), image->width(), image->height(), image->stride(), QImage::Format_RGB32,
        [](void* p)
        {
            delete static_cast<desk::ImagePtr*>(p);
        },
        keep);

    if (before != m_image.size())
    {
        makeCursor();
        emit sized();
    }

    emit changed();
}

void DeskPane::setText(const QString& text)
{
    const bool had = hasPicture();
    m_image = {};
    m_text = text;

    if (had)
    {
        emit sized();
    }

    emit changed();
}

void DeskPane::setControl(bool on)
{
    if (!on)
    {
        releaseAll();
    }

    m_control = on;
    emit modeChanged();
    emit changed();
}

void DeskPane::setFit(bool fit)
{
    m_fit = fit;
    makeCursor();
    emit modeChanged();
    emit changed();
}

void DeskPane::setSize(QSizeF size, qreal pixelRatio)
{
    m_size = size;

    if (std::exchange(m_ratio, pixelRatio) != pixelRatio && hasPicture())
    {
        emit sized();
    }

    makeCursor();
    emit changed();
}

QRectF DeskPane::pictureRect() const
{
    if (m_image.isNull())
    {
        return {};
    }

    QSizeF s = actualSize();

    if (m_fit)
    {
        s.scale(m_size, Qt::KeepAspectRatio);
    }

    return { QPointF((m_size.width() - s.width()) / 2, (m_size.height() - s.height()) / 2), s };
}

void DeskPane::paint(QPainter& p, bool focused, const QColor& ring)
{
    const QRectF all({}, m_size);
    p.fillRect(all, QColor(0x17, 0x1a, 0x1f));

    if (m_image.isNull())
    {
        p.setPen(QColor(0xc9, 0xd1, 0xd9));
        p.drawText(all.adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, m_text);
        return;
    }

    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(pictureRect(), m_image);

    if (drawsPointer())
    {
        const QRectF r = pictureRect();
        const double scale = pointerScale();
        const QPointF at(r.x() + m_theirs.at.x() * r.width(), r.y() + m_theirs.at.y() * r.height());
        p.drawImage(QRectF(at - QPointF(m_theirs.hot) * scale, QSizeF(m_theirs.image.size()) * scale), m_theirs.image);
    }

    if (!focused || !m_control)
    {
        return;
    }

    p.setPen(QPen(ring, 2)); // the keyboard is there now
    p.setBrush(Qt::NoBrush);
    p.drawRect(all.adjusted(1, 1, -1, -1));
}

void DeskPane::moveTo(QPointF at)
{
    const QRectF r = pictureRect();

    if (r.isEmpty() || !m_control)
    {
        return;
    }

    m_theirs.at =
    {
        std::clamp((at.x() - r.x()) / r.width(), 0.0, 1.0), std::clamp((at.y() - r.y()) / r.height(), 0.0, 1.0)
    };

    m_theirs.strayed = false;
    lookAtPointer();
    emit input(InputEvent::move(m_display, m_theirs.at.x(), m_theirs.at.y()));
}

void DeskPane::button(Qt::MouseButton b, bool down)
{
    static const QHash<int, desk::MouseButton> buttons
    {
        {
            Qt::LeftButton,
            desk::MouseButton::Left
        },
        {
            Qt::RightButton,
            desk::MouseButton::Right
        },
        {
            Qt::MiddleButton,
            desk::MouseButton::Middle
        },
        {
            Qt::BackButton,
            desk::MouseButton::Back
        },
        {
            Qt::ForwardButton,
            desk::MouseButton::Forward
        }
    };

    const auto it = buttons.find(b);

    if (it == buttons.end() || (down && !m_control) || (!down && !m_buttons.remove(b)))
    {
        return;
    }

    if (down)
    {
        m_buttons.insert(b);
    }

    emit input(InputEvent::press(*it, down));
}

bool DeskPane::press(const QMouseEvent& e)
{
    if (!m_control)
    {
        return false;
    }

    if (!pictureRect().contains(e.position()))
    {
        return true;
    }

    moveTo(e.position());
    button(e.button(), true);
    return true;
}

void DeskPane::release(const QMouseEvent& e)
{
    if (m_buttons.contains(e.button()))
    {
        moveTo(e.position());
    }

    button(e.button(), false);
}

// Qt Quick tells the pointer's place again with every new picture. Sent on, that would pull the mouse out of the hand of the person at
// the machine, on its way to End.
void DeskPane::move(QPointF at)
{
    if (std::exchange(m_pointer, at) == at)
    {
        return;
    }

    const bool inPicture = !m_theirs.apart || !m_theirs.visible;
    if (inPicture && m_control && hasPicture() && !m_answer.isActive() && !m_unanswered)
    {
        m_answer.start();
    }

    lookAtPointer();

    if (pictureRect().contains(at) || !m_buttons.isEmpty())
    {
        moveTo(at);
    }
}

bool DeskPane::wheel(const QWheelEvent& e)
{
    if (!m_control)
    {
        return false;
    }

    m_wheel += e.angleDelta();
    const QPoint notches(m_wheel.x() / 40, m_wheel.y() / 40); // a notch is 120, and three lines
    m_wheel -= notches * 40;

    if (!notches.isNull())
    {
        emit input(InputEvent::scroll(-notches.x(), -notches.y()));
    }

    return true;
}

bool DeskPane::givesBack(const QKeyEvent& e)
{
    const Qt::KeyboardModifiers all = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
#ifdef Q_OS_MACOS
    const bool ctrl = e.modifiers().testFlag(Qt::MetaModifier); // the key that says Ctrl
    const bool back = ctrl && (e.modifiers() & all & ~Qt::ControlModifier) == (Qt::AltModifier | Qt::ShiftModifier);
#else
    const bool back = (e.modifiers() & all) == all;
#endif
    return back && e.key() == Qt::Key_Escape;
}

bool DeskPane::key(const QKeyEvent& e, bool down)
{
    if (!m_control)
    {
        return false;
    }

    if (down && givesBack(e))
    {
        emit keyboardReleased();
        return true;
    }

    const auto usage = DeskKeys::usage(e);

    if (!usage || (e.isAutoRepeat() && !down))
    {
        return true;
    }

    if (!down && !m_keys.remove(*usage))
    {
        return true;
    }

    if (down)
    {
        m_keys.insert(*usage);
    }

    emit input(InputEvent::key(*usage, down));

#ifdef Q_OS_MACOS
    // macOS does not report a key let go while Command is down
    if (down && !Keys::modifier(*usage) && e.modifiers().testFlag(Qt::ControlModifier))
    {
        m_keys.remove(*usage);
        emit input(InputEvent::key(*usage, false));
    }
#endif

    return true;
}

void DeskPane::releaseAll()
{
    for (const int usage : std::as_const(m_keys))
    {
        emit input(InputEvent::key(std::uint16_t(usage), false));
    }

    m_keys.clear();
    releaseButtons();
}

void DeskPane::releaseButtons()
{
    const QSet<int> buttons = m_buttons;
    for (const int b : buttons)
    {
        button(Qt::MouseButton(b), false);
    }
}

QString DeskPane::releaseKeys()
{
    return QStringLiteral("Ctrl+Alt+Shift+Esc");
}

} // namespace updraft::fleet_ui

#include "updraft/session_ui/DeskPane.h"

#include "updraft/desk/KeyMap.h"
#include "updraft/fleet/Keys.h"
#include "updraft/session_ui/DeskKeys.h"

#include <QHash>
#include <QPixmap>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace updraft::fleet_ui
{

using desk::InputEvent;
using fleet::Keys;

DeskPane::DeskPane(QObject* parent)
    : QObject(parent)
{
    m_answer.setSingleShot(true);
    m_answer.setInterval(1000);

    const auto onTimeout = [this]
    {
        m_unanswered = true;
        lookAtPointer();
    };

    connect(&m_answer, &QTimer::timeout, this, onTimeout);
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
    const desk::Image& image = *look->image;

    m_theirs.image =
        QImage(image.pixels(), image.width(), image.height(), image.stride(), QImage::Format_ARGB32_Premultiplied)
            .copy();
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
        QPixmap pixmap =
            QPixmap::fromImage(m_theirs.image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));

        pixmap.setDevicePixelRatio(m_ratio);
        m_cursor = QCursor(pixmap, int(m_theirs.hot.x() * scale), int(m_theirs.hot.y() * scale));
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

    const auto dropImage = [](void* p)
    {
        delete static_cast<desk::ImagePtr*>(p);
    };

    m_image = QImage(image->pixels(), image->width(), image->height(), image->stride(), QImage::Format_RGB32, dropImage,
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

    QSizeF sizeF = actualSize();

    if (m_fit)
    {
        sizeF.scale(m_size, Qt::KeepAspectRatio);
    }

    return { QPointF((m_size.width() - sizeF.width()) / 2, (m_size.height() - sizeF.height()) / 2), sizeF };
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
        const QRectF rectF = pictureRect();
        const double scale = pointerScale();
        const QPointF at(rectF.x() + m_theirs.at.x() * rectF.width(), rectF.y() + m_theirs.at.y() * rectF.height());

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
    const QRectF rectF = pictureRect();

    if (rectF.isEmpty() || !m_control)
    {
        return;
    }

    m_theirs.at =
    {
        std::clamp((at.x() - rectF.x()) / rectF.width(), 0.0, 1.0),
        std::clamp((at.y() - rectF.y()) / rectF.height(), 0.0, 1.0)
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

// Qt Quick tells the pointer's place again with every new picture. Sent on, that would pull the mouse out of the hand
// of the person at the machine, on its way to End.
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

#include "updraft/fleet_ui/KeyRecorder.h"
#include "updraft/fleet/Keys.h"
#include "updraft/fleet_ui/DeskPane.h"

#include <algorithm>
#include <optional>

namespace updraft::fleet_ui
{

using fleet::Keys;

namespace
{

// A macro does not tell the right Shift from the left one.
std::optional<std::uint16_t> named(const QKeyEvent& e)
{
    const auto usage = DeskKeys::usage(e);
    return usage && *usage >= Keys::kRightCtrl && *usage <= Keys::kRightMeta
               ? std::optional<std::uint16_t>(*usage - (Keys::kRightCtrl - Keys::kCtrl))
               : usage;
}

} // namespace

KeyRecorder::KeyRecorder(QQuickItem* parent)
    : QQuickItem(parent)
{}

void KeyRecorder::setListening(bool on)
{
    if (on == m_listening)
    {
        return;
    }

    m_listening = on;
    m_held.clear();

    if (on)
    {
        forceActiveFocus(Qt::OtherFocusReason);
    }

    emit listeningChanged();
}

bool KeyRecorder::event(QEvent* e)
{
    if (e->type() != QEvent::ShortcutOverride || !m_listening)
    {
        return QQuickItem::event(e);
    }

    e->accept();
    return true;
}

void KeyRecorder::keyPressEvent(QKeyEvent* e)
{
    const auto usage = m_listening && !e->isAutoRepeat() ? named(*e) : std::nullopt;
    e->setAccepted(m_listening);

    if (!usage)
    {
        return;
    }

    if (!Keys::modifier(*usage))
    {
        return finish(*usage);
    }

    if (std::find(m_held.begin(), m_held.end(), *usage) == m_held.end())
    {
        m_held.push_back(*usage);
    }
}

void KeyRecorder::keyReleaseEvent(QKeyEvent* e)
{
    const auto usage = m_listening && !e->isAutoRepeat() ? named(*e) : std::nullopt;
    e->setAccepted(m_listening);

    if (usage && std::erase(m_held, *usage) > 0)
    {
        finish(*usage);
    }
}

void KeyRecorder::focusOutEvent(QFocusEvent* e)
{
    QQuickItem::focusOutEvent(e);
    setListening(false);
}

void KeyRecorder::finish(std::uint16_t key)
{
    QStringList parts;

    for (const std::uint16_t m : m_held)
    {
        parts << QString::fromStdString(Keys::name(m));
    }

    parts << QString::fromStdString(Keys::name(key));
    setListening(false);
    emit heard(parts.join(QLatin1Char('+')));
}

} // namespace updraft::fleet_ui

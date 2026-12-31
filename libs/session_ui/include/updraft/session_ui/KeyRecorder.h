// +--------------------------------------------------------------------------------------------------+
// | File:        KeyRecorder.h                                                                       |
// | Description: Hears one key combination while it has the keyboard.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"

#include <QKeyEvent>
#include <QQuickItem>

#include <cstdint>
#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

// Hears one key combination while it has the keyboard. Its keys do nothing else meanwhile, shortcuts included.
class UPDRAFT_SESSION_UI_EXPORT KeyRecorder : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged FINAL)
public:
    explicit KeyRecorder(QQuickItem* parent = nullptr);

    bool listening() const { return m_listening; }

    void setListening(bool on);

signals:
    void listeningChanged();
    void heard(const QString& combo); // "ctrl+shift+p"; a modifier let go by itself is one too

protected:
    bool event(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;

private:
    static std::optional<std::uint16_t> named(const QKeyEvent& e);

    void finish(std::uint16_t key);
    bool m_listening = false;
    std::vector<std::uint16_t> m_held; // modifiers, in the order they went down
};

} // namespace updraft::fleet_ui

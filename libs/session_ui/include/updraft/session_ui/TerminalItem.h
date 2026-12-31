// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalItem.h                                                                      |
// | Description: A TerminalPane in a Qt Quick window: draws it, and gives it the keyboard while it   |
// |              has the focus.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/TerminalPane.h"

#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// A TerminalPane in a Qt Quick window: draws it, and gives it the keyboard while it has the focus.
class UPDRAFT_SESSION_UI_EXPORT TerminalItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(TerminalItem)
    Q_PROPERTY(updraft::fleet_ui::TerminalPane* pane READ pane WRITE setPane NOTIFY paneChanged FINAL)
    Q_PROPERTY(bool capturing READ capturing NOTIFY capturingChanged FINAL)
    Q_PROPERTY(int row READ row WRITE setRow NOTIFY scrolled FINAL)
    Q_PROPERTY(int lastRow READ lastRow NOTIFY scrolled FINAL)
    Q_PROPERTY(int rows READ rows NOTIFY scrolled FINAL)
    Q_PROPERTY(QColor ring MEMBER m_ring FINAL)
public:
    explicit TerminalItem(QQuickItem* parent = nullptr);

    TerminalPane* pane() const { return m_pane; }

    void setPane(TerminalPane* pane); // somebody else's, which may go first

    bool capturing() const { return m_pane->active() && hasActiveFocus(); }

    int row() const { return m_pane->top(); } // of the history, the first one shown

    void setRow(int r) { m_pane->setTop(r); }

    int lastRow() const { return m_pane->maxTop(); }

    int rows() const { return m_pane->screen().rows(); }

    void paint(QPainter* p) override;

signals:
    void paneChanged();
    void capturingChanged();
    void scrolled();

protected:
    bool event(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void mousePressEvent(QMouseEvent* e) override;

    void mouseMoveEvent(QMouseEvent* e) override { m_pane->move(*e); }

    void mouseReleaseEvent(QMouseEvent* e) override { m_pane->release(*e); }

    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void hoverMoveEvent(QHoverEvent* e) override;

    void wheelEvent(QWheelEvent* e) override { e->setAccepted(m_pane->wheel(*e)); }

    void focusInEvent(QFocusEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;
    void inputMethodEvent(QInputMethodEvent* e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;

private:
    void listen();
    TerminalPane m_own; // until it is given one
    TerminalPane* m_pane = &m_own;
    bool m_captured = false;
    bool m_moved = false; // told with the next picture
    QColor m_ring{ 0x8d, 0xb4, 0xff };
};

} // namespace updraft::fleet_ui

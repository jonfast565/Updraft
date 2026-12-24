#pragma once
#include "updraft/fleet_ui/TerminalPane.h"

#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

// A TerminalPane in a Qt Quick window: draws it, and gives it the keyboard while it has the focus.
class UPDRAFT_FLEET_UI_EXPORT TerminalItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(TerminalItem)
    Q_PROPERTY(bool capturing READ capturing NOTIFY capturingChanged FINAL)
    Q_PROPERTY(int row READ row WRITE setRow NOTIFY scrolled FINAL)
    Q_PROPERTY(int lastRow READ lastRow NOTIFY scrolled FINAL)
    Q_PROPERTY(int rows READ rows NOTIFY scrolled FINAL)
    Q_PROPERTY(QColor ring MEMBER m_ring FINAL)
public:
    explicit TerminalItem(QQuickItem *parent = nullptr);
    TerminalPane *pane() { return &m_pane; }
    bool capturing() const { return m_pane.active() && hasActiveFocus(); }
    int row() const { return m_pane.top(); }         // of the history, the first one shown
    void setRow(int r) { m_pane.setTop(r); }
    int lastRow() const { return m_pane.maxTop(); }
    int rows() const { return m_pane.screen().rows(); }
    void paint(QPainter *p) override;

signals:
    void capturingChanged();
    void scrolled();

protected:
    bool event(QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override { m_pane.move(*e); }
    void mouseReleaseEvent(QMouseEvent *e) override { m_pane.release(*e); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { m_pane.doubleClick(*e); }
    void hoverMoveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override { e->setAccepted(m_pane.wheel(*e)); }
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;

private:
    TerminalPane m_pane;
    bool m_captured = false;
    bool m_moved = false;                            // told with the next picture
    QColor m_ring{0x8d, 0xb4, 0xff};
};

} // namespace updraft::fleet_ui

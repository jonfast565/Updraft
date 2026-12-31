// +--------------------------------------------------------------------------------------------------+
// | File:        DeskItem.h                                                                          |
// | Description: A DeskPane in a Qt Quick window: draws it, and gives it the keyboard and the mouse  |
// |              while it has the focus.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/DeskPane.h"
#include "updraft/session_ui/Export.h"

#include <QPointer>
#include <QQuickPaintedItem>

namespace updraft::fleet_ui
{

// A DeskPane in a Qt Quick window: draws it, and gives it the keyboard and the mouse while it has the focus.
class UPDRAFT_SESSION_UI_EXPORT DeskItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(DeskItem)
    Q_PROPERTY(updraft::fleet_ui::DeskPane* pane READ pane WRITE setPane NOTIFY paneChanged FINAL)
    Q_PROPERTY(bool capturing READ capturing NOTIFY capturingChanged FINAL)
    Q_PROPERTY(QSizeF actual READ actual NOTIFY sized FINAL) // the picture's own size
    Q_PROPERTY(QColor ring MEMBER m_ring FINAL)
public:
    explicit DeskItem(QQuickItem* parent = nullptr);

    DeskPane* pane() const { return m_pane; }

    void setPane(DeskPane* pane);

    bool capturing() const { return m_pane && m_pane->control() && hasActiveFocus(); }

    QSizeF actual() const { return m_pane && m_pane->hasPicture() ? m_pane->actualSize() : QSizeF(0, 0); }

    void paint(QPainter* p) override;

signals:
    void paneChanged();
    void capturingChanged();
    void sized();

protected:
    bool event(QEvent* e) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

    void keyPressEvent(QKeyEvent* e) override { e->setAccepted(m_pane && m_pane->key(*e, true)); }

    void keyReleaseEvent(QKeyEvent* e) override { e->setAccepted(m_pane && m_pane->key(*e, false)); }

    void mousePressEvent(QMouseEvent* e) override;

    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (m_pane)
        {
            m_pane->move(e->position());
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (m_pane)
        {
            m_pane->release(*e);
        }
    }

    void mouseDoubleClickEvent(QMouseEvent*) override {} // in Qt Quick it comes after the second press

    void mouseUngrabEvent() override
    {
        if (m_pane)
        {
            m_pane->releaseButtons();
        }
    } // its release will not come here

    void hoverMoveEvent(QHoverEvent* e) override
    {
        if (m_pane)
        {
            m_pane->move(e->position());
        }
    }

    void wheelEvent(QWheelEvent* e) override { e->setAccepted(m_pane && m_pane->wheel(*e)); }

    void focusInEvent(QFocusEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;

private:
    void resize();
    void showPointer();
    void tellCapturing();
    QPointer<DeskPane> m_pane;
    bool m_captured = false;
    QColor m_ring{ 0x8d, 0xb4, 0xff };
};

} // namespace updraft::fleet_ui

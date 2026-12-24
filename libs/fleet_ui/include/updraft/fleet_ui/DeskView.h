#pragma once
#include "updraft/fleet_ui/DeskPane.h"

#include <QWidget>

namespace updraft::fleet_ui {

// The other machine's screen in a widget. While it has the focus and may control, every key and mouse action goes there; Ctrl+Alt+
// Shift+Esc always gives the keyboard back. What is held down is released when the focus goes.
class UPDRAFT_FLEET_UI_EXPORT DeskView : public QWidget {
    Q_OBJECT
public:
    explicit DeskView(QWidget *parent = nullptr);
    void setPicture(const desk::ImagePtr &image) { m_pane.setPicture(image); }
    void setText(const QString &text) { m_pane.setText(text); }   // instead of a picture
    void setControl(bool on);
    void setDisplay(int index) { m_pane.setDisplay(index); }
    void setFit(bool fit);                          // else actual size, in a scroll area
    bool hasPicture() const { return m_pane.hasPicture(); }
    const QImage &picture() const { return m_pane.picture(); }
    bool capturing() const { return m_pane.control() && hasFocus(); }
    static QString releaseKeys();                   // the combination, as shown

    QSize sizeHint() const override;

signals:
    void input(const updraft::desk::InputEvent &e);
    void capturingChanged(bool on);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override { m_pane.press(*e); }
    void mouseReleaseEvent(QMouseEvent *e) override { m_pane.release(*e); }
    void mouseMoveEvent(QMouseEvent *e) override { m_pane.move(e->position()); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { mousePressEvent(e); }
    void wheelEvent(QWheelEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    bool focusNextPrevChild(bool) override { return !m_pane.control(); }   // Tab goes to the other machine too

private:
    void showSize();
    DeskPane m_pane;
};

} // namespace updraft::fleet_ui

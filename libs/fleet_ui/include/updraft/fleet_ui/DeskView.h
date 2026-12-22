#pragma once
#include "updraft/desk/Types.h"
#include "updraft/fleet_ui/Export.h"

#include <QImage>
#include <QKeyEvent>
#include <QSet>
#include <QWidget>

#include <optional>

namespace updraft::fleet_ui {

// Which key was pressed, as a USB HID usage: by its place on the keyboard where the platform says, else by its name.
class UPDRAFT_FLEET_UI_EXPORT DeskKeys {
public:
    static std::optional<std::uint16_t> usage(const QKeyEvent &e);
    static std::optional<std::uint16_t> byName(int qtKey, bool keypad);
};

// The other machine's screen. While it has the focus and may control, every key and mouse action goes there; Ctrl+Alt+
// Shift+Esc always gives the keyboard back. What is held down is released when the focus goes.
class UPDRAFT_FLEET_UI_EXPORT DeskView : public QWidget {
    Q_OBJECT
public:
    explicit DeskView(QWidget *parent = nullptr);
    void setPicture(const desk::ImagePtr &image);
    void setText(const QString &text);              // instead of a picture
    void setControl(bool on);
    void setDisplay(int index) { m_display = index; }
    void setFit(bool fit);                          // else actual size, in a scroll area
    bool hasPicture() const { return !m_image.isNull(); }
    const QImage &picture() const { return m_image; }
    bool capturing() const { return m_control && hasFocus(); }
    static QString releaseKeys();                   // the combination, as shown

    QSize sizeHint() const override;

signals:
    void input(const updraft::desk::InputEvent &e);
    void capturingChanged(bool on);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override { mousePressEvent(e); }
    void wheelEvent(QWheelEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    bool focusNextPrevChild(bool) override { return !m_control; }   // Tab goes to the other machine too

private:
    void key(const QKeyEvent &e, bool down);
    void button(Qt::MouseButton b, bool down);
    void moveTo(QPointF at);
    void releaseAll();
    QRectF pictureRect() const;

    QImage m_image;
    QString m_text;
    bool m_control = false, m_fit = true;
    int m_display = 0;
    QPoint m_wheel;                                 // parts of a notch not sent yet
    QSet<int> m_keys, m_buttons;                    // down on the other machine because of us
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/desk/Types.h"
#include "updraft/fleet_ui/Export.h"

#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QTimer>
#include <QWheelEvent>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace updraft::fleet_ui {

// Which key was pressed, as a USB HID usage: by its place on the keyboard where the platform says, else by its name.
class UPDRAFT_FLEET_UI_EXPORT DeskKeys {
public:
    static std::optional<std::uint16_t> usage(const QKeyEvent &e);
    static std::optional<std::uint16_t> byName(int qtKey, bool keypad);
};

// The other machine's screen without a window: the picture it draws, and what keys and the mouse send there while it may
// be controlled. The view around it only passes events on and draws when asked.
class UPDRAFT_FLEET_UI_EXPORT DeskPane : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DesktopDesk")
    Q_PROPERTY(bool control READ control NOTIFY modeChanged FINAL)
    Q_PROPERTY(bool fit READ fit WRITE setFit NOTIFY modeChanged FINAL)
public:
    explicit DeskPane(QObject *parent = nullptr);
    static QString releaseKeys();                    // gives the keyboard back, as shown
    void setPicture(const desk::ImagePtr &image);
    void setText(const QString &text);               // instead of a picture
    QString text() const { return hasPicture() ? QString() : m_text; }
    bool control() const { return m_control; }
    void setControl(bool on);
    void setDisplay(int index) { m_display = index; }
    bool fit() const { return m_fit; }
    void setFit(bool fit);                           // the whole picture in the view, else its actual size
    void setSize(QSizeF size, qreal pixelRatio);
    bool hasPicture() const { return !m_image.isNull(); }
    const QImage &picture() const { return m_image; }
    QSizeF actualSize() const { return QSizeF(m_image.size()) / m_ratio; }
    void paint(QPainter &p, bool focused, const QColor &ring);

    // The rest say whether the event was the other machine's.
    bool key(const QKeyEvent &e, bool down);         // everything, while it is controlled
    bool press(const QMouseEvent &e);
    void release(const QMouseEvent &e);
    void move(QPointF at);
    bool wheel(const QWheelEvent &e);
    // The other machine draws its own pointer into the picture, so this computer's is not shown over it while that machine is controlled:
    // but it is when no picture answers a movement, so that nobody looks for it.
    bool hidesPointer() const { return m_hides; }
    void releaseButtons();                           // what is held down there because of us
    void releaseAll();

signals:
    void input(const updraft::desk::InputEvent &e);
    void keyboardReleased();                         // the combination that gives the keyboard back
    void changed();                                  // draw it
    void modeChanged();
    void pointerChanged();                           // hidesPointer() is another
    void sized();                                    // actualSize() is another

private:
    static bool givesBack(const QKeyEvent &e);
    void button(Qt::MouseButton b, bool down);
    void moveTo(QPointF at);
    QRectF pictureRect() const;
    void lookAtPointer();

    QImage m_image;
    QString m_text;
    QSizeF m_size{640, 400};
    qreal m_ratio = 1;
    bool m_control = false, m_fit = true;
    int m_display = 0;
    QPoint m_wheel;                                  // parts of a notch not sent yet
    QPointF m_pointer{-1, -1};                       // where it was last
    bool m_hides = false, m_unanswered = false;      // unanswered: it was moved a while ago, and no picture came
    QTimer m_answer;
    QSet<int> m_keys, m_buttons;                     // down on the other machine because of us
};

} // namespace updraft::fleet_ui

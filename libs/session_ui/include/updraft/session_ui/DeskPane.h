// +--------------------------------------------------------------------------------------------------+
// | File:        DeskPane.h                                                                          |
// | Description: The other machine's screen without a window: the picture it draws, and what keys    |
// |              and the mouse send there while it may be controlled.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"
#include "updraft/desk/Pointer.h"
#include "updraft/session_ui/Export.h"

#include <QCursor>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QTimer>
#include <QWheelEvent>
#include <QtQml/qqmlregistration.h>
#include <optional>
#include <QColor>
#include <QObject>
#include <QPoint>
#include <QString>

namespace updraft::fleet_ui
{

// The other machine's screen without a window: the picture it draws, and what keys and the mouse send there while it
// may be controlled. The view around it only passes events on and draws when asked.
class UPDRAFT_SESSION_UI_EXPORT DeskPane : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DesktopDesk")
    Q_PROPERTY(bool control READ control NOTIFY modeChanged FINAL)
    Q_PROPERTY(bool fit READ fit WRITE setFit NOTIFY modeChanged FINAL)
public:
    explicit DeskPane(QObject* parent = nullptr);
    static QString releaseKeys(); // gives the keyboard back, as shown
    void setPicture(const desk::ImagePtr& image);
    void setText(const QString& text); // instead of a picture

    QString text() const { return hasPicture() ? QString() : m_text; }

    bool control() const { return m_control; }

    void setControl(bool on);
    void setDisplay(int index, int width = 0); // which one it is, and its pixels across

    bool fit() const { return m_fit; }

    void setFit(bool fit); // the whole picture in the view, else its actual size
    void setSize(QSizeF size, qreal pixelRatio);

    bool hasPicture() const { return !m_image.isNull(); }

    const QImage& picture() const { return m_image; }

    QSizeF actualSize() const { return QSizeF(m_image.size()) / m_ratio; }

    void paint(QPainter& p, bool focused, const QColor& ring);

    // The rest say whether the event was the other machine's.
    bool key(const QKeyEvent& e, bool down); // everything, while it is controlled
    bool press(const QMouseEvent& e);
    void release(const QMouseEvent& e);
    void move(QPointF at);
    bool wheel(const QWheelEvent& e);
    // What this computer's pointer looks like over the picture; nothing: as always. While that machine is controlled,
    // its pointer is the one that counts. Mostly it is in the picture, so this one is not shown: but it is when no
    // picture answers a movement, so that nobody looks for it. In a lighter session it comes by itself, and this one
    // takes its looks: it is where the hand is, without waiting.
    std::optional<QCursor> cursor() const;

    bool hidesPointer() const { return m_shows == Shows::Nothing; }

    void setPointerApart(bool apart);
    void setPointerLook(const std::shared_ptr<const desk::Pointer::Look>& look);
    void setPointerAt(bool visible, double x, double y); // it went there by itself, or somebody there moved it
    void releaseButtons();                               // what is held down there because of us
    void releaseAll();

signals:
    void input(const updraft::desk::InputEvent& e);
    void keyboardReleased(); // the combination that gives the keyboard back
    void changed();          // draw it
    void modeChanged();
    void pointerChanged(); // cursor() is another
    void sized();          // actualSize() is another

private:
    static bool givesBack(const QKeyEvent& e);
    void button(Qt::MouseButton b, bool down);
    void moveTo(QPointF at);
    QRectF pictureRect() const;
    void lookAtPointer();
    enum class Shows
    {
        Own,
        Nothing,
        Theirs
    };
    Shows shows() const;
    bool drawsPointer() const; // theirs, on the picture
    double pointerScale() const;
    void makeCursor();

    QImage m_image;
    QString m_text;
    QSizeF m_size{ 640, 400 };
    qreal m_ratio = 1;
    bool m_control = false;
    bool m_fit = true;
    int m_display = 0;
    QPoint m_wheel;              // parts of a notch not sent yet
    QPointF m_pointer{ -1, -1 }; // where it was last
    Shows m_shows = Shows::Own;
    bool m_unanswered = false; // unanswered: it was moved a while ago, and no picture came
    QTimer m_answer;

    struct Theirs
    {
        // strayed: it is where this hand did not put it
        bool apart = false;
        bool visible = true;
        bool strayed = false;
        QImage image;
        QPoint hot;
        QPointF at{ 0.5, 0.5 }; // 0..1 of the picture
    } m_theirs;

    int m_displayWidth = 0;
    std::optional<QCursor> m_cursor; // its looks, at the size the picture has here
    // down on the other machine because of us
    QSet<int> m_keys;
    QSet<int> m_buttons;
};

} // namespace updraft::fleet_ui

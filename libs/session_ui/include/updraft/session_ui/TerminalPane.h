// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalPane.h                                                                      |
// | Description: A terminal without a window: the picture it draws, what keys and the mouse mean for |
// |              it, what is selected, and which part of its history is shown.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/terminal_screen/Screen.h"

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>

#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

namespace updraft::fleet_ui
{

// A terminal without a window: the picture it draws, what keys and the mouse mean for it, what is selected, and which
// part of its history is shown. The view around it only passes events on and draws when asked.
class UPDRAFT_SESSION_UI_EXPORT TerminalPane : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    explicit TerminalPane(QObject* parent = nullptr);
    void reset();                      // an empty terminal
    void setText(const QString& text); // shown instead of the terminal; "" = the terminal

    QString text() const { return m_text; }

    void setActive(bool on); // whether what is typed goes anywhere

    bool active() const { return m_active; }

    void setSize(QSizeF size);
    void write(const std::string& output);
    void paste(const QString& text); // as if typed
    QString selectedText() const;
    void selectAll();
    void copy() const;
    QSize grid() const;         // columns and rows that fit
    QString screenText() const; // what is on the screen now

    const terminal_screen::Screen& screen() const { return *m_screen; }

    int top() const { return m_top; } // the first line shown, counted from the oldest kept

    int maxTop() const;
    void setTop(int top);

    QSizeF cell() const { return m_cell; }

    QSizeF sizeFor(int cols, int rows) const;
    void paint(QPainter& p, bool focused, const QColor& ring);
    QRectF cursorRect() const;

    // The rest say whether the event was the terminal's.
    bool takes(const QKeyEvent& e) const; // before any shortcut of the window sees it
    bool key(const QKeyEvent& e);
    void inputMethod(const QInputMethodEvent& e);
    void press(const QMouseEvent& e);
    void move(const QMouseEvent& e);
    void release(const QMouseEvent& e);
    void doubleClick(const QMouseEvent& e);
    bool wheel(const QWheelEvent& e);
    bool reportsMouse(Qt::KeyboardModifiers m) const; // the program asked for the mouse

    static QString copyKeys(); // the combinations, as shown
    static QString pasteKeys();
    static QString releaseKeys();

signals:
    void typed(const QByteArray& bytes);
    void pasteRequested(const QString& text); // someone wants to paste this
    void resized(int cols, int rows);
    void titleChanged(const QString& title);
    void keyboardReleased(); // the combination that gives the keyboard back
    void scrolled();         // top() or maxTop() may be another
    void changed();          // draw it

private:
    struct Place
    {
        std::int64_t line = 0;
        int col = 0;
        auto operator<=>(const Place&) const = default;
    };

    struct Look
    {
        QColor fore;
        QColor back;
        bool bold = false;
        bool italic = false;
        bool underline = false;
        bool strike = false;
        bool operator==(const Look&) const = default;
    };

    static QColor colour(const terminal_screen::Colour& c, const QColor& otherwise);
    static terminal_screen::Modifiers modifiers(Qt::KeyboardModifiers m);
    static bool clipboardKey(const QKeyEvent& e, int key);
    static std::optional<terminal_screen::Key> special(int key);
    static int buttonNumber(Qt::MouseButton b);

    static bool ours(const QKeyEvent& e); // a key for this window: copy, paste, scroll, give the keyboard back
    void doOurs(const QKeyEvent& e);
    void typeKey(const QKeyEvent& e);
    void send(const std::string& bytes);
    void showOutput();
    void drawLine(QPainter& painter, std::int64_t line, qreal y) const;
    static Look lookOf(const terminal_screen::Cell& cell, bool isSelected);
    void drawRun(QPainter& painter, const QRectF& box, const Look& look,
                 const QString& run) const; // cells that look alike
    void drawCursor(QPainter& p, bool focused) const;
    Place placeAt(QPointF at) const;
    bool selected(std::int64_t line, int col) const;
    void report(const QPointF& at, int button, bool down, Qt::KeyboardModifiers m);

    std::unique_ptr<terminal_screen::Screen> m_screen;
    QString m_text;
    QFont m_font;
    QSizeF m_cell;
    QSizeF m_size{ 640, 400 };
    qreal m_ascent = 0;
    int m_top = 0;
    bool m_active = false;
    bool m_selecting = false;
    // the selection, both ends inside
    std::optional<Place> m_from;
    std::optional<Place> m_to;
    QPoint m_wheel;
    QString m_title;
    QTimer m_repaint;         // much output at once: one picture for all of it
    QElapsedTimer m_pictured; // since output was last drawn
};

} // namespace updraft::fleet_ui

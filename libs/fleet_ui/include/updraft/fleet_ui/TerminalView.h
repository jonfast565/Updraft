#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/terminal_screen/Screen.h"

#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QFont>
#include <QTimer>

#include <optional>

namespace updraft::fleet_ui {

// Draws a terminal and takes the keyboard for it. Tab, Escape and every shortcut go to the other machine while it has the
// focus; Ctrl+Alt+Shift+Esc gives the keyboard back. Text is copied and pasted with Command+C and Command+V on a Mac,
// Ctrl+Shift+C and Ctrl+Shift+V elsewhere.
class UPDRAFT_FLEET_UI_EXPORT TerminalView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit TerminalView(QWidget *parent = nullptr);
    void reset();                                    // an empty terminal
    void setText(const QString &text);               // shown instead of the terminal; "" = the terminal
    void setActive(bool on);                         // whether what is typed goes anywhere
    void write(const std::string &output);
    void paste(const QString &text);                 // as if typed
    QString selectedText() const;
    void selectAll();
    void copy() const;
    QSize grid() const;                              // columns and rows that fit
    QString screenText() const;                      // what is on the screen now
    const terminal_screen::Screen &screen() const { return *m_screen; }
    bool capturing() const { return m_active && hasFocus(); }
    QSize sizeHint() const override;
    static QString copyKeys();                       // the combinations, as shown
    static QString pasteKeys();

signals:
    void typed(const QByteArray &bytes);
    void pasteRequested(const QString &text);        // someone wants to paste this
    void resized(int cols, int rows);
    void titleChanged(const QString &title);
    void capturingChanged(bool on);

protected:
    bool event(QEvent *e) override;
    bool viewportEvent(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    bool focusNextPrevChild(bool) override { return !m_active; }   // Tab goes to the other machine too

private:
    struct Place { std::int64_t line = 0; int col = 0; auto operator<=>(const Place &) const = default; };

    bool ours(const QKeyEvent &e) const;             // a key for this window: copy, paste, scroll, give the keyboard back
    void doOurs(const QKeyEvent &e);
    void key(const QKeyEvent &e);
    void send(const std::string &bytes);
    void showOutput();
    void scrollContentsBy(int dx, int dy) override;
    void updateScroll();
    void drawLine(QPainter &p, std::int64_t line, qreal y) const;
    void drawCursor(QPainter &p) const;
    Place placeAt(QPointF at) const;
    bool selected(std::int64_t line, int col) const;
    bool reportsMouse(const QMouseEvent &e) const;
    void report(const QPointF &at, int button, bool down, Qt::KeyboardModifiers m);

    std::unique_ptr<terminal_screen::Screen> m_screen;
    QString m_text;
    QFont m_font;
    QSizeF m_cell;
    qreal m_ascent = 0;
    bool m_active = false, m_selecting = false;
    std::optional<Place> m_from, m_to;               // the selection, both ends inside
    QPoint m_wheel;
    QString m_title;
    QTimer m_repaint;                                // much output at once: one picture for all of it
    bool m_writing = false;
    QElapsedTimer m_pictured;                        // since output was last drawn
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/fleet_ui/TerminalPane.h"

#include <QAbstractScrollArea>

namespace updraft::fleet_ui {

// Draws a terminal and takes the keyboard for it. Tab, Escape and every shortcut go to the other machine while it has the
// focus; Ctrl+Alt+Shift+Esc gives the keyboard back. Text is copied and pasted with Command+C and Command+V on a Mac,
// Ctrl+Shift+C and Ctrl+Shift+V elsewhere.
class UPDRAFT_FLEET_UI_EXPORT TerminalView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit TerminalView(QWidget *parent = nullptr);
    void reset() { m_pane.reset(); }
    void setText(const QString &text) { m_pane.setText(text); }
    void setActive(bool on);                         // whether what is typed goes anywhere
    void write(const std::string &output) { m_pane.write(output); }
    void paste(const QString &text) { m_pane.paste(text); }
    QString selectedText() const { return m_pane.selectedText(); }
    void selectAll() { m_pane.selectAll(); }
    void copy() const { m_pane.copy(); }
    QSize grid() const { return m_pane.grid(); }
    QString screenText() const { return m_pane.screenText(); }
    const terminal_screen::Screen &screen() const { return m_pane.screen(); }
    bool capturing() const { return m_pane.active() && hasFocus(); }
    QSize sizeHint() const override { return m_pane.sizeFor(100, 32).toSize(); }
    static QString copyKeys() { return TerminalPane::copyKeys(); }
    static QString pasteKeys() { return TerminalPane::pasteKeys(); }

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
    void mousePressEvent(QMouseEvent *e) override { m_pane.press(*e); }
    void mouseReleaseEvent(QMouseEvent *e) override { m_pane.release(*e); }
    void mouseMoveEvent(QMouseEvent *e) override { m_pane.move(*e); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { m_pane.doubleClick(*e); }
    void wheelEvent(QWheelEvent *e) override { m_pane.wheel(*e); e->accept(); }
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    bool focusNextPrevChild(bool) override { return !m_pane.active(); }   // Tab goes to the other machine too
    void scrollContentsBy(int, int) override {}      // the pane draws anew itself

private:
    void updateScroll();
    TerminalPane m_pane;
};

} // namespace updraft::fleet_ui

#include "updraft/fleet_ui/TerminalView.h"

#include "updraft/fleet_ui/DeskView.h"
#include "updraft/ui_style/Theme.h"

#include <QClipboard>
#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QInputMethodEvent>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>
#include <cmath>
#include <utility>

namespace updraft::fleet_ui {

using terminal_screen::Cell;
using terminal_screen::Colour;
using terminal_screen::Key;
using terminal_screen::Modifiers;
using terminal_screen::Screen;

namespace {

constexpr int kMargin = 6;
constexpr qint64 kPictureMs = 16;   // at most one picture of new output in this time
const QColor kBackground(0x17, 0x1a, 0x1f), kForeground(0xd6, 0xdc, 0xe3), kSelection(0x2f, 0x4f, 0x7a);

QColor colour(const Colour &c, const QColor &otherwise) { return c.isDefault ? otherwise : QColor(c.red, c.green, c.blue); }

#ifdef Q_OS_MACOS
constexpr Qt::KeyboardModifier kCtrl = Qt::MetaModifier;      // Qt calls the Command key Control on a Mac
#else
constexpr Qt::KeyboardModifier kCtrl = Qt::ControlModifier;
#endif

Modifiers modifiers(Qt::KeyboardModifiers m) { return {m.testFlag(Qt::ShiftModifier), m.testFlag(Qt::AltModifier), m.testFlag(kCtrl)}; }

// The clipboard's own combination on this system.
bool clipboardKey(const QKeyEvent &e, int key)
{
#ifdef Q_OS_MACOS
    constexpr Qt::KeyboardModifiers want = Qt::ControlModifier;
#else
    constexpr Qt::KeyboardModifiers want = Qt::ControlModifier | Qt::ShiftModifier;
#endif
    return e.key() == key && (e.modifiers() & ~Qt::KeypadModifier) == want;
}

std::optional<Key> special(int key)
{
    static const QHash<int, Key> keys{{Qt::Key_Return, Key::Enter}, {Qt::Key_Enter, Key::Enter}, {Qt::Key_Tab, Key::Tab}, {Qt::Key_Backtab, Key::Tab},
        {Qt::Key_Backspace, Key::Backspace}, {Qt::Key_Escape, Key::Escape}, {Qt::Key_Up, Key::Up}, {Qt::Key_Down, Key::Down}, {Qt::Key_Left, Key::Left},
        {Qt::Key_Right, Key::Right}, {Qt::Key_Insert, Key::Insert}, {Qt::Key_Delete, Key::Delete}, {Qt::Key_Home, Key::Home}, {Qt::Key_End, Key::End},
        {Qt::Key_PageUp, Key::PageUp}, {Qt::Key_PageDown, Key::PageDown}};
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) return Key(int(Key::F1) + key - Qt::Key_F1);
    const auto it = keys.find(key);
    return it == keys.end() ? std::nullopt : std::optional<Key>(*it);
}

} // namespace

TerminalView::TerminalView(QWidget *parent) : QAbstractScrollArea(parent), m_screen(std::make_unique<Screen>())
{
    QFont &f = m_font;             // not the widget's own font, which the window's style sheet sets
    f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (!QFontInfo(f).fixedPitch()) f.setFamilies({QStringLiteral("Menlo"), QStringLiteral("Consolas"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("monospace")});
    f.setStyleHint(QFont::Monospace);
    f.setPointSizeF(std::max(f.pointSizeF(), 11.0));
    f.setKerning(false);
    const QFontMetricsF m(f);
    // whole pixels a cell, so that a run of text and the cells below it stay in line
    m_cell = {std::ceil(m.horizontalAdvance(QLatin1Char('M'))), std::ceil(m.height())};
    m_ascent = std::ceil(m.ascent());
    f.setLetterSpacing(QFont::AbsoluteSpacing, m_cell.width() - m.horizontalAdvance(QLatin1Char('M')));
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setAttribute(Qt::WA_InputMethodEnabled);
    setAccessibleName(tr("Terminal"));
    verticalScrollBar()->setAccessibleName(tr("The terminal's history"));
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    viewport()->setMouseTracking(true);
    setMinimumSize(320, 160);
    m_repaint.setSingleShot(true);
    m_repaint.setTimerType(Qt::PreciseTimer);
    connect(&m_repaint, &QTimer::timeout, this, &TerminalView::showOutput);
}

#ifdef Q_OS_MACOS
QString TerminalView::copyKeys() { return QStringLiteral("⌘C"); }
QString TerminalView::pasteKeys() { return QStringLiteral("⌘V"); }
#else
QString TerminalView::copyKeys() { return QStringLiteral("Ctrl+Shift+C"); }
QString TerminalView::pasteKeys() { return QStringLiteral("Ctrl+Shift+V"); }
#endif

QSize TerminalView::sizeHint() const { return {int(m_cell.width() * 100) + 2 * kMargin, int(m_cell.height() * 32) + 2 * kMargin}; }

QSize TerminalView::grid() const
{
    const QSize s = viewport()->size();
    return {std::clamp(int((s.width() - 2 * kMargin) / m_cell.width()), 10, Screen::kMaxCols), std::clamp(int((s.height() - 2 * kMargin) / m_cell.height()), 3, Screen::kMaxRows)};
}

void TerminalView::reset()
{
    const QSize g = grid();
    m_screen = std::make_unique<Screen>(g.width(), g.height());
    m_from.reset();
    m_title.clear();
    updateScroll();
    viewport()->update();
}

void TerminalView::setText(const QString &text)
{
    m_text = text;
    viewport()->update();
}

void TerminalView::setActive(bool on)
{
    m_active = on;
    if (hasFocus()) emit capturingChanged(on);
    viewport()->update();
}

void TerminalView::write(const std::string &output)
{
    const bool atEnd = verticalScrollBar()->value() == verticalScrollBar()->maximum();
    const std::int64_t top = m_screen->firstLine() + verticalScrollBar()->value();
    m_screen->write(output);
    m_writing = true;
    if (atEnd) updateScroll();
    else {   // what is being read stays where it is
        updateScroll();
        verticalScrollBar()->setValue(int(std::max<std::int64_t>(0, top - m_screen->firstLine())));
    }
    m_writing = false;
    if (m_from && std::min(*m_from, *m_to).line < m_screen->firstLine()) m_from.reset();
    if (const std::string replies = m_screen->takeReplies(); !replies.empty() && m_active) emit typed(QByteArray::fromStdString(replies));
    if (const QString t = QString::fromStdString(m_screen->title()); t != m_title) emit titleChanged(m_title = t);
    if (m_repaint.isActive()) return;
    // The answer to a key is drawn at once; only output that keeps coming waits for the next picture.
    const qint64 since = m_pictured.isValid() ? m_pictured.elapsed() : kPictureMs;
    if (since >= kPictureMs) showOutput();
    else m_repaint.start(int(kPictureMs - since));
}

// Lines that output pushes up are part of its next picture; someone scrolling sees it at once.
void TerminalView::scrollContentsBy(int, int)
{
    if (!m_writing) viewport()->update();
}

void TerminalView::showOutput()
{
    m_pictured.start();
    viewport()->update();
}

void TerminalView::updateScroll()
{
    QScrollBar *bar = verticalScrollBar();
    const bool atEnd = bar->value() == bar->maximum();
    bar->setPageStep(m_screen->rows());
    bar->setRange(0, int(m_screen->screenLine() - m_screen->firstLine()));
    if (atEnd) bar->setValue(bar->maximum());
}

void TerminalView::resizeEvent(QResizeEvent *)
{
    const QSize g = grid();
    if (g == QSize(m_screen->cols(), m_screen->rows())) return updateScroll();
    m_screen->resize(g.width(), g.height());
    m_from.reset();
    updateScroll();
    emit resized(g.width(), g.height());
}

QString TerminalView::screenText() const
{
    QStringList lines;
    for (auto l = m_screen->screenLine(); l < m_screen->endLine(); ++l) lines << QString::fromStdString(m_screen->text(l));
    return lines.join(QLatin1Char('\n'));
}

// ---------- drawing

void TerminalView::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), kBackground);
    if (!m_text.isEmpty()) {
        p.setFont(QGuiApplication::font());
        p.setPen(kForeground);
        p.drawText(viewport()->rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, m_text);
        return;
    }
    const std::int64_t top = m_screen->firstLine() + verticalScrollBar()->value();
    for (int row = 0; row < m_screen->rows(); ++row) drawLine(p, top + row, kMargin + row * m_cell.height());
    drawCursor(p);
    if (!capturing()) return;
    p.setPen(QPen(ui_style::toneColor(ui_style::Tone::Accent, palette()), 2));   // the keyboard is there now
    p.setBrush(Qt::NoBrush);
    p.drawRect(viewport()->rect().adjusted(1, 1, -1, -1));
}

// Cells that look alike are drawn together. Anything but plain letters is drawn by itself, so that no character moves or
// reorders its neighbours.
void TerminalView::drawLine(QPainter &p, std::int64_t line, qreal y) const
{
    struct Look {
        QColor fore, back;
        bool bold = false, italic = false, underline = false, strike = false;
        bool operator==(const Look &) const = default;
    };
    QString run;
    Look now;
    int start = 0;
    const auto flush = [&](int end) {
        const QRectF box(kMargin + start * m_cell.width(), y, (end - start) * m_cell.width(), m_cell.height());
        if (now.back != kBackground) p.fillRect(box, now.back);
        if (run.trimmed().isEmpty() && !now.underline && !now.strike) return;
        QFont f = m_font;
        f.setBold(now.bold);
        f.setItalic(now.italic);
        f.setUnderline(now.underline);
        f.setStrikeOut(now.strike);
        p.setFont(f);
        p.setPen(now.fore);
        p.drawText(QPointF(box.x(), y + m_ascent), run);
    };
    for (int col = 0; col < m_screen->cols();) {
        const Cell c = m_screen->cell(line, col);
        Look look{colour(c.foreground, kForeground), colour(c.background, kBackground), c.bold, c.italic, c.underline, c.strike};
        if (c.reverse) std::swap(look.fore, look.back);
        if (selected(line, col)) look.back = kSelection;
        if (c.hidden) look.fore = look.back;
        const bool plain = c.width == 1 && (c.text.empty() || (c.text.size() == 1 && c.text[0] < 0x7f));
        if (!run.isEmpty() && (!plain || !(look == now))) {
            flush(col);
            run.clear();
        }
        if (run.isEmpty()) { now = look; start = col; }
        run += c.text.empty() ? QStringLiteral(" ") : QString::fromUcs4(c.text.data(), qsizetype(c.text.size()));
        col += c.width;
        if (plain) continue;
        flush(col);
        run.clear();
    }
    if (!run.isEmpty()) flush(m_screen->cols());
}

void TerminalView::drawCursor(QPainter &p) const
{
    const std::int64_t row = m_screen->cursorLine() - m_screen->firstLine() - verticalScrollBar()->value();
    if (!m_screen->cursorVisible() || !m_active || row < 0 || row >= m_screen->rows()) return;
    const Cell c = m_screen->cell(m_screen->cursorLine(), m_screen->cursorCol());
    const QRectF box(kMargin + m_screen->cursorCol() * m_cell.width(), kMargin + qreal(row) * m_cell.height(), c.width * m_cell.width(), m_cell.height());
    p.setPen(kForeground);
    if (!hasFocus()) { p.setBrush(Qt::NoBrush); p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5)); return; }
    p.fillRect(box, kForeground);
    if (c.text.empty() || c.hidden) return;
    p.setFont(m_font);
    p.setPen(kBackground);
    p.drawText(QPointF(box.x(), box.y() + m_ascent), QString::fromUcs4(c.text.data(), qsizetype(c.text.size())));
}

// ---------- the keyboard

bool TerminalView::ours(const QKeyEvent &e) const
{
    const Qt::KeyboardModifiers m = e.modifiers() & ~Qt::KeypadModifier;
    const Qt::KeyboardModifiers all = kCtrl | Qt::AltModifier | Qt::ShiftModifier;
    if (e.key() == Qt::Key_Escape && (m & all) == all) return true;
    if (clipboardKey(e, Qt::Key_C) || clipboardKey(e, Qt::Key_V) || clipboardKey(e, Qt::Key_A)) return true;
    const bool scrolls = e.key() == Qt::Key_PageUp || e.key() == Qt::Key_PageDown || e.key() == Qt::Key_Insert;
    return m == Qt::ShiftModifier && scrolls;
}

void TerminalView::doOurs(const QKeyEvent &e)
{
    switch (e.key()) {
    case Qt::Key_Escape: clearFocus(); return;
    case Qt::Key_C: copy(); return;
    case Qt::Key_A: selectAll(); return;
    case Qt::Key_PageUp: verticalScrollBar()->triggerAction(QAbstractSlider::SliderPageStepSub); return;
    case Qt::Key_PageDown: verticalScrollBar()->triggerAction(QAbstractSlider::SliderPageStepAdd); return;
    default: break;
    }
    if (const QString text = QGuiApplication::clipboard()->text(); m_active && !text.isEmpty()) emit pasteRequested(text);
}

// Every key is taken before the console's own shortcuts see it, but for the Command ones on a Mac.
bool TerminalView::event(QEvent *e)
{
    if (e->type() != QEvent::ShortcutOverride && e->type() != QEvent::KeyPress) return QAbstractScrollArea::event(e);
    auto &k = *static_cast<QKeyEvent *>(e);
    const bool mine = ours(k);
#ifdef Q_OS_MACOS
    const bool command = k.modifiers().testFlag(Qt::ControlModifier);
#else
    const bool command = false;
#endif
    if (!mine && (!m_active || command)) return QAbstractScrollArea::event(e);
    e->accept();
    if (e->type() == QEvent::ShortcutOverride) return true;
    if (mine) doOurs(k);
    else key(k);
    return true;
}

void TerminalView::key(const QKeyEvent &e)
{
    const Modifiers m = modifiers(e.modifiers());
    if (const auto s = special(e.key())) {
        Modifiers with = m;
        with.shift = m.shift || e.key() == Qt::Key_Backtab;
        return send(m_screen->key(*s, with));
    }
    const QString text = e.text();
    // AltGr is Ctrl and Alt on Windows: what makes a character is only that character
    const bool character = !text.isEmpty() && text.at(0).isPrint();
#ifdef Q_OS_MACOS
    const bool alt = false;            // Option makes characters
#else
    const bool alt = m.alt && !m.ctrl;
#endif
    if (character && (!m.ctrl || m.alt)) return send(Screen::typed(text.toStdString(), {false, alt, false}));
    if (!m.ctrl) return;
    if (text.size() == 1 && text.at(0).unicode() < 0x20 && text.at(0).unicode() > 0) return send(text.toStdString());
    if (e.key() >= 0x20 && e.key() < 0x7f) send(Screen::typed(std::string(1, char(e.key())), {false, false, true}));
}

void TerminalView::send(const std::string &bytes)
{
    if (!m_active || bytes.empty()) return;
    if (m_from) viewport()->update();
    m_from.reset();
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    emit typed(QByteArray::fromStdString(bytes));
}

void TerminalView::paste(const QString &text) { send(m_screen->pasted(text.toStdString())); }

void TerminalView::inputMethodEvent(QInputMethodEvent *e)
{
    if (!e->commitString().isEmpty()) send(Screen::typed(e->commitString().toStdString()));
    e->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery q) const
{
    if (q == Qt::ImEnabled) return m_active;
    if (q != Qt::ImCursorRectangle) return QAbstractScrollArea::inputMethodQuery(q);
    const std::int64_t row = m_screen->cursorLine() - m_screen->firstLine() - verticalScrollBar()->value();
    return QRectF(kMargin + m_screen->cursorCol() * m_cell.width(), kMargin + qreal(row) * m_cell.height(), m_cell.width(), m_cell.height()).toRect();
}

void TerminalView::focusInEvent(QFocusEvent *e)
{
    QAbstractScrollArea::focusInEvent(e);
    emit capturingChanged(capturing());
    viewport()->update();
}

void TerminalView::focusOutEvent(QFocusEvent *e)
{
    QAbstractScrollArea::focusOutEvent(e);
    emit capturingChanged(false);
    viewport()->update();
}

// ---------- the mouse: the program's where it asked for it, else to select; with Shift always to select

bool TerminalView::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::ContextMenu) return true;
    return QAbstractScrollArea::viewportEvent(e);
}

TerminalView::Place TerminalView::placeAt(QPointF at) const
{
    const int row = std::clamp(int((at.y() - kMargin) / m_cell.height()), 0, m_screen->rows() - 1);
    const int col = std::clamp(int((at.x() - kMargin) / m_cell.width()), 0, m_screen->cols() - 1);
    return {m_screen->firstLine() + verticalScrollBar()->value() + row, col};
}

bool TerminalView::reportsMouse(const QMouseEvent &e) const { return m_active && m_screen->wantsMouse() && !e.modifiers().testFlag(Qt::ShiftModifier); }

void TerminalView::report(const QPointF &at, int button, bool down, Qt::KeyboardModifiers m)
{
    const Place p = placeAt(at);
    if (const std::string s = m_screen->mouse(int(p.line - m_screen->screenLine()), p.col, button, down, modifiers(m)); !s.empty()) emit typed(QByteArray::fromStdString(s));
}

static int buttonNumber(Qt::MouseButton b) { return b == Qt::LeftButton ? 1 : b == Qt::MiddleButton ? 2 : b == Qt::RightButton ? 3 : 0; }

void TerminalView::mousePressEvent(QMouseEvent *e)
{
    if (reportsMouse(*e)) return report(e->position(), buttonNumber(e->button()), true, e->modifiers());
    if (e->button() != Qt::LeftButton || !m_text.isEmpty()) return;
    m_from.reset();
    m_to = placeAt(e->position());
    m_selecting = true;
    viewport()->update();
}

void TerminalView::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_selecting) {
        if (reportsMouse(*e)) report(e->position(), 0, false, e->modifiers());
        return;
    }
    const Place p = placeAt(e->position());
    if (!m_from && p == *m_to) return;
    if (!m_from) m_from = m_to;
    m_to = p;
    viewport()->update();
}

void TerminalView::mouseReleaseEvent(QMouseEvent *e)
{
    if (std::exchange(m_selecting, false)) return;
    if (reportsMouse(*e)) report(e->position(), buttonNumber(e->button()), false, e->modifiers());
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (reportsMouse(*e)) return mousePressEvent(e);
    const Place p = placeAt(e->position());
    const auto word = [&](int col) {
        const Cell c = m_screen->cell(p.line, col);
        return !c.text.empty() && c.text != U" " && std::u32string(U"\"'`()[]{}<>|;,").find(c.text[0]) == std::u32string::npos;
    };
    if (!word(p.col)) return;
    m_from = m_to = p;
    while (m_from->col > 0 && word(m_from->col - 1)) --m_from->col;
    while (m_to->col + 1 < m_screen->cols() && word(m_to->col + 1)) ++m_to->col;
    viewport()->update();
}

void TerminalView::wheelEvent(QWheelEvent *e)
{
    const bool program = m_active && (m_screen->wantsMouse() || m_screen->alternate()) && !e->modifiers().testFlag(Qt::ShiftModifier);
    if (!program) return QAbstractScrollArea::wheelEvent(e);
    m_wheel += e->angleDelta();
    const int lines = m_wheel.y() / 40;      // a notch is 120, and three lines
    m_wheel.ry() -= lines * 40;
    for (int i = 0; i < std::min(std::abs(lines), 30); ++i) {
        if (m_screen->wantsMouse()) report(e->position(), lines > 0 ? 4 : 5, true, e->modifiers());
        else send(m_screen->key(lines > 0 ? Key::Up : Key::Down));
    }
    e->accept();
}

bool TerminalView::selected(std::int64_t line, int col) const
{
    if (!m_from) return false;
    const Place p{line, col};
    return p >= std::min(*m_from, *m_to) && p <= std::max(*m_from, *m_to);
}

void TerminalView::selectAll()
{
    m_from = Place{m_screen->firstLine(), 0};
    m_to = Place{m_screen->endLine() - 1, m_screen->cols() - 1};
    viewport()->update();
}

QString TerminalView::selectedText() const
{
    if (!m_from) return {};
    const Place a = std::min(*m_from, *m_to), b = std::max(*m_from, *m_to);
    std::string text;
    for (std::int64_t l = a.line; l <= b.line; ++l) {
        text += m_screen->text(l, l == a.line ? a.col : 0, l == b.line ? b.col + 1 : Screen::kMaxCols);
        if (l != b.line) text += '\n';
    }
    while (!text.empty() && text.back() == '\n') text.pop_back();
    return QString::fromStdString(text);
}

void TerminalView::copy() const
{
    if (const QString t = selectedText(); !t.isEmpty()) QGuiApplication::clipboard()->setText(t);
}

} // namespace updraft::fleet_ui

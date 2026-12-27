#include "updraft/fleet_ui/TerminalPane.h"

#include <QClipboard>
#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>

#include <algorithm>
#include <cmath>
#include <utility>

namespace updraft::fleet_ui
{

using terminal_screen::Cell;
using terminal_screen::Colour;
using terminal_screen::Key;
using terminal_screen::Modifiers;
using terminal_screen::Screen;

namespace
{

constexpr int kMargin = 6;
constexpr qint64 kPictureMs = 16; // at most one picture of new output in this time
const QColor kBackground(0x17, 0x1a, 0x1f);
const QColor kForeground(0xd6, 0xdc, 0xe3);
const QColor kSelection(0x2f, 0x4f, 0x7a);

#ifdef Q_OS_MACOS
constexpr Qt::KeyboardModifier kCtrl = Qt::MetaModifier; // Qt calls the Command key Control on a Mac
#else
constexpr Qt::KeyboardModifier kCtrl = Qt::ControlModifier;
#endif

} // namespace

QColor TerminalPane::colour(const Colour& c, const QColor& otherwise)
{
    return c.isDefault ? otherwise : QColor(c.red, c.green, c.blue);
}

Modifiers TerminalPane::modifiers(Qt::KeyboardModifiers m)
{
    return { m.testFlag(Qt::ShiftModifier), m.testFlag(Qt::AltModifier), m.testFlag(kCtrl) };
}

// The clipboard's own combination on this system.
bool TerminalPane::clipboardKey(const QKeyEvent& e, int key)
{
#ifdef Q_OS_MACOS
    constexpr Qt::KeyboardModifiers want = Qt::ControlModifier;
#else
    constexpr Qt::KeyboardModifiers want = Qt::ControlModifier | Qt::ShiftModifier;
#endif
    return e.key() == key && (e.modifiers() & ~Qt::KeypadModifier) == want;
}

std::optional<Key> TerminalPane::special(int key)
{
    static const QHash<int, Key> keys
    {
        {
            Qt::Key_Return,
            Key::Enter
        },
        {
            Qt::Key_Enter,
            Key::Enter
        },
        {
            Qt::Key_Tab,
            Key::Tab
        },
        {
            Qt::Key_Backtab,
            Key::Tab
        },
        {
            Qt::Key_Backspace,
            Key::Backspace
        },
        {
            Qt::Key_Escape,
            Key::Escape
        },
        {
            Qt::Key_Up,
            Key::Up
        },
        {
            Qt::Key_Down,
            Key::Down
        },
        {
            Qt::Key_Left,
            Key::Left
        },
        {
            Qt::Key_Right,
            Key::Right
        },
        {
            Qt::Key_Insert,
            Key::Insert
        },
        {
            Qt::Key_Delete,
            Key::Delete
        },
        {
            Qt::Key_Home,
            Key::Home
        },
        {
            Qt::Key_End,
            Key::End
        },
        {
            Qt::Key_PageUp,
            Key::PageUp
        },
        {
            Qt::Key_PageDown,
            Key::PageDown
        }
    };

    if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
    {
        return Key(int(Key::F1) + key - Qt::Key_F1);
    }

    const auto it = keys.find(key);
    return it == keys.end() ? std::nullopt : std::optional<Key>(*it);
}

TerminalPane::TerminalPane(QObject* parent)
    : QObject(parent),
      m_screen(std::make_unique<Screen>())
{
    QFont& font = m_font;
    font = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    if (!QFontInfo(font).fixedPitch())
    {
        font.setFamilies(
        {
            QStringLiteral("Menlo"), QStringLiteral("Consolas"), QStringLiteral("DejaVu Sans Mono"),
            QStringLiteral("monospace")
        });
    }

    font.setStyleHint(QFont::Monospace);
    font.setPointSizeF(std::max(font.pointSizeF(), 11.0));
    font.setKerning(false);
    const QFontMetricsF m(font);
    // whole pixels a cell, so that a run of text and the cells below it stay in line
    m_cell = { std::ceil(m.horizontalAdvance(QLatin1Char('M'))), std::ceil(m.height()) };
    m_ascent = std::ceil(m.ascent());
    font.setLetterSpacing(QFont::AbsoluteSpacing, m_cell.width() - m.horizontalAdvance(QLatin1Char('M')));
    m_repaint.setSingleShot(true);
    m_repaint.setTimerType(Qt::PreciseTimer);
    connect(&m_repaint, &QTimer::timeout, this, &TerminalPane::showOutput);
}

#ifdef Q_OS_MACOS
QString TerminalPane::copyKeys()
{
    return QStringLiteral("⌘C");
}

QString TerminalPane::pasteKeys()
{
    return QStringLiteral("⌘V");
}

QString TerminalPane::releaseKeys()
{
    return QStringLiteral("⌃⌥⇧Esc");
}
#else
QString TerminalPane::copyKeys()
{
    return QStringLiteral("Ctrl+Shift+C");
}

QString TerminalPane::pasteKeys()
{
    return QStringLiteral("Ctrl+Shift+V");
}

QString TerminalPane::releaseKeys()
{
    return QStringLiteral("Ctrl+Alt+Shift+Esc");
}
#endif

QSizeF TerminalPane::sizeFor(int cols, int rows) const
{
    return { m_cell.width() * cols + 2 * kMargin, m_cell.height() * rows + 2 * kMargin };
}

QSize TerminalPane::grid() const
{
    return
    {
        std::clamp(int((m_size.width() - 2 * kMargin) / m_cell.width()), 10, Screen::kMaxCols),
        std::clamp(int((m_size.height() - 2 * kMargin) / m_cell.height()), 3, Screen::kMaxRows)
    };
}

void TerminalPane::reset()
{
    const QSize size = grid();
    m_screen = std::make_unique<Screen>(size.width(), size.height());
    m_from.reset();
    m_title.clear();
    m_top = maxTop();
    emit scrolled();
    emit changed();
}

void TerminalPane::setText(const QString& text)
{
    m_text = text;
    emit changed();
}

void TerminalPane::setActive(bool on)
{
    m_active = on;
    emit changed();
}

void TerminalPane::setSize(QSizeF size)
{
    m_size = size;
    const QSize otherSize = grid();

    if (otherSize == QSize(m_screen->cols(), m_screen->rows()))
    {
        return;
    }

    const bool atEnd = m_top >= maxTop();
    m_screen->resize(otherSize.width(), otherSize.height());
    m_from.reset();
    m_top = atEnd ? maxTop() : std::min(m_top, maxTop());
    emit scrolled();
    emit changed();
    emit resized(otherSize.width(), otherSize.height());
}

int TerminalPane::maxTop() const
{
    return int(m_screen->screenLine() - m_screen->firstLine());
}

void TerminalPane::setTop(int top)
{
    top = std::clamp(top, 0, maxTop());

    if (top == m_top)
    {
        return;
    }

    m_top = top;
    emit scrolled();
    emit changed();
}

void TerminalPane::write(const std::string& output)
{
    const bool atEnd = m_top >= maxTop();
    const int before = maxTop();
    const std::int64_t line = m_screen->firstLine() + m_top;
    m_screen->write(output);

    const int top =
        atEnd ? maxTop()
              : int(std::max<std::int64_t>(0, line - m_screen->firstLine())); // what is being read stays where it is
    if (std::exchange(m_top, top) != top || maxTop() != before)
    {
        emit scrolled();
    }

    if (m_from && std::min(*m_from, *m_to).line < m_screen->firstLine())
    {
        m_from.reset();
    }

    if (const std::string replies = m_screen->takeReplies(); !replies.empty() && m_active)
    {
        emit typed(QByteArray::fromStdString(replies));
    }

    if (const QString text = QString::fromStdString(m_screen->title()); text != m_title)
    {
        emit titleChanged(m_title = text);
    }

    if (m_repaint.isActive())
    {
        return;
    }

    // The answer to a key is drawn at once; only output that keeps coming waits for the next picture.
    const qint64 since = m_pictured.isValid() ? m_pictured.elapsed() : kPictureMs;
    if (since >= kPictureMs)
    {
        showOutput();
    }
    else
    {
        m_repaint.start(int(kPictureMs - since));
    }
}

void TerminalPane::showOutput()
{
    m_pictured.start();
    emit changed();
}

QString TerminalPane::screenText() const
{
    QStringList lines;

    for (auto l = m_screen->screenLine(); l < m_screen->endLine(); ++l)
    {
        lines << QString::fromStdString(m_screen->text(l));
    }

    return lines.join(QLatin1Char('\n'));
}

void TerminalPane::paint(QPainter& p, bool focused, const QColor& ring)
{
    const QRectF all({}, m_size);
    p.fillRect(all, kBackground);

    if (!m_text.isEmpty())
    {
        p.setFont(QGuiApplication::font());
        p.setPen(kForeground);
        p.drawText(all.adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap, m_text);
        return;
    }

    const std::int64_t top = m_screen->firstLine() + m_top;
    for (int row = 0; row < m_screen->rows(); ++row)
    {
        drawLine(p, top + row, kMargin + row * m_cell.height());
    }

    drawCursor(p, focused);

    if (!focused || !m_active)
    {
        return;
    }

    p.setPen(QPen(ring, 2)); // the keyboard is there now
    p.setBrush(Qt::NoBrush);
    p.drawRect(all.adjusted(1, 1, -1, -1));
}

// Cells that look alike are drawn together. Anything but plain letters is drawn by itself, so that no character moves
// or reorders its neighbours.
void TerminalPane::drawLine(QPainter& p, std::int64_t line, qreal y) const
{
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

    QString run;
    Look now;
    int start = 0;
    const auto flush = [&](int end)
    {
        const QRectF box(kMargin + start * m_cell.width(), y, (end - start) * m_cell.width(), m_cell.height());

        if (now.back != kBackground)
        {
            p.fillRect(box, now.back);
        }

        if (run.trimmed().isEmpty() && !now.underline && !now.strike)
        {
            return;
        }

        QFont font = m_font;
        font.setBold(now.bold);
        font.setItalic(now.italic);
        font.setUnderline(now.underline);
        font.setStrikeOut(now.strike);
        p.setFont(font);
        p.setPen(now.fore);
        p.drawText(QPointF(box.x(), y + m_ascent), run);
    };

    for (int col = 0; col < m_screen->cols();)
    {
        const Cell cell = m_screen->cell(line, col);

        Look look
        {
            colour(cell.foreground, kForeground),
            colour(cell.background, kBackground),
            cell.bold,
            cell.italic,
            cell.underline,
            cell.strike
        };

        if (cell.reverse)
        {
            std::swap(look.fore, look.back);
        }

        if (selected(line, col))
        {
            look.back = kSelection;
        }

        if (cell.hidden)
        {
            look.fore = look.back;
        }

        const bool plain = cell.width == 1 && (cell.text.empty() || (cell.text.size() == 1 && cell.text[0] < 0x7f));

        if (!run.isEmpty() && (!plain || !(look == now)))
        {
            flush(col);
            run.clear();
        }

        if (run.isEmpty())
        {
            now = look;
            start = col;
        }

        run +=
            cell.text.empty() ? QStringLiteral(" ") : QString::fromUcs4(cell.text.data(), qsizetype(cell.text.size()));
        col += cell.width;

        if (plain)
        {
            continue;
        }

        flush(col);
        run.clear();
    }

    if (!run.isEmpty())
    {
        flush(m_screen->cols());
    }
}

QRectF TerminalPane::cursorRect() const
{
    const std::int64_t row = m_screen->cursorLine() - m_screen->firstLine() - m_top;
    return
    {
        kMargin + m_screen->cursorCol() * m_cell.width(), kMargin + qreal(row) * m_cell.height(), m_cell.width(),
        m_cell.height()
    };
}

void TerminalPane::drawCursor(QPainter& p, bool focused) const
{
    const std::int64_t row = m_screen->cursorLine() - m_screen->firstLine() - m_top;
    if (!m_screen->cursorVisible() || !m_active || row < 0 || row >= m_screen->rows())
    {
        return;
    }

    const Cell cell = m_screen->cell(m_screen->cursorLine(), m_screen->cursorCol());
    QRectF box = cursorRect();
    box.setWidth(cell.width * m_cell.width());
    p.setPen(kForeground);

    if (!focused)
    {
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        return;
    }

    p.fillRect(box, kForeground);

    if (cell.text.empty() || cell.hidden)
    {
        return;
    }

    p.setFont(m_font);
    p.setPen(kBackground);
    p.drawText(QPointF(box.x(), box.y() + m_ascent), QString::fromUcs4(cell.text.data(), qsizetype(cell.text.size())));
}

bool TerminalPane::ours(const QKeyEvent& e)
{
    const Qt::KeyboardModifiers modifiers = e.modifiers() & ~Qt::KeypadModifier;

    const Qt::KeyboardModifiers all = kCtrl | Qt::AltModifier | Qt::ShiftModifier;
    if (e.key() == Qt::Key_Escape && (modifiers & all) == all)
    {
        return true;
    }

    if (clipboardKey(e, Qt::Key_C) || clipboardKey(e, Qt::Key_V) || clipboardKey(e, Qt::Key_A))
    {
        return true;
    }

    const bool scrolls = e.key() == Qt::Key_PageUp || e.key() == Qt::Key_PageDown || e.key() == Qt::Key_Insert;
    return modifiers == Qt::ShiftModifier && scrolls;
}

void TerminalPane::doOurs(const QKeyEvent& e)
{
    switch (e.key())
    {
    case Qt::Key_Escape:
        emit keyboardReleased();
        return;
    case Qt::Key_C:
        copy();
        return;
    case Qt::Key_A:
        selectAll();
        return;
    case Qt::Key_PageUp:
        setTop(m_top - m_screen->rows());
        return;
    case Qt::Key_PageDown:
        setTop(m_top + m_screen->rows());
        return;
    default:
        break;
    }

    if (const QString text = QGuiApplication::clipboard()->text(); m_active && !text.isEmpty())
    {
        emit pasteRequested(text);
    }
}

// Every key is taken before the console's own shortcuts see it, but for the Command ones on a Mac.
bool TerminalPane::takes(const QKeyEvent& e) const
{
    if (ours(e))
    {
        return true;
    }

#ifdef Q_OS_MACOS
    if (e.modifiers().testFlag(Qt::ControlModifier))
    {
        return false;
    }
#endif

    return m_active;
}

bool TerminalPane::key(const QKeyEvent& e)
{
    if (!takes(e))
    {
        return false;
    }

    if (ours(e))
    {
        doOurs(e);
    }
    else
    {
        typeKey(e);
    }

    return true;
}

void TerminalPane::typeKey(const QKeyEvent& e)
{
    const Modifiers currentModifiers = modifiers(e.modifiers());

    if (const auto currentSpecial = special(e.key()))
    {
        Modifiers with = currentModifiers;
        with.shift = currentModifiers.shift || e.key() == Qt::Key_Backtab;
        return send(m_screen->key(*currentSpecial, with));
    }

    const QString text = e.text();
    // AltGr is Ctrl and Alt on Windows: what makes a character is only that character
    const bool character = !text.isEmpty() && text.at(0).isPrint();
#ifdef Q_OS_MACOS
    const bool alt = false; // Option makes characters
#else
    const bool alt = currentModifiers.alt && !currentModifiers.ctrl;
#endif

    if (character && (!currentModifiers.ctrl || currentModifiers.alt))
    {
        return send(Screen::typed(text.toStdString(), { false, alt, false }));
    }

    if (!currentModifiers.ctrl)
    {
        return;
    }

    if (text.size() == 1 && text.at(0).unicode() < 0x20 && text.at(0).unicode() > 0)
    {
        return send(text.toStdString());
    }

    if (e.key() >= 0x20 && e.key() < 0x7f)
    {
        send(Screen::typed(std::string(1, char(e.key())), { false, false, true }));
    }
}

void TerminalPane::send(const std::string& bytes)
{
    if (!m_active || bytes.empty())
    {
        return;
    }

    if (std::exchange(m_from, std::nullopt))
    {
        emit changed();
    }

    setTop(maxTop());
    emit typed(QByteArray::fromStdString(bytes));
}

void TerminalPane::paste(const QString& text)
{
    send(m_screen->pasted(text.toStdString()));
}

void TerminalPane::inputMethod(const QInputMethodEvent& e)
{
    if (!e.commitString().isEmpty())
    {
        send(Screen::typed(e.commitString().toStdString()));
    }
}

// the mouse: the program's where it asked for it, else to select; with Shift always to select

TerminalPane::Place TerminalPane::placeAt(QPointF at) const
{
    const int row = std::clamp(int((at.y() - kMargin) / m_cell.height()), 0, m_screen->rows() - 1);
    const int col = std::clamp(int((at.x() - kMargin) / m_cell.width()), 0, m_screen->cols() - 1);
    return { m_screen->firstLine() + m_top + row, col };
}

bool TerminalPane::reportsMouse(Qt::KeyboardModifiers m) const
{
    return m_active && m_screen->wantsMouse() && !m.testFlag(Qt::ShiftModifier);
}

void TerminalPane::report(const QPointF& at, int button, bool down, Qt::KeyboardModifiers m)
{
    const Place place = placeAt(at);
    if (const std::string mouse =
            m_screen->mouse(int(place.line - m_screen->screenLine()), place.col, button, down, modifiers(m));
        !mouse.empty())
    {
        emit typed(QByteArray::fromStdString(mouse));
    }
}

int TerminalPane::buttonNumber(Qt::MouseButton b)
{
    return b == Qt::LeftButton ? 1 : b == Qt::MiddleButton ? 2 : b == Qt::RightButton ? 3 : 0;
}

void TerminalPane::press(const QMouseEvent& e)
{
    if (reportsMouse(e.modifiers()))
    {
        return report(e.position(), buttonNumber(e.button()), true, e.modifiers());
    }

    if (e.button() != Qt::LeftButton || !m_text.isEmpty())
    {
        return;
    }

    m_from.reset();
    m_to = placeAt(e.position());
    m_selecting = true;
    emit changed();
}

void TerminalPane::move(const QMouseEvent& e)
{
    if (!m_selecting)
    {
        if (reportsMouse(e.modifiers()))
        {
            report(e.position(), 0, false, e.modifiers());
        }

        return;
    }

    const Place place = placeAt(e.position());

    if (!m_from && place == *m_to)
    {
        return;
    }

    if (!m_from)
    {
        m_from = m_to;
    }

    m_to = place;
    emit changed();
}

void TerminalPane::release(const QMouseEvent& e)
{
    if (std::exchange(m_selecting, false))
    {
        return;
    }

    if (reportsMouse(e.modifiers()))
    {
        report(e.position(), buttonNumber(e.button()), false, e.modifiers());
    }
}

void TerminalPane::doubleClick(const QMouseEvent& e)
{
    if (reportsMouse(e.modifiers()))
    {
        return press(e);
    }

    const Place place = placeAt(e.position());
    const auto word = [&](int col)
    {
        const Cell cell = m_screen->cell(place.line, col);
        return !cell.text.empty() && cell.text != U" " &&
               std::u32string(U"\"'`()[]{}<>|;,").find(cell.text[0]) == std::u32string::npos;
    };

    if (!word(place.col))
    {
        return;
    }

    m_from = m_to = place;

    while (m_from->col > 0 && word(m_from->col - 1))
    {
        --m_from->col;
    }

    while (m_to->col + 1 < m_screen->cols() && word(m_to->col + 1))
    {
        ++m_to->col;
    }

    emit changed();
}

// The program's, where it asked for the mouse or shows a page of its own; else through the history. A notch is 120, and
// three lines.
bool TerminalPane::wheel(const QWheelEvent& e)
{
    const bool program =
        m_active && (m_screen->wantsMouse() || m_screen->alternate()) && !e.modifiers().testFlag(Qt::ShiftModifier);
    m_wheel += e.angleDelta();
    const int lines = m_wheel.y() / 40;
    m_wheel.ry() -= lines * 40;

    if (!program)
    {
        setTop(m_top - lines);
        return true;
    }

    for (int i = 0; i < std::min(std::abs(lines), 30); ++i)
    {
        if (m_screen->wantsMouse())
        {
            report(e.position(), lines > 0 ? 4 : 5, true, e.modifiers());
        }
        else
        {
            send(m_screen->key(lines > 0 ? Key::Up : Key::Down));
        }
    }

    return true;
}

void TerminalPane::selectAll()
{
    m_from = Place
    {
        m_screen->firstLine(),
        0
    };

    m_to = Place
    {
        m_screen->endLine() - 1,
        m_screen->cols() - 1
    };

    emit changed();
}

bool TerminalPane::selected(std::int64_t line, int col) const
{
    if (!m_from)
    {
        return false;
    }

    const Place place
    {
        line,
        col
    };

    return place >= std::min(*m_from, *m_to) && place <= std::max(*m_from, *m_to);
}

QString TerminalPane::selectedText() const
{
    if (!m_from)
    {
        return {};
    }

    const Place place = std::min(*m_from, *m_to);
    const Place most = std::max(*m_from, *m_to);
    std::string text;

    for (std::int64_t l = place.line; l <= most.line; ++l)
    {
        text += m_screen->text(l, l == place.line ? place.col : 0, l == most.line ? most.col + 1 : Screen::kMaxCols);

        if (l != most.line)
        {
            text += '\n';
        }
    }

    while (!text.empty() && text.back() == '\n')
    {
        text.pop_back();
    }

    return QString::fromStdString(text);
}

void TerminalPane::copy() const
{
    if (const QString text = selectedText(); !text.isEmpty())
    {
        QGuiApplication::clipboard()->setText(text);
    }
}

} // namespace updraft::fleet_ui

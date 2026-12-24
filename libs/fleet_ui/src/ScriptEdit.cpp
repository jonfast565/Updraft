#include "updraft/fleet_ui/ScriptEdit.h"
#include "updraft/fleet_ui/ScriptEditing.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractItemView>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStringListModel>
#include <QTextBlock>
#include <QWheelEvent>

namespace updraft::fleet_ui {

class ScriptEdit::Gutter : public QWidget {
public:
    explicit Gutter(ScriptEdit *e) : QWidget(e), m_e(e) { setAccessibleName(QStringLiteral("Line numbers")); }
    QSize sizeHint() const override { return {m_e->gutterWidth(), 0}; }

protected:
    void paintEvent(QPaintEvent *e) override { m_e->paintGutter(e); }

private:
    ScriptEdit *m_e;
};

ScriptEdit::ScriptEdit(QWidget *parent)
    : QPlainTextEdit(parent), m_highlighter(new ScriptHighlighter(document())), m_gutter(new Gutter(this)), m_completer(new QCompleter(this))
{
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setStyleHint(QFont::Monospace);
    f.setFixedPitch(true);
    m_baseSize = f.pointSizeF() > 0 ? f.pointSizeF() : 12;
    setFont(f);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setAccessibleName(QStringLiteral("Script"));
    setAccessibleDescription(QStringLiteral("Tab indents. F6 moves on to the next part of the window."));
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setModel(new QStringListModel(m_completer));
    m_completer->popup()->setAccessibleName(QStringLiteral("Completions"));
    connect(m_completer, qOverload<const QString &>(&QCompleter::activated), this, [this](const QString &word) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, int(wordBefore().size()));
        c.insertText(word);
        setTextCursor(c);
    });
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { updateGutter(); });
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &r, int dy) {
        if (dy) m_gutter->scroll(0, dy);
        else m_gutter->update(0, r.y(), m_gutter->width(), r.height());
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &ScriptEdit::markLineAndBrackets);
    connect(this, &QPlainTextEdit::textChanged, this, &ScriptEdit::markLineAndBrackets);
    setIndent(4, false);
    updateGutter();
    markLineAndBrackets();
}

void ScriptEdit::setInterpreter(const QString &interpreter)
{
    m_highlighter->setInterpreter(interpreter);
    markLineAndBrackets();
}

void ScriptEdit::setIndent(int width, bool tabs)
{
    m_width = width;
    m_tabs = tabs;
    setTabStopDistance(fontMetrics().horizontalAdvance(u' ') * width);
}

// ---- line numbers, the current line and brackets --------------------------------------------------------------------

int ScriptEdit::gutterWidth() const
{
    const int digits = qMax(3, int(QString::number(blockCount()).size()));
    return 14 + fontMetrics().horizontalAdvance(u'9') * digits;
}

void ScriptEdit::updateGutter()
{
    setViewportMargins(gutterWidth(), 0, 0, 0);
    const QRect r = contentsRect();
    m_gutter->setGeometry(r.left(), r.top(), gutterWidth(), r.height());
}

void ScriptEdit::resizeEvent(QResizeEvent *e)
{
    QPlainTextEdit::resizeEvent(e);
    updateGutter();
}

void ScriptEdit::paintGutter(QPaintEvent *e)
{
    QPainter p(m_gutter);
    p.fillRect(e->rect(), palette().color(QPalette::AlternateBase));
    p.setFont(font());
    QColor quiet = palette().color(QPalette::Text);
    const QColor strong = quiet;
    quiet.setAlphaF(0.6f);
    QTextBlock block = firstVisibleBlock();
    qreal top = blockBoundingGeometry(block).translated(contentOffset()).top();
    while (block.isValid() && top <= e->rect().bottom()) {
        const qreal height = blockBoundingRect(block).height();
        if (block.isVisible() && top + height >= e->rect().top()) {
            p.setPen(block.blockNumber() == textCursor().blockNumber() ? strong : quiet);
            p.drawText(QRectF(0, top, m_gutter->width() - 7, fontMetrics().height()), Qt::AlignRight, QString::number(block.blockNumber() + 1));
        }
        top += height;
        block = block.next();
    }
}

int ScriptEdit::matchingBracket(int position) const { return ScriptEditing::matchingBracket(*document(), position); }

void ScriptEdit::markLineAndBrackets()
{
    QList<QTextEdit::ExtraSelection> marks;
    QTextEdit::ExtraSelection line;
    QColor c = palette().color(QPalette::Highlight);
    c.setAlphaF(ui_style::isDark(palette()) ? 0.18f : 0.09f);
    line.format.setBackground(c);
    line.format.setProperty(QTextFormat::FullWidthSelection, true);
    line.cursor = textCursor();
    line.cursor.clearSelection();
    marks << line;
    const auto [at, match] = ScriptEditing::bracketsAt(*document(), textCursor().position());
    c.setAlphaF(0.45f);
    for (const int p : {at, match}) {
        if (p < 0) break;
        QTextEdit::ExtraSelection m;
        m.format.setBackground(c);
        m.format.setFontWeight(QFont::Bold);
        m.cursor = textCursor();
        m.cursor.setPosition(p);
        m.cursor.setPosition(p + 1, QTextCursor::KeepAnchor);
        marks << m;
    }
    setExtraSelections(marks);
    m_gutter->update();
}

void ScriptEdit::changeEvent(QEvent *e)
{
    QPlainTextEdit::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) { m_highlighter->rehighlight(); markLineAndBrackets(); }
    if (e->type() == QEvent::FontChange) { setIndent(m_width, m_tabs); updateGutter(); }
}

void ScriptEdit::wheelEvent(QWheelEvent *e)
{
    if (!(e->modifiers() & Qt::ControlModifier)) { QPlainTextEdit::wheelEvent(e); return; }
    if (e->angleDelta().y() != 0) zoomIn(e->angleDelta().y() > 0 ? 1 : -1);
}

void ScriptEdit::resetZoom()
{
    QFont f = font();
    f.setPointSizeF(m_baseSize);
    setFont(f);
}

// ---- changing lines -------------------------------------------------------------------------------------------------

void ScriptEdit::indentSelection() { ScriptEditing::indent(textCursor(), {m_width, m_tabs}); }

void ScriptEdit::unindentSelection() { ScriptEditing::unindent(textCursor(), {m_width, m_tabs}); }

void ScriptEdit::toggleComment() { ScriptEditing::toggleComment(textCursor(), interpreter()); }

void ScriptEdit::newLine()
{
    QTextCursor c = textCursor();
    ScriptEditing::newLine(c);
    setTextCursor(c);
    ensureCursorVisible();
}

void ScriptEdit::goToLine(int line)
{
    const QTextBlock b = document()->findBlockByNumber(qBound(1, line, blockCount()) - 1);
    setTextCursor(QTextCursor(b));
    centerCursor();
    setFocus();
}

void ScriptEdit::keyPressEvent(QKeyEvent *e)
{
    if (m_completer->popup()->isVisible()) {   // these belong to the list
        const QList<int> keys{Qt::Key_Return, Qt::Key_Enter, Qt::Key_Tab, Qt::Key_Backtab, Qt::Key_Escape};
        if (keys.contains(e->key())) { e->ignore(); return; }
    }
    if (e->key() == Qt::Key_F6) { QWidget::focusNextPrevChild(!(e->modifiers() & Qt::ShiftModifier)); return; }   // the text edit's own refuses while Tab types
    if (e->key() == Qt::Key_Space && (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) { complete(); return; }
    if (e->key() == Qt::Key_Backtab) { unindentSelection(); return; }
    if (e->key() == Qt::Key_Tab && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        QTextCursor c = textCursor();
        ScriptEditing::tab(c, {m_width, m_tabs});
        return;
    }
    // also with Shift, which would put in a line separator that no interpreter takes for a new line
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) { if (!(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) { newLine(); return; } e->ignore(); return; }
    QPlainTextEdit::keyPressEvent(e);
    if (m_completer->popup()->isVisible()) complete();
}

// ---- completion -----------------------------------------------------------------------------------------------------

QString ScriptEdit::wordBefore() const { return ScriptEditing::wordBefore(textCursor()); }

void ScriptEdit::complete()
{
    const QString prefix = wordBefore();
    const QStringList sorted = ScriptEditing::completions(*document(), interpreter(), prefix);
    if (sorted.isEmpty()) { m_completer->popup()->hide(); return; }
    static_cast<QStringListModel *>(m_completer->model())->setStringList(sorted);
    m_completer->setCompletionPrefix(prefix);
    QRect r = cursorRect().translated(gutterWidth(), 0);
    r.setWidth(m_completer->popup()->sizeHintForColumn(0) + m_completer->popup()->verticalScrollBar()->sizeHint().width() + 12);
    m_completer->complete(r);
    m_completer->popup()->setCurrentIndex(m_completer->completionModel()->index(0, 0));
}

// ---- find and replace -----------------------------------------------------------------------------------------------

bool ScriptEdit::findText(const QString &what, bool backwards, bool matchCase, bool fromHere)
{
    const QTextCursor hit = ScriptEditing::find(*document(), textCursor(), what, backwards, matchCase, fromHere);
    if (hit.isNull()) return false;
    setTextCursor(hit);
    return true;
}

int ScriptEdit::count(const QString &what, bool matchCase) const { return ScriptEditing::count(*document(), what, matchCase); }

int ScriptEdit::replaceAll(const QString &what, const QString &with, bool matchCase) { return ScriptEditing::replaceAll(textCursor(), what, with, matchCase); }

ScriptFindBar::ScriptFindBar(ScriptEdit *edit, QWidget *parent)
    : QFrame(parent), m_edit(edit), m_find(new QLineEdit), m_replace(new QLineEdit), m_case(new QCheckBox(QStringLiteral("Match case"))),
      m_next(new QPushButton(QStringLiteral("Next"))), m_previous(new QPushButton(QStringLiteral("Previous"))), m_one(new QPushButton(QStringLiteral("Replace"))),
      m_all(new QPushButton(QStringLiteral("Replace all"))), m_close(new QPushButton(QStringLiteral("Close"))), m_status(new QLabel)
{
    m_find->setPlaceholderText(QStringLiteral("Find"));
    m_find->setAccessibleName(QStringLiteral("Find"));
    m_replace->setPlaceholderText(QStringLiteral("Replace with"));
    m_replace->setAccessibleName(QStringLiteral("Replace with"));
    m_previous->setAccessibleName(QStringLiteral("Find previous"));
    m_next->setAccessibleName(QStringLiteral("Find next"));
    m_close->setAccessibleName(QStringLiteral("Close find and replace"));
    m_status->setAccessibleName(QStringLiteral("Find result"));
    m_status->setProperty("muted", true);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    for (QWidget *w : std::initializer_list<QWidget *>{m_find, m_previous, m_next, m_case, m_replace, m_one, m_all, m_status}) l->addWidget(w, qobject_cast<QLineEdit *>(w) ? 2 : 0);
    l->addStretch(1);
    l->addWidget(m_close);
    connect(m_find, &QLineEdit::textEdited, this, [this] { find(false, true); });
    connect(m_find, &QLineEdit::returnPressed, this, [this] { find(false); });
    connect(m_replace, &QLineEdit::returnPressed, this, &ScriptFindBar::replaceOne);
    connect(m_next, &QPushButton::clicked, this, [this] { find(false); });
    connect(m_previous, &QPushButton::clicked, this, [this] { find(true); });
    connect(m_one, &QPushButton::clicked, this, &ScriptFindBar::replaceOne);
    connect(m_all, &QPushButton::clicked, this, &ScriptFindBar::replaceEvery);
    connect(m_close, &QPushButton::clicked, this, [this] { hide(); m_edit->setFocus(); });
    hide();
}

void ScriptFindBar::open(bool replace)
{
    const QString chosen = m_edit->textCursor().selectedText();
    if (!chosen.isEmpty() && !chosen.contains(QChar::ParagraphSeparator)) m_find->setText(chosen);
    for (QWidget *w : std::initializer_list<QWidget *>{m_replace, m_one, m_all}) w->setVisible(replace);
    show();
    m_status->clear();
    m_find->setFocus();
    m_find->selectAll();
}

void ScriptFindBar::find(bool backwards, bool fromHere)
{
    const bool found = m_edit->findText(m_find->text(), backwards, m_case->isChecked(), fromHere);
    const int n = found ? m_edit->count(m_find->text(), m_case->isChecked()) : 0;
    m_status->setText(m_find->text().isEmpty() ? QString() : found ? QStringLiteral("%1 found").arg(n) : QStringLiteral("Not found"));
}

void ScriptFindBar::replaceOne()
{
    const auto how = m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (!m_find->text().isEmpty() && m_edit->textCursor().selectedText().compare(m_find->text(), how) == 0) m_edit->textCursor().insertText(m_replace->text());
    find(false);
}

void ScriptFindBar::replaceEvery()
{
    m_status->setText(QStringLiteral("%1 replaced").arg(m_edit->replaceAll(m_find->text(), m_replace->text(), m_case->isChecked())));
}

void ScriptFindBar::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape) { m_close->click(); return; }
    QFrame::keyPressEvent(e);
}

} // namespace updraft::fleet_ui

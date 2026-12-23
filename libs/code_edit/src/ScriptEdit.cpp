#include "updraft/code_edit/ScriptEdit.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractItemView>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStringListModel>
#include <QTextBlock>
#include <QHelpEvent>
#include <QToolTip>
#include <QWheelEvent>

namespace updraft::code_edit {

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
        c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, m_replaces);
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

void ScriptEdit::setLanguage(std::shared_ptr<const CodeLanguage> language)
{
    m_highlighter->setLanguage(std::move(language));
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
    p.fillRect(e->rect(), ui_style::mix(palette().color(QPalette::Base), palette().color(QPalette::Text), 0.05));   // AlternateBase is a light grey in dark mode on macOS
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

QChar ScriptEdit::partner(QChar c, int *direction)
{
    static const QString open = QStringLiteral("([{"), close = QStringLiteral(")]}");
    if (const qsizetype i = open.indexOf(c); i >= 0) { *direction = 1; return close[i]; }
    if (const qsizetype i = close.indexOf(c); i >= 0) { *direction = -1; return open[i]; }
    return {};
}

// Brackets in strings and comments match nothing. The whole script is at most a few hundred kilobytes, read once.
int ScriptEdit::matchingBracket(int position) const
{
    QTextBlock block = document()->findBlock(position);
    int at = position - block.position(), direction = 0, depth = 0;
    const auto isCode = [](const QTextBlock &b, int column) {
        const auto *d = static_cast<ScriptLineData *>(b.userData());
        const ScriptToken t = d ? d->at(column) : ScriptToken::Plain;
        return t != ScriptToken::String && t != ScriptToken::Comment;
    };
    if (!block.isValid() || at >= block.length() - 1) return -1;
    const QChar own = block.text().at(at), other = partner(own, &direction);
    if (other.isNull() || !isCode(block, at)) return -1;
    while (block.isValid()) {
        const QString text = block.text();
        for (; at >= 0 && at < text.size(); at += direction) {
            if ((text[at] != own && text[at] != other) || !isCode(block, at)) continue;
            depth += text[at] == own ? 1 : -1;
            if (depth == 0) return block.position() + at;
        }
        block = direction > 0 ? block.next() : block.previous();
        at = direction > 0 ? 0 : int(block.text().size()) - 1;
    }
    return -1;
}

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
    const int position = textCursor().position();
    for (const int at : {position - 1, position}) {   // the bracket before the cursor, else the one after it
        const int match = at < 0 ? -1 : matchingBracket(at);
        if (match < 0) continue;
        c.setAlphaF(0.45f);
        for (const int p : {at, match}) {
            QTextEdit::ExtraSelection m;
            m.format.setBackground(c);
            m.format.setFontWeight(QFont::Bold);
            m.cursor = textCursor();
            m.cursor.setPosition(p);
            m.cursor.setPosition(p + 1, QTextCursor::KeepAnchor);
            marks << m;
        }
        break;
    }
    for (const Underline &u : std::as_const(m_underlines)) {
        QTextEdit::ExtraSelection s;
        s.cursor = u.where;
        s.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        s.format.setUnderlineColor(ui_style::toneColor(u.error ? ui_style::Tone::Danger : ui_style::Tone::Warning, palette()));
        marks << s;
    }
    setExtraSelections(marks);
    m_gutter->update();
}

// ---- problems -------------------------------------------------------------------------------------------------------

// From the column to the end of that word, quoted or not; without a column the line without its indent.
void ScriptEdit::setProblems(const QList<Problem> &problems)
{
    m_underlines.clear();
    for (const Problem &p : problems) {
        const QTextBlock block = document()->findBlockByNumber(p.line - 1);
        if (!block.isValid()) continue;
        const QString text = block.text();
        qsizetype from = 0, to = text.size();
        while (from < to && text[from].isSpace()) ++from;
        while (to > from && text[to - 1].isSpace()) --to;
        if (p.column > 1 && p.column <= to && !text[p.column - 1].isSpace()) {
            from = p.column - 1;
            const QChar first = text[from];
            const bool quoted = first == u'"' || first == u'\'' || first == u'`';
            qsizetype end = from + 1;
            while (end < to && (quoted ? text[end] != first : !text[end].isSpace())) ++end;
            to = qMin(to, end + (quoted ? 1 : 0));
        }
        Underline u{QTextCursor(block), p.text, p.error};
        u.where.setPosition(block.position() + int(from));
        u.where.setPosition(block.position() + int(to), QTextCursor::KeepAnchor);
        m_underlines << u;
    }
    markLineAndBrackets();
}

QString ScriptEdit::problemAt(int position) const
{
    QStringList said;
    for (const Underline &u : m_underlines)
        if (position >= u.where.selectionStart() && position <= u.where.selectionEnd() && !said.contains(u.text)) said << u.text;
    return said.join(u'\n');
}

bool ScriptEdit::event(QEvent *e)
{
    if (e->type() != QEvent::ToolTip) return QPlainTextEdit::event(e);
    auto *help = static_cast<QHelpEvent *>(e);
    const QString text = problemAt(cursorForPosition(viewport()->mapFrom(this, help->pos())).position());
    if (text.isEmpty()) QToolTip::hideText();
    else QToolTip::showText(help->globalPos(), text.toHtmlEscaped().replace(u'\n', QLatin1String("<br>")), this);
    return true;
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

void ScriptEdit::forSelectedLines(const std::function<void(QTextCursor &)> &change)
{
    QTextCursor sel = textCursor();
    const QTextBlock first = document()->findBlock(sel.selectionStart());
    QTextBlock last = document()->findBlock(sel.selectionEnd());
    if (last != first && sel.selectionEnd() == last.position()) last = last.previous();   // nothing of that line is selected
    sel.beginEditBlock();
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        QTextCursor c(b);
        change(c);
        if (b == last) break;
    }
    sel.endEditBlock();
}

void ScriptEdit::indentSelection()
{
    forSelectedLines([this](QTextCursor &c) { if (!c.block().text().isEmpty()) c.insertText(indentText()); });
}

void ScriptEdit::unindentSelection()
{
    forSelectedLines([this](QTextCursor &c) {
        const QString text = c.block().text();
        int n = 0;
        if (text.startsWith(u'\t')) n = 1;
        else while (n < m_width && n < text.size() && text[n] == u' ') ++n;
        c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, n);
        c.removeSelectedText();
    });
}

void ScriptEdit::toggleComment()
{
    const QString mark = m_highlighter->language() ? m_highlighter->language()->lineComment() : QString();
    if (mark.isEmpty()) return;
    bool all = true, any = false;
    const auto starts = [&mark](const QString &t) { return t.trimmed().startsWith(mark, Qt::CaseInsensitive); };
    forSelectedLines([&](QTextCursor &c) { const QString t = c.block().text(); if (!t.trimmed().isEmpty()) { any = true; all = all && starts(t); } });
    if (!any) return;
    forSelectedLines([&](QTextCursor &c) {
        const QString text = c.block().text();
        if (text.trimmed().isEmpty()) return;
        qsizetype at = 0;
        while (text[at].isSpace()) ++at;
        c.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, int(at));
        if (!all) { c.insertText(mark + u' '); return; }
        const bool space = text.mid(at + mark.size(), 1) == QLatin1String(" ");
        c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, int(mark.size()) + (space ? 1 : 0));
        c.removeSelectedText();
    });
}

// A new line starts as far in as the one it follows.
void ScriptEdit::newLine()
{
    QTextCursor c = textCursor();
    const QString before = c.block().text().left(c.positionInBlock());
    qsizetype n = 0;
    while (n < before.size() && (before[n] == u' ' || before[n] == u'\t')) ++n;
    c.insertText(QLatin1String("\n") + before.left(n));
    setTextCursor(c);
    ensureCursorVisible();
}

void ScriptEdit::goToLine(int line)
{
    const QTextBlock b = document()->findBlockByNumber(qBound(1, line, blockCount()) - 1);
    setFocus();   // first: whoever follows the cursor asks who moved it
    setTextCursor(QTextCursor(b));
    centerCursor();
}

void ScriptEdit::keyPressEvent(QKeyEvent *e)
{
    if (m_completer->popup()->isVisible() && forCompletions(e)) return;
    if (e->key() == Qt::Key_F6) { QWidget::focusNextPrevChild(!(e->modifiers() & Qt::ShiftModifier)); return; }   // the text edit's own refuses while Tab types
    if (e->key() == Qt::Key_Space && (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) { complete(); return; }
    if (e->key() == Qt::Key_Backtab) { unindentSelection(); return; }
    if (e->key() == Qt::Key_Tab && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        if (textCursor().hasSelection()) indentSelection();
        else textCursor().insertText(m_tabs ? QStringLiteral("\t") : QString(m_width - textCursor().positionInBlock() % m_width, u' '));
        return;
    }
    // also with Shift, which would put in a line separator that no interpreter takes for a new line
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) { if (!(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) { newLine(); return; } e->ignore(); return; }
    QPlainTextEdit::keyPressEvent(e);
    if (m_completer->popup()->isVisible()) offer(completions(), m_pickFirst);
    else if (m_suggests) suggestAfter(*e);
}

bool ScriptEdit::forCompletions(QKeyEvent *e)
{
    const QList<int> keys{Qt::Key_Return, Qt::Key_Enter, Qt::Key_Tab, Qt::Key_Backtab, Qt::Key_Escape};
    if (!keys.contains(e->key())) return false;
    e->ignore();   // then the list takes it
    if (m_completer->popup()->currentIndex().isValid() || e->key() == Qt::Key_Escape) return true;
    const QString first = m_completer->currentCompletion();
    m_completer->popup()->hide();
    if (e->key() != Qt::Key_Tab) return false;
    emit m_completer->activated(first);
    e->accept();
    return true;
}

// ---- completion -----------------------------------------------------------------------------------------------------

CodeLanguage::Completions ScriptEdit::completions() const
{
    const CodeLanguage *language = m_highlighter->language();
    return language ? language->complete(toPlainText(), textCursor().position()) : CodeLanguage::Completions();
}

void ScriptEdit::complete() { offer(completions(), true); }

// After the second letter of a word, or a sign that starts something.
void ScriptEdit::suggestAfter(const QKeyEvent &e)
{
    const QString typed = e.text();
    if (typed.size() != 1 || (e.modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) return;
    const bool starts = QStringLiteral("$/{!").contains(typed[0]);
    if (!starts && !typed[0].isLetterOrNumber() && typed[0] != u'_') return;
    if (const auto found = completions(); starts || found.length >= 2) offer(found, false);
}

void ScriptEdit::offer(const CodeLanguage::Completions &found, bool pickFirst)
{
    m_replaces = found.length;
    m_pickFirst = pickFirst;
    if (found.words.isEmpty()) { m_completer->popup()->hide(); return; }
    static_cast<QStringListModel *>(m_completer->model())->setStringList(found.words);
    const int position = textCursor().position();
    m_completer->setCompletionPrefix(toPlainText().mid(position - found.length, found.length));
    QRect r = cursorRect().translated(gutterWidth(), 0);
    r.setWidth(m_completer->popup()->sizeHintForColumn(0) + m_completer->popup()->verticalScrollBar()->sizeHint().width() + 12);
    m_completer->complete(r);
    m_completer->popup()->setCurrentIndex(pickFirst ? m_completer->completionModel()->index(0, 0) : QModelIndex());
}

// ---- find and replace -----------------------------------------------------------------------------------------------

bool ScriptEdit::findText(const QString &what, bool backwards, bool matchCase, bool fromHere)
{
    if (what.isEmpty()) return false;
    QTextDocument::FindFlags flags;
    if (backwards) flags |= QTextDocument::FindBackward;
    if (matchCase) flags |= QTextDocument::FindCaseSensitively;
    QTextCursor from = textCursor();
    if (fromHere) from.setPosition(from.selectionStart());   // while typing, the place found so far still counts
    QTextCursor hit = document()->find(what, from, flags);
    if (hit.isNull()) {
        QTextCursor edge(document());
        if (backwards) edge.movePosition(QTextCursor::End);
        hit = document()->find(what, edge, flags);
    }
    if (hit.isNull()) return false;
    setTextCursor(hit);
    return true;
}

int ScriptEdit::count(const QString &what, bool matchCase) const
{
    int n = 0;
    const auto flags = matchCase ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags();
    for (QTextCursor c = document()->find(what, 0, flags); !what.isEmpty() && !c.isNull(); c = document()->find(what, c, flags)) ++n;
    return n;
}

int ScriptEdit::replaceAll(const QString &what, const QString &with, bool matchCase)
{
    int n = 0;
    const auto flags = matchCase ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags();
    QTextCursor edit = textCursor();
    edit.beginEditBlock();   // one step to undo
    for (QTextCursor c = document()->find(what, 0, flags); !what.isEmpty() && !c.isNull(); c = document()->find(what, c, flags)) { c.insertText(with); ++n; }
    edit.endEditBlock();
    return n;
}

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

} // namespace updraft::code_edit

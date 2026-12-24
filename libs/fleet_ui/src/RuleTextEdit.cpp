#include "updraft/fleet_ui/RuleTextEdit.h"
#include "updraft/fleet/RuleCompletion.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/base/Text.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFontDatabase>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QScrollBar>
#include <QStringListModel>
#include <QToolTip>

namespace updraft::fleet_ui {

using fleet::FieldType;
using fleet::RuleSchema;
using fleet::Token;

namespace {

bool isUnitWord(const std::string &w)
{
    for (const fleet::Unit &u : RuleSchema::sizeUnits()) if (u.name == w) return true;
    for (const fleet::Unit &u : RuleSchema::durationUnits()) if (u.name == w) return true;
    return false;
}

// Splits "product.acme.installed" into object / name / field spans, each coloured on its own.
void pathSpans(const Token &t, QList<RuleSpan> *out)
{
    const std::vector<std::string> parts = base::Text::split(t.text, '.');   // word tokens are ASCII, so sizes are UTF-16 units too
    const auto object = std::find_if(RuleSchema::objects().cbegin(), RuleSchema::objects().cend(), [&](const fleet::ObjectDef &o) { return o.name == parts.front(); });
    if (object == RuleSchema::objects().cend()) { out->append({t.offset, t.length, RuleToken::Plain}); return; }
    int at = t.offset;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const bool last = i == parts.size() - 1;
        const RuleToken kind = i == 0 ? RuleToken::Object : (object->keyed && !last) ? RuleToken::Name : RuleToken::Field;
        if (!parts[i].empty()) out->append({at, int(parts[i].size()), kind});
        at += int(parts[i].size());
        if (!last) { out->append({at, 1, RuleToken::Punct}); ++at; }
    }
}

} // namespace

// ---- highlighter -------------------------------------------------------------------------------------------------

RuleHighlighter::RuleHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc)
{
    // The document's own revision counter only moves while undo is on; this one always does.
    // The highlighter reacts to a change before the document finishes announcing it, so the first pass can see old results;
    // once the change is complete, parse again and repaint the whole (small) document.
    connect(doc, &QTextDocument::contentsChanged, this, [this] {
        m_stale = true;
        if (m_repainting) return;
        m_repainting = true;
        rehighlight();
        m_repainting = false;
    });
}

QList<RuleSpan> RuleHighlighter::classify(const QString &text)
{
    const std::vector<Token> tokens = fleet::RuleLanguage::tokenize(text.toStdString());
    QList<RuleSpan> out;
    const std::vector<std::string> keywords = RuleSchema::keywords();
    for (size_t i = 0; i < tokens.size(); ++i) {
        const Token &t = tokens[i];
        switch (t.kind) {
        case Token::Comment: out.append({t.offset, t.length, RuleToken::Comment}); break;
        case Token::String: out.append({t.offset, t.length, RuleToken::String}); break;
        case Token::Number: out.append({t.offset, t.length, RuleToken::Number}); break;
        case Token::Version: out.append({t.offset, t.length, RuleToken::Version}); break;
        case Token::Op: out.append({t.offset, t.length, RuleToken::Operator}); break;
        case Token::LParen: case Token::RParen: case Token::Colon: out.append({t.offset, t.length, RuleToken::Punct}); break;
        case Token::Error: break;
        case Token::Word:
            if (t.text == "contains" || t.text == "startswith") out.append({t.offset, t.length, RuleToken::Operator});
            else if (std::find(keywords.begin(), keywords.end(), t.text) != keywords.end()) out.append({t.offset, t.length, RuleToken::Keyword});
            else if (i > 0 && tokens[i - 1].kind == Token::Number && tokens[i - 1].offset + tokens[i - 1].length + 1 >= t.offset && isUnitWord(t.text)) out.append({t.offset, t.length, RuleToken::Unit});
            else pathSpans(t, &out);
            break;
        }
    }
    return out;
}

QPalette RuleHighlighter::palette() const { return m_dark ? QPalette(*m_dark ? QColor(0x10, 0x18, 0x27) : QColor(Qt::white)) : QApplication::palette(); }

void RuleHighlighter::setDark(bool dark)
{
    if (m_dark == dark) return;
    m_dark = dark;
    rehighlight();
}

QTextCharFormat RuleHighlighter::formatFor(RuleToken kind) const
{
    const bool dark = ui_style::isDark(palette());
    struct C { const char *light, *dark; bool bold, italic; };
    static const QMap<RuleToken, C> table = {
        {RuleToken::Keyword, {"#8b3fc4", "#c792ea", true, false}},  {RuleToken::Object, {"#1d4ed8", "#82aaff", false, false}},
        {RuleToken::Name, {"#a16207", "#e5c07b", false, true}},      {RuleToken::Field, {"#0f766e", "#5eead4", false, false}},
        {RuleToken::Operator, {"#c2410c", "#f78c6c", true, false}},  {RuleToken::Number, {"#b45309", "#f6c177", false, false}},
        {RuleToken::Unit, {"#b45309", "#f6c177", true, false}},      {RuleToken::String, {"#15803d", "#86d98f", false, false}},
        {RuleToken::Version, {"#b45309", "#f6c177", false, false}},  {RuleToken::Comment, {"#6b7280", "#8b93a1", false, true}},
        {RuleToken::Punct, {"#6b7280", "#9aa3b2", false, false}},
    };
    QTextCharFormat f;
    const auto it = table.constFind(kind);
    if (it == table.constEnd()) return f;
    f.setForeground(QColor(QLatin1String(dark ? it->dark : it->light)));
    if (it->bold) f.setFontWeight(QFont::DemiBold);
    f.setFontItalic(it->italic);
    return f;
}

void RuleHighlighter::analyze()
{
    if (!m_stale) return;
    m_stale = false;
    const QString text = document()->toPlainText();
    m_spans = classify(text);
    if (!m_conditionOnly) m_errors = fleet::RuleLanguage::parse(text.toStdString()).errors;
    else m_errors = text.trimmed().isEmpty() ? std::vector<fleet::Diagnostic>() : fleet::RuleLanguage::parseCondition(text.toStdString()).errors;
}

void RuleHighlighter::setConditionOnly()
{
    m_conditionOnly = true;
    m_stale = true;
}

const std::vector<fleet::Diagnostic> &RuleHighlighter::diagnostics()
{
    analyze();
    return m_errors;
}

void RuleHighlighter::highlightBlock(const QString &line)
{
    analyze();
    const int base = currentBlock().position(), end = base + int(line.size());
    for (const RuleSpan &s : m_spans) {
        if (s.offset + s.length <= base || s.offset >= end) continue;
        const int from = std::max(s.offset, base), to = std::min(s.offset + s.length, end);
        setFormat(from - base, to - from, formatFor(s.kind));
    }
    const auto style = m_dark ? QTextCharFormat::SingleUnderline : QTextCharFormat::WaveUnderline;   // Qt Quick draws no waves
    const QColor danger = ui_style::toneColor(ui_style::Tone::Danger, palette());
    for (const fleet::Diagnostic &d : m_errors) {
        const int from = std::max(d.offset, base), to = std::min(d.offset + d.length, end);
        for (int i = from; i < to; ++i) {                       // keep the token colour, add the wavy underline
            QTextCharFormat f = format(i - base);
            f.setUnderlineStyle(style);
            f.setUnderlineColor(danger);
            setFormat(i - base, 1, f);
        }
        if (from == to && d.offset >= base && d.offset <= end && line.size() > 0) {   // an error at the very end: mark the last character
            QTextCharFormat f = format(int(line.size()) - 1);
            f.setUnderlineStyle(style);
            f.setUnderlineColor(danger);
            setFormat(int(line.size()) - 1, 1, f);
        }
    }
}

// ---- text edit ---------------------------------------------------------------------------------------------------

RuleTextEdit::RuleTextEdit(QWidget *parent)
    : QPlainTextEdit(parent), m_highlighter(new RuleHighlighter(document())), m_completer(new QCompleter(new QStringListModel(this), this))
{
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSizeF(font().pointSizeF());
    setFont(mono);
    setTabChangesFocus(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setAccessibleName(QStringLiteral("Rule text"));
    setPlaceholderText(QStringLiteral("rule disk-space \"10 GB free\": disk.free >= 10 GB"));
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    connect(m_completer, qOverload<const QString &>(&QCompleter::activated), this, &RuleTextEdit::insertCompletion);
}

void RuleTextEdit::setConditionOnly()
{
    m_conditionOnly = true;
    m_highlighter->setConditionOnly();
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFixedHeight(QFontMetrics(font()).lineSpacing() + 2 * int(document()->documentMargin()) + 2 * frameWidth() + 2);
}

void RuleTextEdit::insertFromMimeData(const QMimeData *source)
{
    if (!m_conditionOnly) return QPlainTextEdit::insertFromMimeData(source);
    if (source->hasText()) insertPlainText(source->text().simplified());
}

QString RuleTextEdit::problemSummary() const
{
    const auto &errs = m_highlighter->diagnostics();
    if (errs.empty()) return {};
    const fleet::Diagnostic &d = errs.front();
    if (m_conditionOnly) return QStringLiteral("Column %1: %2").arg(d.column).arg(QString::fromStdString(d.message));
    return QStringLiteral("Line %1, column %2: %3").arg(d.line).arg(d.column).arg(QString::fromStdString(d.message)) + (errs.size() > 1 ? QStringLiteral(" (and %1 more)").arg(errs.size() - 1) : QString());
}

void RuleTextEdit::showCompletions(bool force)
{
    const QString before = toPlainText().left(textCursor().position());
    const fleet::Completion c = m_conditionOnly ? fleet::RuleCompletion::inCondition(before.toStdString()) : fleet::RuleCompletion::at(before.toStdString());
    if (c.items.empty() || (!force && c.prefixLength == 0)) { m_completer->popup()->hide(); return; }
    m_prefixLength = c.prefixLength;
    static_cast<QStringListModel *>(m_completer->model())->setStringList(QtText::fromStd(c.items));
    m_completer->setCompletionPrefix(before.right(c.prefixLength));
    m_completer->popup()->setCurrentIndex(m_completer->completionModel()->index(0, 0));
    QRect r = cursorRect();
    r.setWidth(m_completer->popup()->sizeHintForColumn(0) + m_completer->popup()->verticalScrollBar()->sizeHint().width());
    m_completer->complete(r);
}

void RuleTextEdit::insertCompletion(const QString &item)
{
    QTextCursor c = textCursor();
    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, m_prefixLength);
    c.insertText(item);
    setTextCursor(c);
}

void RuleTextEdit::keyPressEvent(QKeyEvent *e)
{
    if (m_completer->popup()->isVisible()) {
        switch (e->key()) {
        case Qt::Key_Enter: case Qt::Key_Return: case Qt::Key_Tab: case Qt::Key_Escape: case Qt::Key_Backtab: e->ignore(); return;   // the popup takes these
        default: break;
        }
    }
    const bool ctrlSpace = e->key() == Qt::Key_Space && (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier));
    if (ctrlSpace) { showCompletions(true); return; }
    if (m_conditionOnly && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) { emit submitted(); return; }
    QPlainTextEdit::keyPressEvent(e);
    if (!e->text().isEmpty() && (e->text().at(0).isLetterOrNumber() || e->text().at(0) == u'.')) showCompletions(false);
    else if (m_completer->popup()->isVisible()) m_completer->popup()->hide();
}

bool RuleTextEdit::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        const auto *he = static_cast<QHelpEvent *>(e);
        const int pos = cursorForPosition(he->pos()).position();
        for (const fleet::Diagnostic &d : m_highlighter->diagnostics())
            if (pos >= d.offset && pos <= d.offset + d.length) { QToolTip::showText(he->globalPos(), QString::fromStdString(d.message), this); return true; }
        QToolTip::hideText();
        return true;
    }
    return QPlainTextEdit::event(e);
}

} // namespace updraft::fleet_ui

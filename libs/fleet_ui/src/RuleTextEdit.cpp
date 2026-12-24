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

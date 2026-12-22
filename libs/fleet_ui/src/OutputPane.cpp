#include "updraft/fleet_ui/OutputPane.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QFontDatabase>
#include <QJsonObject>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>

namespace updraft::fleet_ui {

OutputPane::OutputPane(const QString &accessibleName, QWidget *parent) : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setAccessibleName(accessibleName);
}

void OutputPane::reset()
{
    m_chunks = {};
    clear();
}

void OutputPane::append(const QJsonArray &chunks)
{
    for (const QJsonValue &c : chunks) m_chunks.append(c);
    render(chunks);
}

void OutputPane::changeEvent(QEvent *e)
{
    QPlainTextEdit::changeEvent(e);
    if (e->type() != QEvent::PaletteChange || m_chunks.isEmpty()) return;
    clear();
    render(m_chunks);
}

void OutputPane::render(const QJsonArray &chunks)
{
    QScrollBar *bar = verticalScrollBar();
    const bool atEnd = bar->value() == bar->maximum();
    QTextCursor cur(document());
    cur.movePosition(QTextCursor::End);
    QTextCharFormat out, err;
    err.setForeground(ui_style::toneColor(ui_style::Tone::Warning, palette()));
    for (const QJsonValue &v : chunks) {
        const QJsonObject c = v.toObject();
        if (c.value(u"stream").toString() == u"file") continue;   // sealed files, not text
        cur.insertText(c.value(u"data").toString(), c.value(u"stream").toString() == u"err" ? err : out);
    }
    if (atEnd) bar->setValue(bar->maximum());
}

} // namespace updraft::fleet_ui

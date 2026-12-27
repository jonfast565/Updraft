// +--------------------------------------------------------------------------------------------------+
// | File:        ProblemMarks.h                                                                      |
// | Description: Waves under what is wrong, over the text.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/Export.h"
#include "updraft/code_edit/ScriptDocument.h"

#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QTextDocument>
#include <QtQml/qqmlregistration.h>
#include <QColor>
#include <QPainter>

namespace updraft::code_edit
{

// Waves under what is wrong, over the text.
class UPDRAFT_CODE_EDIT_EXPORT ProblemMarks : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(updraft::code_edit::ScriptDocument* script READ script WRITE setScript NOTIFY changed FINAL)
    Q_PROPERTY(QPointF offset MEMBER m_offset NOTIFY changed FINAL) // how far the text is scrolled
    Q_PROPERTY(QColor error MEMBER m_error NOTIFY changed FINAL)
    Q_PROPERTY(QColor warning MEMBER m_warning NOTIFY changed FINAL)
public:
    explicit ProblemMarks(QQuickItem* parent = nullptr);

    ScriptDocument* script() const { return m_script; }

    void setScript(ScriptDocument* s);
    void paint(QPainter* p) override;
signals:
    void changed();

private:
    ScriptDocument* m_script = nullptr;
    QPointF m_offset;
    QColor m_error;
    QColor m_warning;
};

} // namespace updraft::code_edit

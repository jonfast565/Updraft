// +--------------------------------------------------------------------------------------------------+
// | File:        LineNumbers.h                                                                       |
// | Description: The numbers beside it, for the lines that are in sight.                             |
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
#include <QFont>
#include <QPainter>

namespace updraft::code_edit
{

// The numbers beside it, for the lines that are in sight.
class UPDRAFT_CODE_EDIT_EXPORT LineNumbers : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(updraft::code_edit::ScriptDocument* script READ script WRITE setScript NOTIFY changed FINAL)
    Q_PROPERTY(double offset MEMBER m_offset NOTIFY changed FINAL) // how far the text is scrolled
    Q_PROPERTY(QFont font MEMBER m_font NOTIFY changed FINAL)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed FINAL)
    Q_PROPERTY(QColor strong MEMBER m_strong NOTIFY changed FINAL) // of the cursor's line
    Q_PROPERTY(QColor wrong MEMBER m_wrong NOTIFY changed FINAL)   // the bar at a line with a problem
public:
    explicit LineNumbers(QQuickItem* parent = nullptr);

    ScriptDocument* script() const { return m_script; }

    void setScript(ScriptDocument* s);
    void paint(QPainter* p) override;
signals:
    void changed();

private:
    int firstAt(double y) const;
    ScriptDocument* m_script = nullptr;
    double m_offset = 0;
    QFont m_font;
    QColor m_color;
    QColor m_strong;
    QColor m_wrong;
};

} // namespace updraft::code_edit

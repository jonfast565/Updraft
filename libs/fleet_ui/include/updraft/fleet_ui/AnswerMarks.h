// +--------------------------------------------------------------------------------------------------+
// | File:        AnswerMarks.h                                                                       |
// | Description: Underlines words in a text area: the placeholders that nothing fills in.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QColor>
#include <QPointer>
#include <QQuickTextDocument>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// Underlines words in a text area: the placeholders that nothing fills in.
class UPDRAFT_FLEET_UI_EXPORT AnswerMarks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument* document READ document WRITE setDocument NOTIFY changed FINAL)
    Q_PROPERTY(QStringList words READ words WRITE setWords NOTIFY changed FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed FINAL)
public:
    explicit AnswerMarks(QObject* parent = nullptr);
    ~AnswerMarks() override;

    QQuickTextDocument* document() const { return m_document; }

    void setDocument(QQuickTextDocument* d);

    QStringList words() const { return m_words; }

    void setWords(const QStringList& words);

    QColor color() const { return m_color; }

    void setColor(const QColor& c);

signals:
    void changed();

private:
    class Marker;
    void mark();
    void show();
    bool m_waiting = false;
    QQuickTextDocument* m_document = nullptr;
    QStringList m_words;
    QColor m_color;
    QPointer<Marker> m_marker; // the document's own
};

} // namespace updraft::fleet_ui

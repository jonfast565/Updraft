// +--------------------------------------------------------------------------------------------------+
// | File:        OutputDocument.h                                                                    |
// | Description: What a script or an installer printed, in a Qt Quick text: chunks as the server     |
// |              pages them ({seq, stream, data}).                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/AnsiText.h"
#include "updraft/fleet_forms/Export.h"

#include <QColor>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTextCursor>
#include <QTextDocument>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// What a script or an installer printed, in a Qt Quick text: chunks as the server pages them ({seq, stream, data}). It
// is put in as plain text, never as markup, with the colours the program gave it.
class UPDRAFT_FLEET_FORMS_EXPORT OutputDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* area READ area WRITE setArea NOTIFY changed FINAL)
    Q_PROPERTY(QJsonArray chunks READ chunks WRITE setChunks NOTIFY changed FINAL)    // all of them, so far
    Q_PROPERTY(QList<QColor> colors READ colors WRITE setColors NOTIFY changed FINAL) // the eight of a terminal
public:
    explicit OutputDocument(QObject* parent = nullptr)
        : QObject(parent)
    {}

    QQuickItem* area() const { return m_area; }

    void setArea(QQuickItem* area);

    QJsonArray chunks() const { return m_chunks; }

    void setChunks(const QJsonArray& chunks);

    QList<QColor> colors() const { return m_colors; }

    void setColors(const QList<QColor>& colors);
signals:
    void changed();
    void grew();

private:
    void write(qsizetype from);
    void rewrite();
    void put(QTextCursor* at, const AnsiText::Run& run) const;
    QPointer<QQuickItem> m_area;
    QPointer<QTextDocument> m_doc;
    QJsonArray m_chunks;
    QList<QColor> m_colors;
    // each has a style of its own
    AnsiText m_out;
    AnsiText m_err;
};

} // namespace updraft::fleet_ui

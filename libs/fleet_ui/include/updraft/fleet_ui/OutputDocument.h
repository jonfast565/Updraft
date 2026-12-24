#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QColor>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTextDocument>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

// What a script or an installer printed, in a Qt Quick text: chunks as the server pages them ({seq, stream, data}). It is
// put in as plain text, never as markup; what came on stderr has a colour of its own.
class UPDRAFT_FLEET_UI_EXPORT OutputDocument : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *area READ area WRITE setArea NOTIFY changed FINAL)
    Q_PROPERTY(QJsonArray chunks READ chunks WRITE setChunks NOTIFY changed FINAL)   // all of them, so far
    Q_PROPERTY(QColor error READ error WRITE setError NOTIFY changed FINAL)
public:
    explicit OutputDocument(QObject *parent = nullptr) : QObject(parent) {}
    QQuickItem *area() const { return m_area; }
    void setArea(QQuickItem *area);
    QJsonArray chunks() const { return m_chunks; }
    void setChunks(const QJsonArray &chunks);
    QColor error() const { return m_error; }
    void setError(const QColor &c);
signals:
    void changed();
    void grew();
private:
    void write(qsizetype from);
    void rewrite();
    QPointer<QQuickItem> m_area;
    QPointer<QTextDocument> m_doc;
    QJsonArray m_chunks;
    QColor m_error;
};

} // namespace updraft::fleet_ui

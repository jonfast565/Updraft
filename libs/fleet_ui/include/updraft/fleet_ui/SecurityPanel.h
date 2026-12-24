#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QList>

namespace updraft::fleet_ui {

// What one machine reports about its protection settings (agents with report.posture), each fact in words. It shows what
// was reported and never judges it: that is what compliance rules are for.
class UPDRAFT_FLEET_UI_EXPORT SecurityPanel : public QFrame {
    Q_OBJECT
public:
    explicit SecurityPanel(QWidget *parent = nullptr);
    void clear();
    void setFacts(const QJsonObject &facts);   // the "facts" of GET /admin/machines/<id>
    bool hasData() const { return m_hasFacts; }
    QLabel *note() const { return m_note; }
    QLabel *valueLabel(const QString &fact) const;   // null for a fact the panel does not show

    // What to say about this machine, in order: a name and its value. Empty when it reports none of it.
    static QList<std::pair<QString, QString>> described(const QJsonObject &facts);
    // "On", "3 waiting", "Unknown (no permission)", "Not reported".
    static QString describe(const QString &fact, const QJsonObject &facts);
    static QString namesText(const QString &names);

private:
    static bool applies(const QString &fact, bool macOnly, const QJsonObject &facts);
    struct Row {
        QString fact;
        QLabel *name, *value;
        bool macOnly;
    };
    static QString unknownText(const QString &reason);
    static QString ageText(double seconds);
    QWidget *m_rows;
    QLabel *m_note;
    QList<Row> m_list;
    bool m_hasFacts = false;
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QStackedLayout>
#include <QTableWidget>
#include <QWidget>

namespace updraft::fleet_ui {

// Each rule with how many machines pass, fail or can't be checked; select one to see the failing machines and the
// evidence, then edit the rule or push to those machines.
class UPDRAFT_FLEET_UI_EXPORT CompliancePage : public QWidget {
    Q_OBJECT
public:
    explicit CompliancePage(QWidget *parent = nullptr);
    void setData(const QJsonObject &compliance);

    static double passRate(const QJsonObject &rule);                 // pass / (pass + fail + unknown), -1 with nothing to judge
    static QString rateText(const QJsonObject &rule);                // "75%" or "No data"
    // Rule list edits (pure, so the window and the tests share them). `why` says what was wrong when the result is null.
    static QJsonArray withRule(const QJsonArray &rules, const QJsonObject &rule, bool replace, QString *why);
    static QJsonArray withoutRule(const QJsonArray &rules, const QString &id);

    QTableWidget *rulesTable() const { return m_rules; }
    QTableWidget *failingTable() const { return m_failing; }
    QPushButton *addButton() const { return m_add; }
    QPushButton *editButton() const { return m_edit; }
    QPushButton *deleteButton() const { return m_delete; }
    QPushButton *fixButton() const { return m_fix; }
    QPushButton *copyButton() const { return m_copy; }
    QLabel *heading() const { return m_heading; }
    bool showingEmptyState() const { return m_stack->currentIndex() == 0; }

signals:
    void addRequested();
    void editRequested(const QString &id);
    void deleteRequested(const QString &id);
    void copyRequested();
    void fixRequested(const QStringList &machineIds);

private:
    void showSelected();
    QString selectedId() const;
    QStackedLayout *m_stack;
    QTableWidget *m_rules, *m_failing;
    QPushButton *m_add, *m_edit, *m_delete, *m_copy, *m_fix;
    QLabel *m_heading;
    QJsonArray m_data;
};

} // namespace updraft::fleet_ui

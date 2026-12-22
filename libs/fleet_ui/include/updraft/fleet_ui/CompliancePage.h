#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/Sparkline.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QStackedLayout>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// Each rule with how many machines pass, fail or can't be checked; select one to see the failing machines and the
// evidence, then edit the rule, push to those machines, or allow some of them to fail it for a while. Machines that may are
// listed below, and count neither as failing nor as compliant.
class UPDRAFT_FLEET_UI_EXPORT CompliancePage : public QWidget {
    Q_OBJECT
public:
    explicit CompliancePage(QWidget *parent = nullptr);
    void setData(const QJsonObject &compliance);
    void setRules(const QJsonArray &rules);          // which of them have a fix script

    static double passRate(const QJsonObject &rule);                 // pass / (pass + fail + unknown + excepted), -1 with nothing to judge
    static QString rateText(const QJsonObject &rule);                // "75%" or "No data"
    // The "days" of GET /admin/compliance/history as shares that pass, in percent.
    static QVector<Sparkline::Sample> historySamples(const QJsonArray &days);
    static Sparkline *historyLine(const QString &name);              // 0 to 100 %, by day, broken where days are missing
    void setHistory(const QString &rule, const QJsonArray &days);
    // Rule list edits (pure, so the window and the tests share them). `why` says what was wrong when the result is null.
    static QJsonArray withRule(const QJsonArray &rules, const QJsonObject &rule, bool replace, QString *why);
    static QJsonArray withoutRule(const QJsonArray &rules, const QString &id);

    QTableWidget *rulesTable() const { return m_rules; }
    QTableWidget *failingTable() const { return m_failing; }
    QPushButton *addButton() const { return m_add; }
    QPushButton *editButton() const { return m_edit; }
    QPushButton *deleteButton() const { return m_delete; }
    QPushButton *fixButton() const { return m_fix; }
    QPushButton *runFixButton() const { return m_runFix; }
    QPushButton *copyButton() const { return m_copy; }
    QPushButton *exportButton() const { return m_export; }
    QTableWidget *exceptedTable() const { return m_excepted; }
    QPushButton *exceptButton() const { return m_except; }
    QPushButton *endExceptionButton() const { return m_end; }
    Sparkline *history() const { return m_history; }
    QLabel *heading() const { return m_heading; }
    bool showingEmptyState() const { return m_stack->currentIndex() == 0; }

signals:
    void addRequested();
    void editRequested(const QString &id);
    void deleteRequested(const QString &id);
    void copyRequested();
    void exportRequested();
    void fixRequested(const QStringList &machineIds);
    void runFixRequested(const QString &id, const QStringList &machineIds);
    void historyRequested(const QString &id);
    void exceptRequested(const QString &id, const QStringList &machineIds);
    void endExceptionRequested(const QString &id, const QStringList &machineIds);

private:
    void buildExceptions(QVBoxLayout *into);
    void showSelected();
    void showExcepted(const QJsonArray &machines);
    static void addRow(QTableWidget *t, const QJsonObject &machine, const QStringList &texts);
    static QStringList chosenIn(const QTableWidget *t);
    static void choose(QTableWidget *t, const QStringList &ids);
    void enableActions();
    QString selectedId() const;
    QStringList failingIds() const;                  // of the selected rule; a machine that can't tell is not one
    QStringList failingOrChosen() const;             // the selected ones, or all of them when none is
    QStackedLayout *m_stack;
    QTableWidget *m_rules, *m_failing;
    QPushButton *m_add, *m_edit, *m_delete, *m_copy, *m_fix, *m_runFix;
    QLabel *m_heading;
    QPushButton *m_export = new QPushButton(QStringLiteral("Export…"));
    QWidget *m_exceptions = new QWidget;   // hidden when the rule has none
    QTableWidget *m_excepted = new QTableWidget(0, 3);
    QPushButton *m_except = new QPushButton(QStringLiteral("Except…")), *m_end = new QPushButton(QStringLiteral("End exception"));
    Sparkline *m_history = historyLine(QStringLiteral("Compliance with this rule"));   // hidden until two days are known
    QJsonArray m_data;
    QStringList m_fixable;
    QString m_shown;   // the rule whose machines are listed
};

} // namespace updraft::fleet_ui

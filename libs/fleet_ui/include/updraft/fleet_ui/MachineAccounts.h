#pragma once
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/RowsModel.h"
#include "updraft/model/AccountReport.h"

#include <QJsonObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

// The local accounts of a machine that reports them, the one that is chosen, and what can be done with it. The machine decides in the end:
// what it would refuse by its last report is refused here, with the same words.
class UPDRAFT_FLEET_UI_EXPORT MachineAccounts : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineDetail")
    Q_PROPERTY(updraft::quick_style::RowsModel *rows READ rows CONSTANT FINAL)   // name, line, end, ticked
    Q_PROPERTY(bool told READ told NOTIFY changed FINAL)                      // the machine reports them
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)                   // why there are none, or not all
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL)              // [{op, text, on, why}]
public:
    explicit MachineAccounts(ConsoleCore *core, QObject *parent = nullptr);
    void show(const QString &machine, const QJsonObject &report);
    RowsModel *rows() { return &m_rows; }
    bool told() const { return m_report.has_value(); }
    QString note() const;
    QVariantList acts() const;
    static std::optional<AccountReport> read(const QJsonObject &report);      // none for {}
    static QString said(const std::string &refusal);                          // a sentence, "" for ""
    static QString lockNote();                                                // what locking does not do

    Q_INVOKABLE void choose(const QString &name);
    Q_INVOKABLE void act(const QString &op);

signals:
    void changed();

private:
    void rebuild();
    QString refusal(const fleet::AccountChange &c) const;                     // a sentence, "" = it may
    ConsoleCore *m_core;
    QString m_machine, m_chosen;
    std::optional<AccountReport> m_report;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui

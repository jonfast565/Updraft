// +--------------------------------------------------------------------------------------------------+
// | File:        LocalAccountForm.h                                                                  |
// | Description: One local account of the machines: lock or unlock it, give or take administrator    |
// |              rights.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/HowLong.h"
#include "updraft/fleet_forms/SendForm.h"
#include "updraft/fleet_ui/Export.h"

#include <QJsonObject>
#include <QSet>
#include <QString>

namespace updraft::fleet_ui
{

// One local account of the machines: lock or unlock it, give or take administrator rights.
class UPDRAFT_FLEET_UI_EXPORT LocalAccountForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QStringList ops READ ops CONSTANT FINAL)
    Q_PROPERTY(int op READ op WRITE setOp NOTIFY changed FINAL) // into ops
    Q_PROPERTY(QStringList names READ names NOTIFY changed
                   FINAL) // reported by some machine, then "Another name…" if one reports none
    Q_PROPERTY(int chosen READ chosen WRITE setChosen NOTIFY changed FINAL) // into names, -1 = none yet
    Q_PROPERTY(bool typing READ typing NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL) // once something is typed
    Q_PROPERTY(QString nameHint READ nameHint NOTIFY changed FINAL)
    Q_PROPERTY(bool timed READ timed NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::HowLong* howLong READ howLong CONSTANT FINAL)
public:
    explicit LocalAccountForm(QObject* parent = nullptr);
    void use(const fleet::AccountChange& change);

    bool timed() const { return m_change.op == fleet::AccountChange::Op::Admin; }

    HowLong* howLong() { return &m_howLong; }

    void setMachines(const QJsonArray& machines) override;
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList cautions() const override;
    QString refusal(const QJsonObject& machine) const override;
    BuiltCommand build(const Order& o) const override;
    QStringList ops() const;
    QStringList names() const;
    int chosen() const;
    void setChosen(int at);

    bool typing() const { return m_known.isEmpty() || m_other; }

    QString nameHint() const;

    int op() const { return int(m_change.op); }

    void setOp(int op);

    QString name() const { return QString::fromStdString(m_change.name); }

    void setName(const QString& n);
    QString nameProblem() const;

private:
    fleet::AccountChange change() const;                           // with its time
    void learn(const QJsonObject& accounts, QSet<QString>* names); // what one machine reports
    fleet::AccountChange m_change;
    HowLong m_howLong{ HowLong::Ends::OrNever };
    QStringList m_known;
    // a machine reports none; a name is typed for it
    bool m_untold = false;
    bool m_other = false;
};

} // namespace updraft::fleet_ui

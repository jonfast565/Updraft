// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesForm.h                                                                      |
// | Description: The machines' own packages and the operating system's updates.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SendForm.h"

#include <QString>

namespace updraft::fleet_ui
{

// The machines' own packages and the operating system's updates.
class UPDRAFT_FLEET_FORMS_EXPORT PackagesForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QStringList ops READ ops CONSTANT FINAL)
    Q_PROPERTY(int op READ op WRITE setOp NOTIFY changed FINAL) // into ops
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(bool takesNames READ takesNames NOTIFY changed FINAL)
    Q_PROPERTY(bool takesKbs READ takesKbs NOTIFY changed FINAL)
    Q_PROPERTY(bool takesDay READ takesDay NOTIFY changed FINAL)
    Q_PROPERTY(QString day READ day WRITE setDay NOTIFY changed FINAL)
    Q_PROPERTY(QString dayProblem READ dayProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::PickModel* names READ names CONSTANT FINAL)
public:
    explicit PackagesForm(QObject* parent = nullptr);
    void setMachines(const QJsonArray& machines) override;
    void begin() override;
    void use(const fleet::Packages& p);
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList cautions() const override;
    QStringList losses() const override;
    QString refusal(const QJsonObject& machine) const override;
    BuiltCommand build(const Order& o) const override;

    QStringList ops() const;

    int op() const { return m_op; }

    void setOp(int op);
    QString about() const;

    bool takesNames() const { return fleet::Packages::takesNames(chosen()); }

    bool takesKbs() const { return fleet::Packages::takesKbs(chosen()); }

    bool takesDay() const { return chosen() == fleet::Packages::Op::HoldUpdates; }

    QString day() const { return m_day; }

    void setDay(const QString& d);
    QString dayProblem() const;

    PickModel* names() { return &m_names; }

private:
    struct Choice
    {
        fleet::Packages::Op op;
        const char* text;
        const char* about;
    };

    static const QList<Choice>& choices();

    fleet::Packages::Op chosen() const { return choices()[m_op].op; }

    fleet::Packages packages() const;
    QString nameProblem(const QString& typed) const;
    QJsonArray m_machines;
    PickModel m_names;
    QString m_day;
    int m_op = 0;
};

} // namespace updraft::fleet_ui

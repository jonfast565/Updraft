// +--------------------------------------------------------------------------------------------------+
// | File:        VmListForm.h                                                                        |
// | Description: What a VM host does to its virtual machines: a list of operations, each with only   |
// |              its own fields.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/VmsFile.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RecordForm.h"
#include "updraft/fleet_forms/Records.h"

namespace updraft::fleet_ui
{

// What a VM host does to its virtual machines: a list of operations, each with only its own fields.
class UPDRAFT_FLEET_FORMS_EXPORT VmListForm : public RecordForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(QString loss READ loss NOTIFY changed FINAL) // what the chosen entry loses; "" for nothing
public:
    explicit VmListForm(QObject* parent = nullptr);

    void setMachines(const QJsonArray& machines) override;
    void begin() override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList losses() const override;

    int validMinutes() const override
    {
        return losses().isEmpty() ? 24 * 60 : 60;
    } // later, more would be lost than was agreed to

    QString refusal(const QJsonObject& machine) const override;
    BuiltCommand build(const Order& o) const override;
    QString loss() const;

    QString record() const override { return m_all.count() == 0 ? QString() : QString::number(m_all.chosen()); }

    QVariantMap values() const override;
    QVariantMap labels() const override;
    QVariantMap choices() const override;
    QVariantMap offers() const override;

    QString listName() const override { return tr("Virtual machines"); }

    QString whyNotAdd() const override;

    static QString hypervisorName(const std::string& hypervisor);
    static QString opName(fleet::VmEntry::Op op);

protected:
    QList<Row> list() const override;
    fleet::FieldProblems check(int index) const override;

    QString valueOf(int index, const QString& field) const override
    {
        return valuesOf(m_all.items()[index].entry).value(field).toString();
    }

    void put(const QString& field, const QVariant& value) override;

    void pick(int id) override { m_all.choose(id); }

    void addNew() override;
    void addCopy() override;
    void drop() override;

    void takeBack() override { m_all.restore(); }

    QString read(const QString& path) override;

    std::string text() const override { return fleet::VmsFile::text(vms()); }

    int count() const override { return m_all.count(); }

private:
    using Op = fleet::VmEntry::Op;

    // an entry with what other choices would need, and numbers as typed
    struct Draft
    {
        fleet::VmEntry e;
        std::string from = "spec"; // spec, image, template, copy_of or from_vm
        std::string arch;
        std::string guest = "debian";
        QString cpus = QStringLiteral("2");
        QString memory = QStringLiteral("2048");
        QString disk = QStringLiteral("20");
    };

    static QString q(const std::string& s);

    static Draft draftOf(const fleet::VmEntry& e);
    static fleet::VmEntry entryOf(const Draft& d);
    static QVariantMap valuesOf(const Draft& d);
    static std::vector<std::string> bootsOf(const Draft& d);
    QStringList othersOn(const std::string& hypervisor) const;
    static QStringList othersIn(const QJsonObject& facts, const std::string& hypervisor); // on one host

    static QVariantList listed(const std::vector<std::string>& all); // as choices
    static QVariantList sources(const std::string& hypervisor);      // what a new one can be made from

    static bool hasSpec(const Draft& d) { return d.from == "spec" || d.from == "image"; }

    static void putSpec(Draft& draft, const QString& field, const QString& text);
    static void settle(Draft& d); // after a choice, what else can no longer be
    static void raise(QString* number, int least);
    static QString lossOf(const fleet::VmEntry& e);
    fleet::Vms vms() const;
    Records<Draft> m_all;
    QJsonArray m_machines;
};

} // namespace updraft::fleet_ui

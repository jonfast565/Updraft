// +--------------------------------------------------------------------------------------------------+
// | File:        SortingForm.h                                                                       |
// | Description: One thing that sorts: a category or a collection of software, a category of         |
// |              machines with its values, or a smart group.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/CatalogStore.h"
#include "updraft/catalog_ui/Export.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet_forms/RowsModel.h"

namespace updraft::fleet_ui
{

// One thing that sorts: a category or a collection of software, a category of machines with its values, or a smart
// group. Only the name is asked for; the id is made from it once and stays, because rules, settings and packages go by
// it.
class UPDRAFT_CATALOG_UI_EXPORT SortingForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SortingDesk")
    Q_PROPERTY(int kind READ kind NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList parents READ parents NOTIFY changed FINAL) // the first is none
    Q_PROPERTY(int parent READ parentAt WRITE setParentAt NOTIFY changed FINAL)
    Q_PROPERTY(QString parentProblem READ parentProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary WRITE setSummary NOTIFY changed FINAL)
    Q_PROPERTY(QString summaryProblem READ summaryProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::PickModel* packages READ packages CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* values READ values CONSTANT
                   FINAL)                                          // name, note, whyNot (it can't be taken out)
    Q_PROPERTY(QVariantList loose READ loose NOTIFY changed FINAL) // [{id, text}]: tags that would be a value of it
    Q_PROPERTY(QString where READ where WRITE setWhere NOTIFY changed FINAL)
    Q_PROPERTY(QString whereProblem READ whereProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
public:
    enum Kind
    {
        Software,
        Collection,
        Machines,
        Smart
    };
    Q_ENUM(Kind)
    SortingForm(ConsoleCore* core, CatalogStore* store, QObject* parent = nullptr);
    void begin(Kind kind, const QString& id = {}); // no id: a new one

    int kind() const { return m_kind; }

    bool existing() const { return !m_id.isEmpty(); }

    QString title() const;

    QString name() const { return m_name; }

    void setName(const QString& n)
    {
        m_name = n;
        touched();
    }

    QString nameProblem() const;
    QStringList parents() const;
    int parentAt() const;
    void setParentAt(int at);
    QString parentProblem() const;

    QString summary() const { return m_summary; }

    void setSummary(const QString& s)
    {
        m_summary = s;
        touched();
    }

    QString summaryProblem() const;

    PickModel* packages() { return &m_packages; }

    RowsModel* values() { return &m_rows; }

    QVariantList loose() const;

    QString where() const { return m_where; }

    void setWhere(const QString& w);
    QString whereProblem() const;
    QString verb() const;
    QString whyNot() const;

    QString refused() const { return m_refused; }

    static QString whyNot(ConsoleCore* core, const CatalogStore* store,
                          Kind kind); // this person can't change this kind

    Q_INVOKABLE QString valueProblem(const QString& name) const; // of one that is typed
    Q_INVOKABLE bool addValue(const QString& name);
    Q_INVOKABLE void takeLoose(const QString& id);
    Q_INVOKABLE void renameValue(const QString& id, const QString& name);
    Q_INVOKABLE void removeValue(const QString& id);
    Q_INVOKABLE void save();

    Q_INVOKABLE void close() { ++m_turn; }

signals:
    void changed();
    void asked();
    void finished(const QString& key); // "machines:role"

private:
    using Category = fleet::MachineCategories::Category;

    static QString q(const std::string& s);

    void touched();
    void showValues();
    void fill();
    QString freshId() const; // from the name, and not taken
    bool taken(const QString& id) const;
    Category category() const;
    base::Json machineList(std::string* why) const; // all categories, this one as it is here
    base::Json groupList(std::string* why) const;
    CatalogStore::Edit edit() const;
    ConsoleCore* m_core;
    CatalogStore* m_store;
    PickModel m_packages;
    RowsModel m_rows;
    std::vector<fleet::MachineCategories::Value> m_values;
    QString m_id;
    QString m_name;
    QString m_parent;
    QString m_summary;
    QString m_where;
    QString m_refused;
    QString m_before;
    Kind m_kind = Software;
    int m_turn = 0;
    QString state() const; // all of it, to see whether something is different
};

} // namespace updraft::fleet_ui

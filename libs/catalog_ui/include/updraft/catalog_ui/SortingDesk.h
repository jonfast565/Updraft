// +--------------------------------------------------------------------------------------------------+
// | File:        SortingDesk.h                                                                       |
// | Description: Everything that software and machines are sorted by, in one list: categories and    |
// |              collections of software, categories of machines, smart groups.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/Export.h"
#include "updraft/catalog_ui/SortingForm.h"
#include "updraft/fleet_forms/FleetSorting.h"

namespace updraft::fleet_ui
{

// Everything that software and machines are sorted by, in one list: categories and collections of software, categories
// of machines, smart groups.
class UPDRAFT_CATALOG_UI_EXPORT SortingDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SoftwareDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // group, text, line
    Q_PROPERTY(
        updraft::quick_style::RowsModel* holds READ holds CONSTANT FINAL) // text, line: what the chosen one has in it
    Q_PROPERTY(updraft::fleet_ui::SortingForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString kindText READ kindText NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(QString where READ where NOTIFY changed FINAL) // a smart group's condition
    Q_PROPERTY(QString holdsTitle READ holdsTitle NOTIFY changed FINAL)
    Q_PROPERTY(QString nothing READ nothing NOTIFY changed FINAL) // it has nothing in it
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotRemove READ whyNotRemove NOTIFY changed FINAL)
    Q_PROPERTY(bool showsMachines READ showsMachines NOTIFY changed FINAL)
    Q_PROPERTY(bool ordered READ ordered NOTIFY changed FINAL) // its place counts: later settings win
    Q_PROPERTY(bool canUp READ canUp NOTIFY changed FINAL)
    Q_PROPERTY(bool canDown READ canDown NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // in place of the list
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // half of it is missing, and why
public:
    enum State
    {
        Shown,
        Loading,
        Empty,
        Failed
    };
    Q_ENUM(State)
    SortingDesk(ConsoleCore* core, CatalogStore* store, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    RowsModel* list() { return &m_list; }

    RowsModel* holds() { return &m_holds; }

    SortingForm* form() { return &m_form; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& key);

    QString name() const { return m_name; }

    QString kindText() const;

    QString about() const { return m_about; }

    QString where() const { return m_where; }

    QString holdsTitle() const { return m_holdsTitle; }

    QString nothing() const { return m_nothing; }

    QString whyNot() const { return m_chosen.isEmpty() ? QString() : SortingForm::whyNot(m_core, m_store, kind()); }

    QString whyNotRemove() const;

    bool showsMachines() const { return kind() == SortingForm::Smart; }

    bool ordered() const { return kind() == SortingForm::Machines && m_core->sorting()->categories().all().size() > 1; }

    bool canUp() const { return ordered() && whyNot().isEmpty() && placeOf() > 0; }

    bool canDown() const
    {
        return ordered() && whyNot().isEmpty() && placeOf() + 1 < int(m_core->sorting()->categories().all().size());
    }

    int state() const;
    QString title() const;
    QString words() const;
    QString note() const;

    Q_INVOKABLE QString whyNotNew(int kind) const
    {
        return SortingForm::whyNot(m_core, m_store, SortingForm::Kind(kind));
    }

    Q_INVOKABLE void create(int kind) { m_form.begin(SortingForm::Kind(kind)); }

    Q_INVOKABLE void edit()
    {
        if (!m_chosen.isEmpty())
        {
            m_form.begin(kind(), id());
        }
    }

    Q_INVOKABLE void remove();
    Q_INVOKABLE void move(int by);
    Q_INVOKABLE void open(const QString& held); // what is in it: a package, or the machines of a value
    Q_INVOKABLE void showMachines();
    Q_INVOKABLE void retry();

signals:
    void changed();
    void packageWanted(const QString& id);
    void machinesWanted(const QString& category, const QString& tag); // "-": those without a value
    void smartGroupWanted(const QString& id);

private:
    static QString q(const std::string& s);
    static QString packages(int n);
    static QString machines(int n);

    SortingForm::Kind kind() const { return kindOf(m_chosen); }

    static SortingForm::Kind kindOf(const QString& key);

    QString id() const { return m_chosen.section(u':', 1); }

    int placeOf() const;
    void refresh();
    static QVariantMap row(const QString& key, const QString& group, const QString& text, const QString& line);
    QList<QVariantMap> softwareRows() const;
    QVariantMap categoryRow(const Catalog::Category& category, const QString& text) const;
    QList<QVariantMap> rowsUnder(const Catalog::Category& top) const;
    QList<QVariantMap> machineRows() const;
    void show();
    // Each shows what is chosen, and says whether it is one of its kind.
    bool showSoftware();
    bool showCollection();
    bool showCategory(); // of machines
    void showSmartGroup();
    QList<QVariantMap> valueRows(const fleet::MachineCategories::Category& category) const;
    static base::Json without(const base::Json& all, const std::string& id);
    void holdPackages(const std::vector<std::string>& ids);
    std::vector<std::string> packagesIn(const std::string& category) const; // and in those under it
    FleetSorting::Done said(const QString& done) const;
    ConsoleCore* m_core;
    CatalogStore* m_store;
    SortingForm m_form;
    RowsModel m_list;
    RowsModel m_holds;
    SureQuestion::Ask m_ask;
    QString m_chosen;
    QString m_saved; // chosen as it was saved, and not in the list yet
    QString m_name;
    QString m_about;
    QString m_where;
    QString m_holdsTitle;
    QString m_nothing;
};

} // namespace updraft::fleet_ui

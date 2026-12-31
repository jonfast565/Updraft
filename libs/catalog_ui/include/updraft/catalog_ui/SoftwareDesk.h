// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareDesk.h                                                                      |
// | Description: The Software page: the catalogue, what sorts it, what the machines report, and what |
// |              is put on them.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/AssignDesk.h"
#include "updraft/catalog_ui/CatalogDesk.h"
#include "updraft/catalog_ui/Export.h"
#include "updraft/catalog_ui/ProductList.h"
#include "updraft/catalog_ui/SortingDesk.h"
#include "updraft/fleet_forms/QtFleetClient.h"

namespace updraft::fleet_ui
{

// The Software page: the catalogue, what sorts it, what the machines report, and what is put on them. For what they
// report: which product is chosen, how its versions are spread over the fleet, and bringing the machines behind up to
// date.
class UPDRAFT_CATALOG_UI_EXPORT SoftwareDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int view READ view WRITE setView NOTIFY viewChanged FINAL)
    Q_PROPERTY(updraft::fleet_ui::CatalogDesk* catalog READ catalog CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SortingDesk* sorting READ sorting CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AssignDesk* assigned READ assigned CONSTANT FINAL)
    Q_PROPERTY(updraft::software_ui::SoftwareShelf* shelf READ shelf CONSTANT FINAL)
    Q_PROPERTY(
        updraft::quick_style::RowsModel* versions READ versions CONSTANT FINAL) // version, machines, share (of 1), note
    Q_PROPERTY(bool detail READ detail NOTIFY changed FINAL) // something is chosen in the view that is shown
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QImage picture READ picture NOTIFY changed FINAL)
    Q_PROPERTY(int hue READ hue NOTIFY changed FINAL)
    Q_PROPERTY(int glyph READ glyph NOTIFY changed FINAL)
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL)
    Q_PROPERTY(QString sendText READ sendText NOTIFY changed FINAL) // "Send to 12 behind…"
    Q_PROPERTY(QString vendor READ vendor NOTIFY changed FINAL)     // the vendor's own installer puts it there
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)     // the role doesn't allow sending
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL)      // it is in the catalogue, or that is not known
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    enum View
    {
        Catalogue,
        Categories,
        Installed,
        Assigned
    };
    Q_ENUM(View)
    explicit SoftwareDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setAsk(const SureQuestion::Ask& ask)
    {
        m_catalog.setAsk(ask);
        m_sorting.setAsk(ask);
        m_assigned.setAsk(ask);
    }

    void empty();                     // somebody else signs in
    void keepIn(QSettings* settings); // icons or list, on this computer

    void saveView(QSettings& to) const { to.setValue("software/page", m_view); }

    void restoreView(const QSettings& from) { setView(from.value("software/page", Catalogue).toInt()); }

    int view() const { return m_view; }

    void setView(int view);

    CatalogDesk* catalog() { return &m_catalog; }

    SortingDesk* sorting() { return &m_sorting; }

    AssignDesk* assigned() { return &m_assigned; }

    software_ui::SoftwareShelf* shelf() { return &m_shelf; }

    RowsModel* versions() { return &m_versions; }

    bool detail() const
    {
        return m_view == Categories || m_view == Assigned ||
               !(m_view == Catalogue ? m_catalog.chosen() : chosen()).isEmpty();
    }

    QString chosen() const { return m_shelf.current(); }

    QString name() const { return one().name; }

    QImage picture() const { return m_catalog.store()->pictures()->get(one().icon); }

    int hue() const { return software_ui::SoftwareShelf::hueOf(m_shelf.topOf(one().category)); }

    int glyph() const { return software_ui::SoftwareShelf::glyphOf(m_shelf.topOf(one().category)); }

    QString line() const { return chosen().isEmpty() ? QString() : lineOf(product()); }

    QString sendText() const;
    QString vendor() const;
    QString whyNot() const;

    bool offered() const
    {
        return !m_catalog.store()->known() || m_catalog.store()->catalog().find(chosen().toStdString());
    }

    QString problem() const { return m_core->client()->problem(); }

    Q_INVOKABLE void push();  // the newest version to those behind, or anything to nobody yet
    Q_INVOKABLE void offer(); // puts it into the catalogue
    Q_INVOKABLE void close(); // what is chosen

    static QString lineOf(const ProductList::Product& p);

signals:
    void changed();
    void viewChanged();

private:
    void refresh();
    void show();
    void showProducts();
    void showVersions(); // of the chosen product
    ProductList::Product product() const;
    CatalogDesk::Item one() const;
    ConsoleCore* m_core;
    CatalogDesk m_catalog;
    SortingDesk m_sorting;
    AssignDesk m_assigned;
    software_ui::SoftwareShelf m_shelf;
    QList<ProductList::Product> m_products;
    RowsModel m_versions;
    int m_view = Catalogue;
    bool m_got = false;
};

} // namespace updraft::fleet_ui

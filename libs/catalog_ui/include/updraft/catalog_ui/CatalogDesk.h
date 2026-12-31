// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogDesk.h                                                                       |
// | Description: The catalogue as the console shows it: its packages on a shelf, the chosen one in   |
// |              detail, and what can be done with it.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/Export.h"
#include "updraft/catalog_ui/PackageForm.h"
#include "updraft/catalog_ui/ProductList.h"
#include "updraft/catalog_ui/ReleaseLibrary.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/software_ui/SoftwareShelf.h"

namespace updraft::fleet_ui
{

// The catalogue as the console shows it: its packages on a shelf, the chosen one in detail, and what can be done with
// it.
class UPDRAFT_CATALOG_UI_EXPORT CatalogDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SoftwareDesk")
    Q_PROPERTY(updraft::software_ui::SoftwareShelf* shelf READ shelf CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::PackageForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QImage picture READ picture NOTIFY changed FINAL)
    Q_PROPERTY(int hue READ hue NOTIFY changed FINAL)
    Q_PROPERTY(int glyph READ glyph NOTIFY changed FINAL)
    Q_PROPERTY(QString publisher READ publisher NOTIFY changed FINAL)
    Q_PROPERTY(QString standing READ standing NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)
    Q_PROPERTY(QString description READ description NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)      // [{label, value}]
    Q_PROPERTY(QString repository READ repository NOTIFY changed FINAL) // the server fetches releases from it, "" = no
    Q_PROPERTY(QString releaseLine READ releaseLine NOTIFY changed FINAL) // where the newest one stands
    Q_PROPERTY(int releaseTone READ releaseTone NOTIFY changed FINAL)
    Q_PROPERTY(QString looked READ looked NOTIFY changed FINAL)
    Q_PROPERTY(bool checking READ checking NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotCheck READ whyNotCheck NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // it can't be changed
    Q_PROPERTY(QString whyNotSend READ whyNotSend NOTIFY changed FINAL)
    Q_PROPERTY(bool withdrawn READ withdrawn NOTIFY changed FINAL)
    Q_PROPERTY(QString notice READ notice NOTIFY changed FINAL) // machines don't take this catalogue, and why
    Q_PROPERTY(QString emptyTitle READ emptyTitle NOTIFY changed FINAL)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY changed FINAL)
    Q_PROPERTY(QString emptyAction READ emptyAction NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    explicit CatalogDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    CatalogStore* store() const { return m_store; }

    ReleaseLibrary* library() { return &m_library; }

    software_ui::SoftwareShelf* shelf() { return &m_shelf; }

    PackageForm* form() { return &m_form; }

    using Item = software_ui::SoftwareShelf::Item;
    Item item(const QString& product,
              const ProductList::Product* on) const; // as the catalogue knows it, and how many machines have it
    static QString machinesText(const ProductList::Product& p); // "4 machines", "3 of 4 behind"

    QString chosen() const { return m_shelf.current(); }

    QString name() const { return one().name; }

    QImage picture() const { return m_store->pictures()->get(one().icon); }

    int hue() const { return software_ui::SoftwareShelf::hueOf(m_shelf.topOf(one().category)); }

    int glyph() const { return software_ui::SoftwareShelf::glyphOf(m_shelf.topOf(one().category)); }

    QString publisher() const { return one().publisher; }

    QString standing() const { return one().line; }

    int tone() const { return int(one().tone); }

    QString summary() const { return one().summary; }

    QString description() const;
    QVariantList facts() const;

    QString repository() const { return followed().repository; }

    QString releaseLine() const { return followed().line; }

    int releaseTone() const { return int(followed().tone); }

    QString looked() const { return followed().looked; }

    bool checking() const { return followed().busy; }

    QString whyNotCheck() const { return m_library.whyNotCheck(); }

    QString whyNot() const { return m_store->whyNot(); }

    QString whyNotSend() const;

    bool withdrawn() const { return one().standing == SoftwareOffer::Standing::Withdrawn; }

    QString notice() const { return m_store->doubt(); }

    QString emptyTitle() const;
    QString emptyText() const;
    QString emptyAction() const;

    QString problem() const { return m_store->problem(); }

    Q_INVOKABLE void offer(const QString& product = {}); // a new package; with its id when that is known
    Q_INVOKABLE void startEmpty();                       // what emptyAction says

    Q_INVOKABLE void edit() { m_form.begin(chosen(), true); }

    Q_INVOKABLE void withdraw();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void send();
    Q_INVOKABLE void approveAgain();

    Q_INVOKABLE void checkReleases() { m_library.check(); }

    Q_INVOKABLE void retry() { m_store->load(); }

    Q_INVOKABLE void close() { m_shelf.select({}); }

signals:
    void publishingWanted(); // where approved files go is chosen in Settings
    void changed();

private:
    static constexpr int kShownVersions = 5; // of those in the library

    static QString q(const std::string& s);

    void refresh();
    Item one() const;
    std::string systemName() const; // what every package manager calls it, or empty

    const Catalog::Package* package() const { return m_store->catalog().find(chosen().toStdString()); }

    CatalogStore::Done said(const QString& done);
    static void addFact(QVariantList* out, const QString& label, const QString& value); // unless it is empty

    ReleaseLibrary::Followed followed() const
    {
        return m_library.followed(chosen()).value_or(ReleaseLibrary::Followed());
    }

    QString originOf(const Grant& grant) const; // of its releases
    QVariantList grantFacts(const Grant& grant) const;
    static QString joined(const std::vector<std::string>& all);
    ConsoleCore* m_core;
    CatalogStore* m_store;
    ReleaseLibrary m_library;
    software_ui::SoftwareShelf m_shelf;
    PackageForm m_form;
    SureQuestion::Ask m_ask;
    QList<ProductList::Product> m_products;
};

} // namespace updraft::fleet_ui

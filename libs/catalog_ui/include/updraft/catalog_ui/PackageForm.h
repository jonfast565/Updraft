// +--------------------------------------------------------------------------------------------------+
// | File:        PackageForm.h                                                                       |
// | Description: One package of the catalogue: what people read about it, who gets it, and what it   |
// |              may run.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/CatalogStore.h"
#include "updraft/catalog_ui/Export.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QImage>

namespace updraft::fleet_ui
{

// One package of the catalogue: what people read about it, who gets it, and what it may run. The last part is its
// grant, so changing that needs a person's key; the rest is text. Every field is judged by the parser that machines
// use.
class UPDRAFT_CATALOG_UI_EXPORT PackageForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by CatalogDesk")
    Q_PROPERTY(bool existing READ existing NOTIFY changed FINAL) // its id stays
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY changed FINAL)
    Q_PROPERTY(QStringList known READ known NOTIFY changed FINAL) // the systems' packages that machines have
    Q_PROPERTY(QStringList ids READ ids NOTIFY changed FINAL) // products the fleet has that are not in the catalogue
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed
                   FINAL) // by the names in the file, and vendor, and one for each package manager
    Q_PROPERTY(QVariantMap problems READ problems NOTIFY changed FINAL)
    Q_PROPERTY(QStringList categories READ categories NOTIFY changed FINAL) // the first is none
    Q_PROPERTY(int category READ category WRITE setCategory NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::PickModel* audience READ audience CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::PickModel* platforms READ platforms CONSTANT FINAL)
    Q_PROPERTY(QImage picture READ picture NOTIFY changed FINAL)
    Q_PROPERTY(bool pictured READ pictured NOTIFY changed FINAL)
    Q_PROPERTY(QString pictureProblem READ pictureProblem NOTIFY changed FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(int place READ place NOTIFY changed FINAL) // where releases are published, which decides the two below
    Q_PROPERTY(int origin READ origin WRITE setOrigin NOTIFY changed FINAL) // how they get into the server's library
    Q_PROPERTY(bool named READ named NOTIFY changed FINAL)                  // it names a repository
    Q_PROPERTY(QStringList repositories READ repositories NOTIFY changed FINAL) // of the other packages
    Q_PROPERTY(QStringList managers READ managers CONSTANT FINAL)
    Q_PROPERTY(bool grants READ grants NOTIFY changed FINAL) // saving approves a grant
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL) // what came of saving
public:
    enum Page
    {
        About,
        Who,
        Source
    };
    Q_ENUM(Page)

    enum Kind
    {
        Release,
        System
    };
    Q_ENUM(Kind)

    enum Place
    {
        Server,
        GitHub,
        Folder
    };
    Q_ENUM(Place)

    enum Origin
    {
        Uploaded,
        Followed // the server fetches them from GitHub
    };
    Q_ENUM(Origin)
    using Pick = std::function<QString()>;
    PackageForm(ConsoleCore* core, CatalogStore* store, QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void begin(const QString& id, bool existing); // a new one may have its id already

    bool existing() const { return m_existing; }

    int page() const { return m_page; }

    void setPage(int page)
    {
        m_page = page;
        emit changed();
    }

    QStringList ids() const { return m_ids; }

    QStringList known() const { return m_known; }

    QVariantMap values() const { return m_values; }

    QVariantMap problems() const;
    QStringList categories() const;
    int category() const;
    void setCategory(int at);

    PickModel* audience() { return &m_audience; }

    PickModel* platforms() { return &m_platforms; }

    QImage picture() const;

    bool pictured() const { return m_icon || (!m_noPicture && !m_iconWas.isEmpty()); }

    QString pictureProblem() const { return m_pictureProblem; }

    int kind() const { return m_kind; }

    void setKind(int kind)
    {
        m_kind = kind;
        touched();
    }

    int place() const;

    int origin() const { return m_origin; }

    void setOrigin(int origin)
    {
        m_origin = origin;
        touched();
    }

    bool named() const { return place() == GitHub || (place() == Server && m_origin == Followed); }

    QStringList repositories() const;
    QStringList managers() const;
    bool grants() const;
    QString verb() const;
    QString whyNot() const;

    QString refused() const { return m_refused; }

    Q_INVOKABLE void set(const QString& field, const QVariant& value);
    Q_INVOKABLE void choosePicture(); // a picture, or a program to take it from
    Q_INVOKABLE void removePicture();
    void takePicture(const QString& path);
    Q_INVOKABLE void save();

    Q_INVOKABLE void close() { ++m_turn; }

signals:
    void changed();
    void asked();
    void finished(const QString& id);

private:
    static QString q(const std::string& s);
    static base::Json list(const QStringList& all);

    static QStringList words(const QString& text, QChar between);

    QString text(const char* field) const { return m_values.value(QLatin1String(field)).toString().trimmed(); }

    void fill(const Catalog::Package& p);
    static QVariantMap valuesOf(const Catalog::Package& p);
    void fillGrant(const Grant& g);
    void offer();
    void touched();
    base::Json fields() const;    // as the catalogue has them; null = none
    base::Json different() const; // only what is to be changed
    Grant grant() const;
    void fillNames(Grant* grant) const;      // what each package manager calls it
    QString judged(const char* field) const; // what the parser says about one field
    QString grantJudged(const QString& field) const;
    QString idProblem() const;

    ConsoleCore* m_core;
    CatalogStore* m_store;
    Pick m_pick;
    PickModel m_audience;
    PickModel m_platforms;
    QVariantMap m_values;
    QStringList m_ids;
    QStringList m_known;
    QString m_refused;
    QString m_pictureProblem;
    QString m_iconWas;
    base::Json m_before;
    std::string m_grantBefore;
    std::optional<pictures::IconFiles> m_icon;
    QImage m_shown;
    int m_page = About;
    int m_kind = Release;
    int m_origin = Uploaded;
    int m_turn = 0;
    bool m_existing = false;
    bool m_noPicture = false;
};

} // namespace updraft::fleet_ui

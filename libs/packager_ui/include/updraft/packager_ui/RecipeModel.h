// +--------------------------------------------------------------------------------------------------+
// | File:        RecipeModel.h                                                                       |
// | Description: How something found is packaged, filled in as far as it can be: what of it counts   |
// |              for that kind of file, and what is wrong with each field as it stands.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>
#include "updraft/packager/Recipe.h"
#include "updraft/packager_ui/Export.h"

#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace updraft::packager_ui
{

// How something found is packaged, filled in as far as it can be: what of it counts for that kind of file, and what is
// wrong with each field as it stands.
class UPDRAFT_PACKAGER_UI_EXPORT RecipeModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by PackagerDesk")
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(
        QString product READ product WRITE setProduct NOTIFY changed FINAL) // follows the name until it is typed itself
    Q_PROPERTY(QString version READ version WRITE setVersion NOTIFY changed FINAL)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed FINAL)
    Q_PROPERTY(QString publisher READ publisher WRITE setPublisher NOTIFY changed FINAL)
    Q_PROPERTY(QString arguments READ arguments WRITE setArguments NOTIFY changed FINAL)
    Q_PROPERTY(QStringList systems READ systems NOTIFY offered FINAL)
    Q_PROPERTY(QStringList ways READ ways NOTIFY offered FINAL)
    Q_PROPERTY(QStringList starts READ starts NOTIFY offered FINAL)
    Q_PROPERTY(QStringList openable READ openable NOTIFY offered FINAL)
    Q_PROPERTY(QStringList signings READ signings NOTIFY offered FINAL) // certificates of this Mac; the first is none
    Q_PROPERTY(int signing READ signing WRITE setSigning NOTIFY changed FINAL)
    Q_PROPERTY(int system READ system WRITE setSystem NOTIFY changed FINAL) // into systems
    Q_PROPERTY(int way READ way WRITE setWay NOTIFY changed FINAL)
    Q_PROPERTY(int start READ start WRITE setStart NOTIFY changed FINAL)
    Q_PROPERTY(int opens READ opens WRITE setOpens NOTIFY changed FINAL) // into openable
    Q_PROPERTY(bool attended READ attended WRITE setAttended NOTIFY changed FINAL)
    Q_PROPERTY(bool offer READ offer WRITE setOffer NOTIFY changed FINAL)
    Q_PROPERTY(bool fixed READ fixed NOTIFY changed FINAL) // name, ID and version are inside it
    Q_PROPERTY(bool takesFolder READ takesFolder NOTIFY changed FINAL)
    Q_PROPERTY(bool takesPublisher READ takesPublisher NOTIFY changed FINAL)
    Q_PROPERTY(bool takesSigning READ takesSigning NOTIFY changed FINAL)
    Q_PROPERTY(bool takesOpens READ takesOpens NOTIFY changed FINAL)
    Q_PROPERTY(bool takesStart READ takesStart NOTIFY changed FINAL)
    Q_PROPERTY(bool takesArguments READ takesArguments NOTIFY changed FINAL)
    Q_PROPERTY(bool takesAttended READ takesAttended NOTIFY changed FINAL)
    Q_PROPERTY(QString offerText READ offerText NOTIFY changed FINAL) // "" when nobody would look for it
    Q_PROPERTY(QString usualFolder READ usualFolder NOTIFY changed FINAL)
    Q_PROPERTY(QString lastTime READ lastTime NOTIFY changed FINAL)     // what was filled in as last time
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed FINAL) // by Field
    Q_PROPERTY(QStringList hints READ hints NOTIFY changed FINAL)
public:
    enum Field
    {
        Name,
        Product,
        Version,
        System,
        Arguments,
        Folder,
        Start,
        Publisher,
        Make,
        Fields
    };
    Q_ENUM(Field)
    explicit RecipeModel(QObject* parent = nullptr);

    void setFinding(const packager::Finding& found);

    const packager::Finding& finding() const { return m_found; }

    void setIdentities(const std::vector<std::string>& names); // of SigningIdentity::all()

    const packager::Recipe& recipe() const { return m_recipe; }

    QVariantMap corrections() const;       // changed from the suggestion and wanted again for the next version
    void correct(const QVariantMap& last); // from last time: filled in, and said so
    QString appKey() const; // the same for every version of what was found; "" when nothing tells it apart

    QString problem() const { return m_missing; } // "" when it can be made: "Version: Use three numbers, like 1.2.0"

    Q_INVOKABLE void useSuggestion() { setFinding(packager::Finding(m_found)); }

    QString name() const { return m_name; }

    void setName(const QString& n);

    QString product() const { return m_product; }

    void setProduct(const QString& p);

    QString version() const { return m_version; }

    void setVersion(const QString& v);

    QString folder() const { return m_folder; }

    void setFolder(const QString& f) { put(&m_folder, f); }

    QString publisher() const { return m_publisher; }

    void setPublisher(const QString& p) { put(&m_publisher, p); }

    QString arguments() const { return m_arguments; }

    void setArguments(const QString& a) { put(&m_arguments, a); }

    QStringList systems() const;
    QStringList ways() const;

    QStringList starts() const { return choices(m_starts); }

    QStringList openable() const { return choices(m_openable); }

    int system() const { return m_system; }

    void setSystem(int system);
    void setSystem(const std::string& id); // of Platforms

    int way() const { return m_way; }

    void setWay(int way) { put(&m_way, way); }

    int start() const { return m_start; }

    void setStart(int start) { put(&m_start, start); }

    int opens() const { return m_opens; }

    void setOpens(int opens) { put(&m_opens, opens); }

    QStringList signings() const;

    int signing() const { return m_signing; }

    void setSigning(int signing) { put(&m_signing, signing); }

    bool attended() const { return m_attended; }

    void setAttended(bool on) { put(&m_attended, on); }

    bool offer() const { return m_offer; }

    void setOffer(bool on) { put(&m_offer, on); }

    bool fixed() const { return m_recipe.way == packager::Recipe::Way::AsIs; }

    bool takesFolder() const { return m_recipe.hasFolder(m_found); }

    bool takesPublisher() const { return m_recipe.showsPublisher(); }

    bool takesSigning() const { return m_recipe.signable() && !identities().empty(); }

    bool takesOpens() const;

    bool takesStart() const;
    bool takesArguments() const;
    bool takesAttended() const;
    QString offerText() const;

    QString usualFolder() const { return QString::fromStdString(m_recipe.usualFolder(m_found)); }

    QString lastTime() const { return m_lastTime; }

    QStringList problems() const { return m_problems; }

    QStringList hints() const { return m_hints; }

signals:
    void offered(); // what can be chosen from; before changed(), so that a choice fits its list
    void changed();

private:
    static QString qs(const std::string& s);

    template <class T>
    void put(T* field, const T& value)
    {
        if (*field == value)
        {
            return;
        }

        *field = value;

        refresh();
    }

    void refresh(); // the recipe and its problems, once for every change
    void judge(bool open);
    packager::Recipe read(bool* open) const; // `open`: a quotation mark in the arguments is
    bool vendorsOwn() const;                 // an installer that is started, and so takes arguments
    QString suggestedArguments() const;
    std::string platform() const; // the one that is chosen
    void correctWay(const QVariantMap& last, QStringList* what);
    std::vector<std::string> identities() const; // those that suit what is made
    static QStringList choices(const std::vector<std::string>& files);
    static std::string chosen(const std::vector<std::string>& files, int index);
    static QString title(Field f);

    packager::Finding m_found;
    packager::Recipe m_suggested;
    packager::Recipe m_recipe;
    std::vector<packager::Recipe::Way> m_ways;
    std::vector<std::string> m_starts;   // the first is "", for nothing
    std::vector<std::string> m_openable; // the same
    QString m_name;
    QString m_product;
    QString m_version;
    QString m_folder;
    QString m_publisher;
    QString m_arguments;
    QString m_lastTime;
    QString m_missing;
    QStringList m_problems;
    QStringList m_hints;
    int m_system = 0;
    int m_way = 0;
    int m_start = 0;
    int m_opens = 0;
    int m_signing = 0;
    std::vector<std::string> m_identities;
    bool m_attended = false;
    bool m_offer = true;
    bool m_guessed = false;
    bool m_ownProduct = false;
};

} // namespace updraft::packager_ui

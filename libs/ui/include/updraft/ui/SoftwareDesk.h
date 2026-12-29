// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareDesk.h                                                                      |
// | Description: "Get software" without the window: the shelf, the package that is open, and what    |
// |              can be done with it.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/software_ui/SoftwareShelf.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/PortalLink.h"

#include <QObject>
#include <QSet>
#include <QSettings>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace updraft::ui
{

// "Get software" without the window: the shelf, the package that is open, and what can be done with it. Whatever needs
// an answer first is begun (begin), which fixes what it is about, and then confirmed.
class UPDRAFT_UI_EXPORT SoftwareDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(updraft::software_ui::SoftwareShelf* shelf READ shelf CONSTANT FINAL)
    Q_PROPERTY(bool online READ online NOTIFY changed FINAL)
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL)    // it has a place in the window
    Q_PROPERTY(QString notice READ notice NOTIFY changed FINAL)   // over the shelf: why nothing can be installed now
    Q_PROPERTY(QString failure READ failure NOTIFY changed FINAL) // why there is no list
    Q_PROPERTY(QString allText READ allText NOTIFY changed
                   FINAL) // for a collection: "Install all 3…", "" when there is nothing to do
    // the package that is open
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QImage picture READ picture NOTIFY changed FINAL)
    Q_PROPERTY(int hue READ hue NOTIFY changed FINAL)
    Q_PROPERTY(int glyph READ glyph NOTIFY changed FINAL)
    Q_PROPERTY(QString publisher READ publisher NOTIFY changed FINAL)
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)
    Q_PROPERTY(QString description READ description NOTIFY changed FINAL)
    Q_PROPERTY(QString homepage READ homepage NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)  // [{label, value}]
    Q_PROPERTY(QString mainText READ mainText NOTIFY changed FINAL) // "" when there is nothing to get
    Q_PROPERTY(bool canMain READ canMain NOTIFY changed FINAL)
    Q_PROPERTY(QString why READ why NOTIFY changed FINAL) // beside the button: why it is off, or what happens instead
    Q_PROPERTY(bool canRemove READ canRemove NOTIFY changed FINAL)
    Q_PROPERTY(QString removeWhy READ removeWhy NOTIFY changed FINAL) // it is installed, and why it can't be removed
    Q_PROPERTY(bool installed READ installed NOTIFY changed FINAL)
    Q_PROPERTY(bool working READ working NOTIFY changed FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL) // -1 when it is not known
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL)
    // the question that was begun
    Q_PROPERTY(Matter matter READ matter NOTIFY asked FINAL)
    Q_PROPERTY(QString question READ question NOTIFY asked FINAL)
    Q_PROPERTY(QString consequence READ consequence NOTIFY asked FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY asked FINAL)
public:
    enum Matter
    {
        Nothing,
        Remove,
        Request,
        All
    };
    Q_ENUM(Matter)
    explicit SoftwareDesk(const QStringList& agents, QObject* parent = nullptr);

    void start() { m_link.client().start(); }

    void setRetryMs(int ms) { m_link.client().setEvery(std::chrono::milliseconds(ms)); }

    void keepIn(std::unique_ptr<QSettings> settings); // icon view or list view

    software_ui::SoftwareShelf* shelf() { return &m_shelf; }

    PortalLink& link() { return m_link; } // the same line serves the self-service

    bool online() const { return client().connected(); }

    bool offered() const { return m_offered; }

    bool checking() const { return client().checking(); }

    QString notice() const;
    QString failure() const;
    QString allText() const;

    bool isOpen() const { return m_open; }

    QString name() const;

    QImage picture() const { return m_link.pictures().get(text("icon")); }

    int hue() const { return software_ui::SoftwareShelf::hueOf(topCategory()); }

    int glyph() const { return software_ui::SoftwareShelf::glyphOf(topCategory()); }

    QString publisher() const { return text("publisher"); }

    QString state() const;
    int tone() const;

    QString summary() const { return text("summary"); }

    QString description() const { return detail("description"); }

    QString homepage() const { return detail("homepage"); }

    QVariantList facts() const;
    QString mainText() const;
    bool canMain() const;
    QString why() const;

    bool canRemove() const { return installed() && one()["remove"].asString().empty(); }

    QString removeWhy() const;

    bool installed() const { return !text("installed").isEmpty(); }

    bool working() const { return text("state") == u"working"; }

    double progress() const;
    QString line() const;

    Matter matter() const { return m_question.matter; }

    QString question() const { return m_question.title; }

    QString consequence() const { return m_question.words; }

    QString verb() const { return m_question.verb; }

    Q_INVOKABLE void openPackage(const QString& id);
    Q_INVOKABLE void close();
    Q_INVOKABLE void act(); // the main button
    Q_INVOKABLE void begin(updraft::ui::SoftwareDesk::Matter matter);
    Q_INVOKABLE void confirm(const QString& note = {});
    Q_INVOKABLE void forget();
    Q_INVOKABLE QString noteProblem(const QString& note) const;

    Q_INVOKABLE void check() { m_link.client().checkNow(); }

    Q_INVOKABLE void retry() { m_link.client().refresh(); }

    Q_INVOKABLE void openHomepage() const;
    void show(const QString& id); // chosen and open, whatever is filtered

signals:
    void changed();
    void openChanged();
    void asked();
    void said(const QString& text, bool bad); // for the window's message line

private:
    struct Question
    {
        Matter matter = Nothing;
        QString id;
        QString title;
        QString words;
        QString verb;
        QStringList install;
        QStringList request;
    };

    struct Standing
    {
        QString text;
        ui_style::Tone tone;
        int rank;
    };

    static QString listed(const QStringList& names);

    const client::PortalClient& client() const { return m_link.client(); }

    const base::Json& one() const; // the open package, or an empty object

    QString text(const char* key) const { return QString::fromStdString(one()[key].asString()); }

    QString detail(const char* key) const;
    QString topCategory() const;
    void refresh();
    void progressed(const QString& id);
    void answer(const QString& verb, const QString& id, const QString& why);
    static Standing standing(const base::Json& p, double done);
    software_ui::SoftwareShelf::Item item(const base::Json& p) const;
    Question all() const;
    QString nameOf(const QString& id) const;
    static QString reason(const std::string& word);

    mutable PortalLink m_link;
    std::unique_ptr<QSettings> m_settings;
    software_ui::SoftwareShelf m_shelf;
    bool m_offered = false;
    bool m_open = false;
    Question m_question;
    QSet<QString> m_sent; // a click went to the agent: nothing more until it answers
};

} // namespace updraft::ui

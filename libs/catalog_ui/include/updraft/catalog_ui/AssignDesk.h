// +--------------------------------------------------------------------------------------------------+
// | File:        AssignDesk.h                                                                        |
// | Description: What people at machines asked for, and which software is put on which machines: a   |
// |              list, and the chosen one in detail.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/AssignForm.h"
#include "updraft/catalog_ui/Export.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/keys/State.h"

namespace updraft::fleet_ui
{

// What people at machines asked for, and which software is put on which machines: a list, and the chosen one in detail.
// The fleet server approves what follows, so whoever changes something here is an admin.
class UPDRAFT_CATALOG_UI_EXPORT AssignDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SoftwareDesk")
    Q_PROPERTY(updraft::fleet_ui::AssignForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // group, text, line, tone
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL) // "request:5", "assigned:3"
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // in place of the list
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(int waiting READ waiting NOTIFY changed FINAL) // requests, and assignments that ask
    Q_PROPERTY(QString waitingText READ waitingText NOTIFY changed FINAL)
    Q_PROPERTY(bool request READ request NOTIFY changed FINAL) // the chosen one is a request
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL) // [{label, value}]
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)        // what the person wrote
    Q_PROPERTY(QString asks READ asks NOTIFY changed FINAL)        // more machines match, and somebody has to say yes
    Q_PROPERTY(bool failed READ failed NOTIFY changed FINAL)       // some gave up
    Q_PROPERTY(QString untold READ untold NOTIFY changed FINAL)    // some don't tell what they have
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // machine, software, said, tone
    Q_PROPERTY(QString rowSearch READ rowSearch WRITE setRowSearch NOTIFY changed FINAL)
    Q_PROPERTY(int rowsInAll READ rowsInAll NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
public:
    enum State
    {
        Loading,
        Empty,
        NoMatch,
        Failed,
        Shown
    };
    Q_ENUM(State)
    AssignDesk(ConsoleCore* core, CatalogStore* store, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void empty();

    AssignForm* form() { return &m_form; }

    RowsModel* list() { return &m_list; }

    RowsModel* rows() { return &m_rows; }

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    QString chosen() const { return m_chosen; }

    void choose(const QString& key);
    int state() const;
    QString title() const;
    QString words() const;
    int waiting() const;
    QString waitingText() const;

    bool request() const { return m_chosen.startsWith(u"request:"); }

    QString name() const;
    QVariantList facts() const;
    QString note() const;
    QString asks() const;
    bool failed() const;
    QString untold() const;

    QString rowSearch() const { return m_rowSearch; }

    void setRowSearch(const QString& s);

    int rowsInAll() const { return int(m_detail[u"rows"].toArray().size()); }

    QString whyNot() const { return m_core->sorting()->whyNotApprove(); }

    Q_INVOKABLE void create(const QString& package = {}) { m_form.begin(package); }

    Q_INVOKABLE void answer(bool approve); // the chosen request
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void again(); // what gave up tries again
    Q_INVOKABLE void end();
    Q_INVOKABLE void load();

    Q_INVOKABLE void open(const QString& row) { emit machineWanted(row.section(u'|', 0, 0)); }

signals:
    void changed();
    void machineWanted(const QString& id);

private:
    static QString q(const std::string& s);
    static QString day(const QJsonValue& at);
    static bool matches(const QString& search, const QString& text);

    void ask(const QString& path, std::function<void(const QJsonObject&)> take);
    void send(const QByteArray& method, const QString& path, const base::Json& body, const QString& done);
    void show();
    static QString stateOf(const QJsonValue& assignment); // how far it is, in words
    void showRows();
    QVariantMap machineRow(const QString& id, const QString& package, const QString& said, ui_style::Tone tone) const;
    void loadOne();
    QString pathOfChosen() const;
    QJsonObject one() const; // the chosen one, as the list has it
    QString nameOf(const QJsonObject& o) const;
    QString packageName(const QString& id) const;
    QString machineName(const QString& id) const;
    static fleet::MachineSelector targetOf(const QJsonObject& a);
    QString whoOf(const QJsonObject& a) const;
    ConsoleCore* m_core;
    CatalogStore* m_store;
    AssignForm m_form;
    LiveTimer m_live;
    RowsModel m_list;
    RowsModel m_rows;
    SureQuestion::Ask m_ask;
    QJsonArray m_assigned;
    QJsonArray m_requests;
    QJsonObject m_detail; // the chosen assignment with its machines
    QString m_search;
    QString m_rowSearch;
    QString m_chosen;
    QString m_problem;
    bool m_got = false;
};

} // namespace updraft::fleet_ui

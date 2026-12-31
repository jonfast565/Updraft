// +--------------------------------------------------------------------------------------------------+
// | File:        AssignForm.h                                                                        |
// | Description: Software of the catalogue for machines: which, for whom, and once or from now on.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/CatalogStore.h"
#include "updraft/catalog_ui/Export.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SelectorModel.h"

#include <QTimer>

namespace updraft::fleet_ui
{

// Software of the catalogue for machines: which, for whom, and once or from now on. How many machines that reaches is
// asked of the fleet server while it is filled in, and stands on the button. Nobody is chosen to start with.
class UPDRAFT_CATALOG_UI_EXPORT AssignForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AssignDesk")
    Q_PROPERTY(updraft::quick_style::PickModel* packages READ packages CONSTANT FINAL)
    Q_PROPERTY(QStringList collections READ collections NOTIFY changed FINAL) // the first is none: single packages
    Q_PROPERTY(int collection READ collection WRITE setCollection NOTIFY changed FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::SelectorModel* include READ include CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SelectorModel* except READ except CONSTANT FINAL)
    Q_PROPERTY(bool leavesOut READ leavesOut WRITE setLeavesOut NOTIFY changed FINAL)
    Q_PROPERTY(bool standing READ standing WRITE setStanding NOTIFY changed FINAL)
    Q_PROPERTY(bool required READ required WRITE setRequired NOTIFY changed FINAL)
    Q_PROPERTY(QString reach READ reach NOTIFY changed FINAL)   // "4 machines: Lobby, Lab and 2 more"
    Q_PROPERTY(QString unsure READ unsure NOTIFY changed FINAL) // some that can't be told
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
public:
    enum Kind
    {
        Nobody,
        Chosen,
        Everyone
    };
    Q_ENUM(Kind)
    AssignForm(ConsoleCore* core, CatalogStore* store, QObject* parent = nullptr);
    void begin(const QString& package = {});

    PickModel* packages() { return &m_packages; }

    QStringList collections() const;
    int collection() const;
    void setCollection(int at);

    int kind() const { return m_kind; }

    void setKind(int kind);

    SelectorModel* include() { return &m_include; }

    SelectorModel* except() { return &m_except; }

    bool leavesOut() const { return m_leavesOut; }

    void setLeavesOut(bool on);

    bool standing() const { return m_standing; }

    void setStanding(bool on);

    bool required() const { return m_standing && m_required; }

    void setRequired(bool on);
    QString reach() const;
    QString unsure() const;
    QString verb() const;
    QString whyNot() const;

    QString refused() const { return m_refused; }

    Q_INVOKABLE void save();
    Q_INVOKABLE void close();

signals:
    void changed();
    void asked();
    void finished(qint64 id);

private:
    static QString q(const std::string& s);

    fleet::MachineSelector target() const;
    void touched(); // what it is for may have changed: counts again
    void count();
    void offer();
    ConsoleCore* m_core;
    CatalogStore* m_store;
    PickModel m_packages;
    SelectorModel m_include;
    SelectorModel m_except;
    QTimer m_soon;
    QString m_collection;
    QString m_refused;
    QString m_problem;
    QStringList m_reached;
    fleet::MachineSelector m_counted; // what the count is for
    int m_undetermined = 0;
    int m_turn = 0;
    Kind m_kind = Nobody;
    bool m_open = false;
    bool m_known = false;
    bool m_sending = false;
    bool m_leavesOut = false;
    bool m_standing = false;
    bool m_required = false;
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/fleet_ui/FleetSettings.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTreeWidget>
#include <QWidget>

#include <functional>

namespace updraft::fleet_ui {

// What would be signed, value by value, before it is: the server put it together, so a person reads it first.
class UPDRAFT_FLEET_UI_EXPORT SignSettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SignSettingsDialog(const FleetSettings::Waiting &all, QWidget *parent = nullptr);
    QListWidget *lines() const { return m_lines; }
    QPushButton *signButton() const { return m_sign; }

private:
    QListWidget *m_lines;
    QPushButton *m_sign;
};

// "Settings" on the Machines page: for all machines, for a group, or for one, on the left; and every setting of that layer on the right.
class UPDRAFT_FLEET_UI_EXPORT FleetSettingsPanel : public QWidget {
    Q_OBJECT
public:
    using Place = FleetSettings::Place;
    enum Col { Name, Here, There, Signs, ColCount };
    explicit FleetSettingsPanel(FleetSettings *desk, std::function<QString(const QString &id)> nameOf, QWidget *parent = nullptr);

    void open(const Place &p);                      // also one that has no settings yet
    Place place() const { return m_place; }
    struct Named { QString name, text; };                                 // text: how a person says it
    void offer(const QStringList &groups, const QStringList &machines, const QList<Named> &values = {});   // for "Add"; values: of categories
    QListWidget *layers() const { return m_layers; }
    QTreeWidget *table() const { return m_table; }
    QTreeWidgetItem *row(const QString &path) const;
    QLineEdit *search() const { return m_search; }
    QCheckBox *onlySetBox() const { return m_onlySet; }
    QPushButton *changeButton() const { return m_change; }
    QPushButton *clearButton() const { return m_clear; }
    QPushButton *addButton() const { return m_add; }
    QPushButton *upButton() const { return m_up; }
    QPushButton *downButton() const { return m_down; }
    QPushButton *signButton() const { return m_sign; }    // there while something waits for a person
    QLabel *result() const { return m_result; }
    QLabel *state() const { return m_state; }

    // Tests answer in place of the dialogs. nullopt = called off.
    std::function<std::optional<base::Json>(const SettingsSchema::Entry &e, const base::Json &now, const QString &where)> askValue;
    std::function<bool(const FleetSettings::Waiting &all)> askSign;

protected:
    void showEvent(QShowEvent *e) override;

private:
    void refresh();
    void showLayers();
    void showTable();
    void filter();
    void selectionChanged();
    void change();
    void clearValue();
    void move(int by);
    void sign();
    void fillAdd();
    QString placeName(const Place &p) const;
    const SettingsSchema::Entry *selected() const;

    FleetSettings *m_desk;
    std::function<QString(const QString &)> m_nameOf;
    Place m_place;
    QStringList m_groups, m_machines;
    QList<Named> m_values;
    QListWidget *m_layers;
    QTreeWidget *m_table;
    QLineEdit *m_search;
    QCheckBox *m_onlySet;
    QPushButton *m_change, *m_clear, *m_add, *m_up, *m_down, *m_sign;
    QLabel *m_result, *m_state;
};

} // namespace updraft::fleet_ui

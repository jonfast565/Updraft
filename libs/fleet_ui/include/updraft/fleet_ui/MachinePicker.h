#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QLineEdit>
#include <QListWidget>
#include <QStringList>
#include <QWidget>

namespace updraft::fleet_ui {

// The machines to tick, found by name, group, platform or id. What is ticked stays so while the search hides it.
class UPDRAFT_FLEET_UI_EXPORT MachinePicker : public QWidget {
    Q_OBJECT
public:
    explicit MachinePicker(const QString &listName, const QString &searchName, QWidget *parent = nullptr);
    void setMachines(const QJsonArray &machines);   // keeps what is ticked
    void choose(const QStringList &ids);            // these, and no others
    QStringList chosen() const;                     // ids
    QStringList names() const;                      // of the chosen ones
    QLineEdit *search() const { return m_search; }
    QListWidget *list() const { return m_list; }

signals:
    void changed();

private:
    void filter();
    QLineEdit *m_search;
    QListWidget *m_list;
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/KeyRing.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include <functional>

namespace updraft::fleet_ui {

// "Signing keys" in Settings: which are saved on this computer, whose they are and since when; saving another and removing one.
// Shows what is public about a key, never the key.
class UPDRAFT_FLEET_UI_EXPORT SavedKeysPanel : public QWidget {
    Q_OBJECT
public:
    explicit SavedKeysPanel(QWidget *parent = nullptr);
    void refresh();

    QTableWidget *table() const { return m_table; }
    QPushButton *addButton() const { return m_add; }
    QPushButton *removeButton() const { return m_remove; }
    QLabel *note() const { return m_note; }
    // Tests answer in place of the dialogs.
    std::function<QString()> chooseFile;
    std::function<bool(const QString &title, const QString &question, const QString &yes)> confirm;

signals:
    void changed();

protected:
    void showEvent(QShowEvent *e) override;

private:
    void add();
    void remove();
    void say(const QString &text);

    QTableWidget *m_table;
    QPushButton *m_add, *m_remove;
    QLabel *m_note;
};

} // namespace updraft::fleet_ui

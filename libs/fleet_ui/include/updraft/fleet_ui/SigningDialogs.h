#pragma once
#include "updraft/certs/Renewal.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/model/TrustFile.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>

#include <string>
#include <vector>

namespace updraft::fleet_ui {

// Asks for the root's key for one change to the trust file, with what will be signed in plain words. The key is only held while this is open,
// unless a person chooses to keep it in this computer's key store.
class UPDRAFT_FLEET_UI_EXPORT RootKeyDialog : public QDialog {
    Q_OBJECT
public:
    struct Text { QString title, summary, warning, button; };
    explicit RootKeyDialog(const Text &text, QWidget *parent = nullptr);
    ~RootKeyDialog() override;
    const std::string &secret() const { return m_secret; }   // after it was accepted

    QLineEdit *keyEdit() const { return m_key; }
    QCheckBox *keepBox() const { return m_keep; }
    QPushButton *okButton() const { return m_ok; }
    QPushButton *forgetButton() const { return m_forget; }
    QLabel *problem() const { return m_problem; }

private:
    void take();
    void refresh();
    bool saved() const;
    std::string m_secret;
    QLineEdit *m_key;
    QWidget *m_chooser, *m_keepRow;
    QLabel *m_saved, *m_problem;
    QCheckBox *m_keep;
    QPushButton *m_ok, *m_forget;
};

// What an account may do: for one that is new, or in place of one whose key was stolen, or to change it later.
class UPDRAFT_FLEET_UI_EXPORT AccountRightsDialog : public QDialog {
    Q_OBJECT
public:
    // A request: its fingerprint has to be compared with whoever made it.
    AccountRightsDialog(const certs::Renewal &request, const TrustFile &file, QWidget *parent = nullptr);
    AccountRightsDialog(const Account &account, QWidget *parent = nullptr);

    std::string inPlaceOf() const { return m_for ? m_for->currentData().toString().toStdString() : std::string(); }   // "" = a new account
    Account::Kind kind() const;
    std::string label() const { return m_label->text().trimmed().toStdString(); }
    std::vector<std::string> may() const;

    QComboBox *kindBox() const { return m_kind; }
    QComboBox *forBox() const { return m_for; }
    QLineEdit *labelEdit() const { return m_label; }
    QListWidget *rights() const { return m_rights; }
    QCheckBox *comparedBox() const { return m_compared; }
    QPushButton *okButton() const { return m_ok; }
    void choose(const std::vector<std::string> &rights);     // ticks exactly these

private:
    void build(const QString &button);
    void fillRights();
    void refresh();
    QComboBox *m_kind, *m_for = nullptr;
    QLineEdit *m_label;
    QListWidget *m_rights;
    QCheckBox *m_compared = nullptr;
    QPushButton *m_ok;
};

} // namespace updraft::fleet_ui

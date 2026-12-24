#pragma once
#include "updraft/keys/SigningKey.h"
#include "updraft/packager_ui/Export.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

namespace updraft::packager_ui {

// Which key signs. With one saved on this computer there is nothing to choose, only a way to use another; without one, a
// file is picked and may be saved for the next time.
class UPDRAFT_PACKAGER_UI_EXPORT KeyField : public QWidget {
    Q_OBJECT
public:
    // `chooser` shows and changes the path in `edit`.
    KeyField(keys::Role role, QLineEdit *edit, QWidget *chooser, QWidget *parent = nullptr);

    keys::KeyRef key() const;                 // none while no file is picked
    void setRole(keys::Role role) { m_role = role; refresh(); }
    void addInfo(QWidget *bubble) { m_row->addWidget(bubble); }
    void takeFocus();
    void remember();                          // saves the picked key if that is ticked; a dialog does this when it is accepted

    QPushButton *otherButton() const { return m_other; }
    QCheckBox *rememberBox() const { return m_remember; }
    QLabel *note() const { return m_note; }

signals:
    void changed();

protected:
    void showEvent(QShowEvent *e) override;

private:
    void refresh();
    void switchOver();

    keys::Role m_role;
    QLineEdit *m_edit;
    QWidget *m_chooser;
    QHBoxLayout *m_row;
    QLabel *m_saved, *m_note;
    QPushButton *m_other;
    QCheckBox *m_remember;
    bool m_useSaved = false, m_wantsFile = false;   // m_wantsFile: the person asked for another key
    bool m_followsDialog = false;
};

} // namespace updraft::packager_ui

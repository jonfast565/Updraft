#pragma once
#include "updraft/packager_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"
#include "updraft/packager_ui/PathEdit.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QWidget>

class QSettings;

namespace updraft::packager_ui {

// Where the result goes: a file in a folder, or a signed release in an update folder.
class UPDRAFT_PACKAGER_UI_EXPORT OutputForm : public QWidget {
    Q_OBJECT
public:
    explicit OutputForm(QWidget *parent = nullptr);

    bool release() const { return m_release->isChecked(); }
    QString folder() const { return (release() ? m_updates : m_folder)->path(); }
    keys::KeyRef key() const { return m_keyField->key(); }
    QString notes() const { return m_notes->toPlainText().trimmed(); }
    QString problem() const;   // "" when it is filled in

    void restore(const QSettings &from);
    void remember(QSettings &in) const;   // folders and where the key file is; the key itself only in the system's secret store

    QCheckBox *releaseBox() const { return m_release; }
    PathEdit *folderEdit() const { return m_folder; }
    PathEdit *updatesEdit() const { return m_updates; }
    PathEdit *keyEdit() const { return m_key; }
    KeyField *keyField() const { return m_keyField; }
    QPlainTextEdit *notesEdit() const { return m_notes; }

signals:
    void changed();

private:
    void showWhatMatters();

    QFormLayout *m_form;
    QCheckBox *m_release;
    PathEdit *m_folder, *m_updates, *m_key;
    KeyField *m_keyField;
    QPlainTextEdit *m_notes;
    QWidget *m_releaseLine;
};

} // namespace updraft::packager_ui

#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>

namespace updraft::fleet_ui {

// Saves what a machine sent back for a collect command: it asks for the key that signed the command, which alone opens the files,
// and where to put the archive.
class UPDRAFT_FLEET_UI_EXPORT CollectedFilesDialog : public QDialog {
    Q_OBJECT
public:
    // `sealed`: the command's "file" output, joined. `settings` remembers the key file's path (default: the application's).
    CollectedFilesDialog(const QString &command, const QString &machine, const QByteArray &sealed, QSettings *settings = nullptr, QWidget *parent = nullptr);
    QLineEdit *keyEdit() const { return m_key; }
    QLineEdit *targetEdit() const { return m_target; }
    QPushButton *saveButton() const { return m_save; }
    QLabel *problem() const { return m_problem; }

private:
    void save();
    QLayout *chooser(QLineEdit *field, const QString &name, bool saving);

    QString m_command, m_machine;
    QByteArray m_sealed;
    QSettings *m_settings;
    QLineEdit *m_key, *m_target;
    QPushButton *m_save;
    QLabel *m_problem;
};

} // namespace updraft::fleet_ui

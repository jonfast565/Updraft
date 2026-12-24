#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"

#include "updraft/bundle/BundleReader.h"
#include <QDialog>
#include <QImage>
#include <QList>
#include <optional>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>

namespace updraft::fleet_ui {

// Saves what a machine sent back for a collect command: it asks for a key that signed the command, which alone opens the files,
// and where to put the archive.
class UPDRAFT_FLEET_UI_EXPORT CollectedFilesDialog : public QDialog {
    Q_OBJECT
public:
    // `sealed`: the command's "file" output, joined. `settings` remembers the key file's path (default: the application's).
    CollectedFilesDialog(const QString &command, const QString &machine, const QByteArray &sealed, QSettings *settings = nullptr, QWidget *parent = nullptr);
    QLineEdit *keyEdit() const { return m_key; }
    QLineEdit *targetEdit() const { return m_target; }
    QPushButton *saveButton() const { return m_save; }
    QPushButton *showButton() const { return m_show; }        // hidden until offerPictures()
    void setMachineKeys(std::vector<std::string> keys) { m_machineKeys = std::move(keys); }   // QtFleetClient::machineKeys: whose signature counts
    void offerPictures() { m_show->show(); }
    QList<std::pair<QString, QImage>> pictures();             // the VM screens in it, by VM; empty and the reason shown when there are none
    QLabel *problem() const { return m_problem; }

private:
    void save();
    QLayout *chooser(QLineEdit *field, const QString &name);
    static constexpr int kMaxSide = 8192;

    QString m_command, m_machine;
    QByteArray m_sealed;
    std::vector<std::string> m_machineKeys;
    QSettings *m_settings;
    QLineEdit *m_key, *m_target;
    packager_ui::KeyField *m_keyField;
    std::optional<bundle::BundleReader::Bundle> opened();
    void showPictures();
    QPushButton *m_save, *m_show;
    QLabel *m_problem;
};

} // namespace updraft::fleet_ui

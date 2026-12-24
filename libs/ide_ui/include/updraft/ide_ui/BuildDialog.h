#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/packager_ui/PathEdit.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>

namespace updraft::ide_ui {

// What a build needs besides the script: the files, the system and where the package goes.
class UPDRAFT_IDE_UI_EXPORT BuildDialog : public QDialog {
    Q_OBJECT
public:
    BuildDialog(const QString &payload, const QString &platform, const QString &folder, QWidget *parent = nullptr);
    QString payload() const { return m_payload->path(); }
    QString platform() const { return m_platform->currentData().toString(); }
    QString folder() const { return m_folder->path(); }

    packager_ui::PathEdit *payloadEdit() const { return m_payload; }
    packager_ui::PathEdit *folderEdit() const { return m_folder; }
    QComboBox *platformBox() const { return m_platform; }
    QPushButton *buildButton() const { return m_build; }

private:
    void refresh();
    packager_ui::PathEdit *m_payload, *m_folder;
    QComboBox *m_platform;
    QPushButton *m_build;
    QLabel *m_hint;
};

} // namespace updraft::ide_ui

#pragma once
#include "updraft/packager_ui/Export.h"

#include <QFrame>
#include <QPushButton>

class QMimeData;

namespace updraft::packager_ui {

// Where a file or folder is dropped or chosen.
class UPDRAFT_PACKAGER_UI_EXPORT DropArea : public QFrame {
    Q_OBJECT
public:
    explicit DropArea(QWidget *parent = nullptr);

    static QString pathIn(const QMimeData *data);   // the one file or folder on this computer that is dragged; "" otherwise
    void setInviting(bool on);                      // something that can be dropped is over it
    QPushButton *file() const { return m_file; }
    QPushButton *folder() const { return m_folder; }

signals:
    void chosen(const QString &path);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    QPushButton *m_file, *m_folder;
    bool m_inviting = false;
};

} // namespace updraft::packager_ui

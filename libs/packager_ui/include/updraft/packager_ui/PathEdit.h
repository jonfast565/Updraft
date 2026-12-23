#pragma once
#include "updraft/packager_ui/Export.h"

#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

namespace updraft::packager_ui {

// A path that can be typed or chosen.
class UPDRAFT_PACKAGER_UI_EXPORT PathEdit : public QWidget {
    Q_OBJECT
public:
    enum class For { File, Folder };
    PathEdit(For what, const QString &name, QWidget *parent = nullptr);   // `name` is what screen readers call it

    QString path() const { return m_edit->text().trimmed(); }
    void setPath(const QString &path) { m_edit->setText(path); }
    QLineEdit *edit() const { return m_edit; }

signals:
    void changed();

private:
    void choose();

    For m_for;
    QString m_name;
    QLineEdit *m_edit;
    QPushButton *m_choose;
};

} // namespace updraft::packager_ui

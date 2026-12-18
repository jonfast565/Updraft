#pragma once
#include "updraft/fleet_ui/Export.h"
#include <QFrame>
#include <QLabel>

namespace updraft::fleet_ui {

// A headline number: muted title, a large figure (tabular digits) and one muted detail line.
class UPDRAFT_FLEET_UI_EXPORT StatTile : public QFrame {
    Q_OBJECT
public:
    explicit StatTile(const QString &title, QWidget *parent = nullptr);
    void setValue(const QString &value, const QString &detail = {});
    QString value() const { return m_value->text(); }
    QString detail() const { return m_detail->text(); }

private:
    QLabel *m_title, *m_value, *m_detail;
};

} // namespace updraft::fleet_ui

#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui_style/FormDialog.h"

#include <QDateTime>

class QComboBox;
class QDateTimeEdit;
class QLineEdit;

namespace updraft::ui {

// Which channel a product follows. The agent does not send the policy's list, so the usual ones are offered and any
// other can be typed; the product's status says so when the policy has no such channel.
class UPDRAFT_UI_EXPORT ChannelForm : public ui_style::FormDialog {
    Q_OBJECT
public:
    ChannelForm(const QString &product, const QString &current, QWidget *parent = nullptr);
    QString channel() const;
    QComboBox *list() const { return m_list; }
    QLineEdit *other() const { return m_other; }
    static QString problem(const QString &channel);   // "" when it can be a channel's name

private:
    bool typed() const;
    QComboBox *m_list;
    QLineEdit *m_other;
};

// When an update is installed: a time to come, within the year the agent takes.
class UPDRAFT_UI_EXPORT InstallTimeForm : public ui_style::FormDialog {
    Q_OBJECT
public:
    InstallTimeForm(const QString &what, const QDateTime &suggested, QWidget *parent = nullptr);
    QDateTime at() const;
    QDateTimeEdit *edit() const { return m_edit; }
    static QString problem(const QDateTime &at, const QDateTime &now);

private:
    QDateTimeEdit *m_edit;
};

} // namespace updraft::ui

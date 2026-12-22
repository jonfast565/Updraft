#pragma once
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/Export.h"

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>

class QFormLayout;

namespace updraft::fleet_ui {

// Tags and the note of one machine, or tags to add to and take from several.
class UPDRAFT_FLEET_UI_EXPORT MachineAboutDialog : public QDialog {
    Q_OBJECT
public:
    // `machines`: as GET /admin/machines lists them, one or more; `known`: tags in use anywhere.
    MachineAboutDialog(const QJsonArray &machines, const QStringList &known, QWidget *parent = nullptr);

    // What to send: PUT /admin/machines/<id>/about for one, POST /admin/tags for several.
    QByteArray method() const;
    QString path() const;
    QJsonObject body() const;

    PickList *tags() const { return m_tags; }        // of the one machine, or to add
    PickList *removed() const { return m_removed; }  // null for one machine
    QPlainTextEdit *note() const { return m_note; }  // null for several
    QLabel *problem() const { return m_problem; }

    static QStringList tagsOf(const QJsonArray &machines);   // every tag in use, sorted
    void accept() override;                                  // only when the server would take it

private:
    void buildOne(QFormLayout *form, const QStringList &known);
    void buildSeveral(QFormLayout *form, const QStringList &known);
    static QStringList tidied(const PickList *list);
    QString whyNot() const;

    QJsonArray m_machines;
    PickList *m_tags, *m_removed = nullptr;
    QPlainTextEdit *m_note = nullptr;
    QLabel *m_problem;
};

} // namespace updraft::fleet_ui

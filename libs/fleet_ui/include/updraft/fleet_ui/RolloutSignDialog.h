#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"

#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>

namespace updraft::fleet_ui {

// One signature, with what will be signed in plain words: asks for the signing key, unless the fleet server signs. With `needReason` it also
// asks why the plan is overridden.
class UPDRAFT_FLEET_UI_EXPORT RolloutSignDialog : public QDialog {
    Q_OBJECT
public:
    struct Text { QString title, summary, warning, button; bool needReason = false, byServer = false; };
    explicit RolloutSignDialog(const Text &text, QWidget *parent = nullptr);
    keys::KeyRef key() const { return m_keyField->key(); }
    packager_ui::KeyField *keyField() const { return m_keyField; }
    QString reason() const { return m_reason->toPlainText().trimmed(); }
    QLabel *summary() const { return m_summary; }
    QLineEdit *keyEdit() const { return m_key; }
    QPlainTextEdit *reasonEdit() const { return m_reason; }
    QPushButton *signButton() const { return m_sign; }

protected:
    void changeEvent(QEvent *e) override;

private:
    void refresh();
    QFrame *m_callout = nullptr;
    bool m_needReason, m_byServer;
    QLabel *m_summary;
    QLineEdit *m_key;
    packager_ui::KeyField *m_keyField;
    QPlainTextEdit *m_reason;
    QPushButton *m_sign;
};

} // namespace updraft::fleet_ui

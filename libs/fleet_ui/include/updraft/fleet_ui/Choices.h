#pragma once
// Fields that offer what is already known instead of asking a person to type it: files, names machines report, and
// the checks after a script.

#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QStringList>
#include <QVBoxLayout>

#include <functional>

namespace updraft::fleet_ui {

// What was chosen before, in the app's own settings; without settings nothing is kept.
class UPDRAFT_FLEET_UI_EXPORT Recent {
public:
    static constexpr int kKept = 5;
    static void setSettings(QSettings *settings) { s_settings = settings; }
    static QStringList list(const QString &kind);
    static void add(const QString &kind, const QString &value);

private:
    static QSettings *s_settings;
};

// A file is picked, never typed: the field shows it, and the button offers the ones used before.
class UPDRAFT_FLEET_UI_EXPORT FileField {
public:
    // `kind` keeps its own list of files ("signing-key"); `name` is what a screen reader says.
    static QHBoxLayout *row(QLineEdit *edit, const QString &kind, const QString &name, const QString &filter = {});
    static packager_ui::KeyField *signingKey(QLineEdit *edit, const QString &name = QStringLiteral("Signing key file"), keys::Role role = keys::Role::Commands);
    static QStringList recent(const QString &kind);   // the ones still there

private:
    static void pick(QLineEdit *edit, const QString &kind, const QString &name, const QString &filter);
    static void fillMenu(class QMenu *menu, QLineEdit *edit, const QString &kind, const QString &name, const QString &filter);
};

// Values that may be typed but are mostly known: an editable list. Its line edit is the field.
class UPDRAFT_FLEET_UI_EXPORT KnownValues {
public:
    static QLineEdit *edit(QComboBox *box, const QString &name, const QString &hint = {});
    static void offer(QComboBox *box, const QStringList &values);   // keeps what is entered
};

// Tick what is known; "Add" takes a name nothing has reported yet.
class UPDRAFT_FLEET_UI_EXPORT PickList : public QWidget {
    Q_OBJECT
public:
    explicit PickList(const QString &name, QWidget *parent = nullptr);
    void offer(const QStringList &known);        // the choices; what is chosen stays chosen
    void setHint(const QString &hint) { m_add->setPlaceholderText(hint); }
    QString hint() const { return m_add->placeholderText(); }
    QStringList chosen() const;
    void setText(const QString &names);          // chosen, separated by spaces
    QString text() const { return chosen().join(u' '); }
    QListWidget *list() const { return m_list; }
    QLineEdit *addEdit() const { return m_add; }

signals:
    void changed();

private:
    void addTyped();
    void tick(const QString &name, bool on);
    QListWidget *m_list;
    QLineEdit *m_add;
    QPushButton *m_button;
};

// What must hold after a script, a row each. Its text is one check per line, as PushPlanner::parseChecks reads it.
class UPDRAFT_FLEET_UI_EXPORT ChecksEdit : public QWidget {
    Q_OBJECT
public:
    explicit ChecksEdit(QWidget *parent = nullptr);
    void setPlainText(const QString &lines);
    QString toPlainText() const;
    QPushButton *addButton() const { return m_add; }
    int count() const { return int(m_rows.size()); }

    struct Kind { QString id, label, hint; };
    static QList<Kind> kinds();                                                // what a check can look at
    static QString written(const QString &kind, const QString &value);         // a value as it stands in a line, and back
    static QString shown(const QString &kind, const QString &value);

signals:
    void changed();

private:
    struct Row { QWidget *box; QLineEdit *name; QComboBox *kind; QLineEdit *value; };
    void addRow(const QString &name, const QString &kind, const QString &value);
    void removeRow(QWidget *box);
    QList<Row> m_rows;
    QVBoxLayout *m_layout;
    QPushButton *m_add;
};

} // namespace updraft::fleet_ui

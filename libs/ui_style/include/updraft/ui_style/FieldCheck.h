#pragma once
#include "updraft/ui_style/Export.h"

#include <QLabel>
#include <QList>
#include <QPointer>
#include <QWidget>

#include <functional>

class QAbstractButton;

namespace updraft::ui_style {

// A field with its problem under it, checked as it is edited. `check` says what is wrong ("" = fine) and should be the
// validator the parser uses. A field nobody has touched yet shows nothing, but problem() already tells the form.
class UPDRAFT_UI_STYLE_EXPORT FieldCheck : public QWidget {
    Q_OBJECT
public:
    using Check = std::function<QString()>;
    FieldCheck(QWidget *field, Check check, QWidget *parent = nullptr);
    QString problem() const { return m_problem; }
    bool showsProblem() const { return !m_words->isHidden(); }
    QWidget *field() const { return m_field; }
    void touch();      // show the problem from now on (an imported file, a refused submit)
    void recheck();    // when the verdict hangs on something else that changed

signals:
    void checked();

private:
    void watch(QWidget *w);
    void edited();
    void changeEvent(QEvent *e) override;
    void show(const QString &problem);
    QWidget *m_field;
    Check m_check;
    QLabel *m_words;
    QString m_problem;
    bool m_touched = false;
};

// Holds a control back and says why beside it, not only in a tool tip.
class UPDRAFT_UI_STYLE_EXPORT Reason : public QLabel {
    Q_OBJECT
public:
    explicit Reason(QWidget *parent = nullptr);
    void hold(QWidget *control, const QString &why);   // "" lets it go
};

// Keeps a form's button disabled while a field has a problem, and names the first one.
class UPDRAFT_UI_STYLE_EXPORT FormChecks : public QObject {
    Q_OBJECT
public:
    FormChecks(QAbstractButton *accept, Reason *reason, QObject *parent = nullptr);
    FieldCheck *add(const QString &name, FieldCheck *check);
    void setBlocked(const QString &why);   // a reason that belongs to no field
    void update();
    QString firstProblem() const;

private:
    struct Entry { QString name; QPointer<FieldCheck> check; };
    QAbstractButton *m_accept;
    Reason *m_reason;
    QList<Entry> m_entries;
    QString m_blocked;
};

} // namespace updraft::ui_style

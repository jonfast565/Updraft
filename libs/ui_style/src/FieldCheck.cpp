#include "updraft/ui_style/FieldCheck.h"

#include "updraft/ui_style/Metrics.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractButton>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QVBoxLayout>

namespace updraft::ui_style {

FieldCheck::FieldCheck(QWidget *field, Check check, QWidget *parent)
    : QWidget(parent), m_field(field), m_check(std::move(check)), m_words(new QLabel)
{
    m_words->setTextFormat(Qt::PlainText);
    m_words->setWordWrap(true);
    m_words->hide();
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(Metrics::Tight);
    l->addWidget(field);
    l->addWidget(m_words);
    setFocusProxy(field);
    watch(field);
    m_problem = m_check();
}

void FieldCheck::watch(QWidget *w)
{
    if (auto *e = qobject_cast<QLineEdit *>(w)) connect(e, &QLineEdit::textChanged, this, &FieldCheck::edited);
    else if (auto *c = qobject_cast<QComboBox *>(w)) connect(c, &QComboBox::currentTextChanged, this, &FieldCheck::edited);
    else if (auto *t = qobject_cast<QPlainTextEdit *>(w)) connect(t, &QPlainTextEdit::textChanged, this, &FieldCheck::edited);
    else if (auto *s = qobject_cast<QSpinBox *>(w)) connect(s, &QSpinBox::valueChanged, this, &FieldCheck::edited);
    else if (auto *d = qobject_cast<QDateTimeEdit *>(w)) connect(d, &QDateTimeEdit::dateTimeChanged, this, &FieldCheck::edited);
    else if (auto *b = qobject_cast<QAbstractButton *>(w)) connect(b, &QAbstractButton::toggled, this, &FieldCheck::edited);
}

void FieldCheck::edited()
{
    m_touched = true;
    recheck();
}

void FieldCheck::touch() { edited(); }

void FieldCheck::recheck()
{
    m_problem = m_check();
    show(m_touched ? m_problem : QString());
    emit checked();
}

void FieldCheck::show(const QString &problem)
{
    QPalette p = palette();
    p.setColor(QPalette::WindowText, toneColor(Tone::Danger, window()->palette()));
    m_words->setPalette(p);
    m_words->setText(problem);
    m_words->setVisible(!problem.isEmpty());
    m_field->setAccessibleDescription(problem);
}

void FieldCheck::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && showsProblem())
        QMetaObject::invokeMethod(this, [this] { if (showsProblem()) show(m_problem); }, Qt::QueuedConnection);   // once the window has the new palette
}

Reason::Reason(QWidget *parent) : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    setWordWrap(true);
    setProperty("muted", true);
    hide();
}

void Reason::hold(QWidget *control, const QString &why)
{
    control->setEnabled(why.isEmpty());
    control->setAccessibleDescription(why);
    setText(why);
    setVisible(!why.isEmpty());
}

FormChecks::FormChecks(QAbstractButton *accept, Reason *reason, QObject *parent) : QObject(parent), m_accept(accept), m_reason(reason) {}

FieldCheck *FormChecks::add(const QString &name, FieldCheck *check)
{
    m_entries.append({name, check});
    connect(check, &FieldCheck::checked, this, &FormChecks::update);
    update();
    return check;
}

void FormChecks::setBlocked(const QString &why)
{
    m_blocked = why;
    update();
}

QString FormChecks::firstProblem() const
{
    for (const Entry &e : m_entries)
        if (e.check && e.check->isEnabled() && !e.check->isHidden() && !e.check->problem().isEmpty()) return e.name + QStringLiteral(": ") + e.check->problem();
    return m_blocked;
}

void FormChecks::update() { m_reason->hold(m_accept, firstProblem()); }

} // namespace updraft::ui_style

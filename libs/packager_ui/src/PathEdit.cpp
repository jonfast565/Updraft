#include "updraft/packager_ui/PathEdit.h"

#include <QFileDialog>
#include <QHBoxLayout>

namespace updraft::packager_ui {

PathEdit::PathEdit(For what, const QString &name, QWidget *parent)
    : QWidget(parent), m_for(what), m_name(name), m_edit(new QLineEdit), m_choose(new QPushButton(QStringLiteral("Choose…")))
{
    m_edit->setAccessibleName(name);
    m_choose->setAccessibleName(QStringLiteral("Choose the %1").arg(name.toLower()));
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_edit, 1);
    l->addWidget(m_choose);
    setFocusProxy(m_edit);
    connect(m_edit, &QLineEdit::textChanged, this, &PathEdit::changed);
    connect(m_choose, &QPushButton::clicked, this, &PathEdit::choose);
}

void PathEdit::choose()
{
    const QString chosen = m_for == For::File ? QFileDialog::getOpenFileName(this, m_name, path()) : QFileDialog::getExistingDirectory(this, m_name, path());
    if (!chosen.isEmpty()) setPath(chosen);
}

} // namespace updraft::packager_ui

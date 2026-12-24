#include "updraft/ui/JobLog.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Metrics.h"

#include <QClipboard>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace updraft::ui {

using ui_style::Metrics;

JobLog::JobLog(QWidget *parent) : QWidget(parent), m_text(new QPlainTextEdit), m_toggle(new QToolButton), m_copy(new QToolButton)
{
    for (QToolButton *b : {m_toggle, m_copy}) b->setObjectName(QStringLiteral("flat"));
    m_toggle->setCheckable(true);
    m_toggle->setIcon(ui_style::icon(ui_style::Glyph::Details));
    m_toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_copy->setText(tr("Copy"));
    m_copy->setAccessibleName(tr("Copy the details"));
    m_text->setObjectName(QStringLiteral("log"));
    m_text->setAccessibleName(tr("Details of the install"));
    m_text->setReadOnly(true);
    m_text->setMaximumBlockCount(2000);
    m_text->setMaximumHeight(130);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *row = new QHBoxLayout;
    row->addWidget(m_toggle);
    row->addStretch(1);
    row->addWidget(m_copy);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(Metrics::Tight);
    l->addLayout(row);
    l->addWidget(m_text);
    connect(m_toggle, &QToolButton::toggled, this, &JobLog::refresh);
    connect(m_copy, &QToolButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_text->toPlainText()); });
    refresh();
}

void JobLog::add(int job, const QString &line)
{
    if (job != m_job) {
        m_job = job;
        m_text->clear();
        m_last.clear();
    }
    if (!line.isEmpty() && line != m_last) m_text->appendPlainText(m_last = line);
    refresh();
}

void JobLog::refresh()
{
    const bool open = m_toggle->isChecked();
    setVisible(!m_text->document()->isEmpty());
    m_toggle->setText(open ? tr("Hide details") : tr("Show details"));
    m_text->setVisible(open);
    m_copy->setVisible(open);
}

} // namespace updraft::ui

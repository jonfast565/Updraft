#include "updraft/fleet_ui/ResultsView.h"
#include "updraft/base/Text.h"
#include "updraft/ui_style/Theme.h"

#include <QClipboard>
#include <QEvent>
#include <QFileDialog>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QScrollBar>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using results::Group;
using results::Groups;
using results::IgnoreRules;
using results::ResultFile;
using results::Row;
using State = results::Row::State;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }
QString clean(const std::string &s) { return ResultsRead::clean(s); }

// A poll that changes nothing leaves the reader's place and selection alone.
void setText(QPlainTextEdit *pane, const QString &text)
{
    if (pane->toPlainText() == text) return;
    const int at = pane->verticalScrollBar()->value();
    pane->setPlainText(text);
    pane->verticalScrollBar()->setValue(at);
}

// A cell that sorts as a number when it is one.
class Cell : public QTableWidgetItem {
public:
    explicit Cell(const QString &text) : QTableWidgetItem(text) { setFlags(flags() & ~Qt::ItemIsEditable); }
    bool operator<(const QTableWidgetItem &o) const override
    {
        bool a = false, b = false;
        const double x = text().toDouble(&a), y = o.text().toDouble(&b);
        return a && b ? x < y : a != b ? a : text().localeAwareCompare(o.text()) < 0;
    }
};

} // namespace

// ---- the view -------------------------------------------------------------------------------------------------------

QTableWidget *ResultsView::table(const QStringList &columns, const QString &name)
{
    auto *t = new QTableWidget(0, int(columns.size()));
    t->setHorizontalHeaderLabels(columns);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setTabKeyNavigation(false);
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->setAccessibleName(name);
    return t;
}

QPlainTextEdit *ResultsView::pane(const QString &name)
{
    auto *p = new QPlainTextEdit;
    p->setReadOnly(true);
    p->setLineWrapMode(QPlainTextEdit::NoWrap);
    p->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    p->setTabChangesFocus(true);
    p->setAccessibleName(name);
    return p;
}

ResultsView::ResultsView(QWidget *parent)
    : QWidget(parent), m_title(new QLabel), m_progress(new QLabel), m_note(new QLabel), m_groupNames(new QLabel), m_tabs(new QTabWidget), m_search(new QLineEdit),
      m_values(new QLineEdit), m_outcome(new QComboBox), m_ring(new QComboBox), m_groupMachine(new QComboBox), m_blanks(new QCheckBox(QStringLiteral("trailing blanks"))),
      m_names(new QCheckBox(QStringLiteral("machine names"))), m_difference(new QCheckBox(QStringLiteral("Difference from the largest group"))),
      m_summary(pane(QStringLiteral("Summary of the results"))), m_groupText(pane(QStringLiteral("Output of the selected group"))),
      m_machineText(pane(QStringLiteral("Output of the selected machine"))), m_groupTable(table({"Machines", "What they came to"}, QStringLiteral("Groups of machines"))),
      m_machineTable(table({"Machine", "Outcome", "Exit code", "Seconds", "Failed checks", "Output"}, QStringLiteral("Results per machine"))),
      m_valueTable(table({"Machine"}, QStringLiteral("One value per machine"))), m_copy(new QPushButton(QStringLiteral("Copy"))), m_save(new QPushButton(QStringLiteral("Save…")))
{
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_title->setAccessibleName(QStringLiteral("What was pushed"));
    m_progress->setAccessibleName(QStringLiteral("How many machines have finished"));
    m_note->setAccessibleName(QStringLiteral("About these results"));
    m_note->setProperty("muted", true);
    m_groupNames->setAccessibleName(QStringLiteral("Machines in the selected group"));
    for (QLabel *l : {m_title, m_progress, m_note, m_groupNames}) { l->setTextFormat(Qt::PlainText); l->setWordWrap(true); }
    m_search->setPlaceholderText(QStringLiteral("Search names and all output"));
    m_search->setAccessibleName(QStringLiteral("Search the results"));
    m_search->setClearButtonEnabled(true);
    m_outcome->setAccessibleName(QStringLiteral("Show machines that"));
    m_outcome->addItem(QStringLiteral("Every outcome"), -1);
    for (const State s : Row::states()) m_outcome->addItem(q(Row::stateLabel(s)), int(s));
    m_ring->setAccessibleName(QStringLiteral("Ring"));
    m_ring->addItem(QStringLiteral("All rings"), -1);
    m_ring->hide();
    m_difference->setAccessibleName(QStringLiteral("Show the difference from the largest group"));
    m_blanks->setAccessibleName(QStringLiteral("Ignore trailing blanks when grouping"));
    m_names->setAccessibleName(QStringLiteral("Ignore machine names when grouping"));
    m_values->setPlaceholderText(QStringLiteral("also: serial=*, pid *"));
    m_values->setAccessibleName(QStringLiteral("Ignore values that follow these words when grouping"));
    m_groupMachine->setAccessibleName(QStringLiteral("Machine of the group to show"));
    m_copy->setAccessibleName(QStringLiteral("Copy these results"));
    m_save->setAccessibleName(QStringLiteral("Save these results to a file"));
    m_save->setToolTip(QStringLiteral("As text, CSV or JSON. The file is readable only by you: output can hold secrets."));
    for (QTableWidget *t : {m_groupTable, m_machineTable}) t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_groupTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_groupTable->horizontalHeaderItem(1)->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_groupTable->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_machineTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);

    auto *filters = new QHBoxLayout;
    filters->addWidget(m_search, 1);
    for (QWidget *w : std::initializer_list<QWidget *>{m_outcome, m_ring, m_copy, m_save}) filters->addWidget(w);
    auto *ignoring = new QHBoxLayout;
    ignoring->addWidget(new QLabel(QStringLiteral("Ignore when grouping:")));
    for (QWidget *w : std::initializer_list<QWidget *>{m_blanks, m_names, m_values}) ignoring->addWidget(w);
    ignoring->setStretchFactor(m_values, 1);

    auto *groupDetail = new QWidget;
    auto *gl = new QVBoxLayout(groupDetail);
    gl->setContentsMargins(0, 0, 0, 0);
    auto *pick = new QHBoxLayout;
    pick->addWidget(m_groupMachine);
    pick->addWidget(m_difference);
    pick->addStretch(1);
    gl->addWidget(m_groupNames);
    gl->addLayout(pick);
    gl->addWidget(m_groupText, 1);
    auto *groups = new QSplitter(Qt::Horizontal);
    groups->addWidget(m_groupTable);
    groups->addWidget(groupDetail);
    groups->setSizes({400, 560});
    auto *machines = new QSplitter(Qt::Vertical);
    machines->addWidget(m_machineTable);
    machines->addWidget(m_machineText);
    for (QSplitter *s : {groups, machines}) { s->setChildrenCollapsible(false); s->setStretchFactor(1, 1); }
    auto *groupsPage = new QWidget;
    auto *pl = new QVBoxLayout(groupsPage);
    pl->addLayout(ignoring);
    pl->addWidget(groups, 1);
    m_tabs->setAccessibleName(QStringLiteral("Ways to see the results"));
    m_tabs->addTab(m_summary, QStringLiteral("Summary"));
    m_tabs->addTab(groupsPage, QStringLiteral("Groups"));
    m_tabs->addTab(machines, QStringLiteral("Machines"));
    m_tabs->addTab(m_valueTable, QStringLiteral("Values"));
    m_tabs->setTabToolTip(TableTab, QStringLiteral("When every machine printed one line or one JSON object"));

    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    for (QWidget *w : {m_title, m_progress}) l->addWidget(w);
    l->addLayout(filters);
    m_openKey = new QPushButton(QStringLiteral("Open with key…"));
    m_openKey->setAccessibleName(QStringLiteral("Open the encrypted output with a signing key"));
    m_openKey->hide();
    connect(m_openKey, &QPushButton::clicked, this, &ResultsView::keyRequested);
    auto *about = new QHBoxLayout;
    about->addWidget(m_note, 1);
    about->addWidget(m_openKey);
    l->addLayout(about);
    l->addWidget(m_tabs, 1);

    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, &ResultsView::work);
    const auto again = [this] { m_working = true; m_soon.start(); };
    connect(m_search, &QLineEdit::textChanged, this, again);
    connect(m_values, &QLineEdit::textChanged, this, again);
    for (QComboBox *b : {m_outcome, m_ring}) connect(b, &QComboBox::currentIndexChanged, this, again);
    for (QCheckBox *b : {m_blanks, m_names}) connect(b, &QCheckBox::toggled, this, again);
    connect(m_groupTable, &QTableWidget::itemSelectionChanged, this, &ResultsView::showGroup);
    connect(m_groupMachine, &QComboBox::currentIndexChanged, this, &ResultsView::showGroupText);
    connect(m_difference, &QCheckBox::toggled, this, &ResultsView::showGroupText);
    connect(m_machineTable, &QTableWidget::itemSelectionChanged, this, &ResultsView::showMachine);
    connect(m_copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(text()); });
    connect(m_save, &QPushButton::clicked, this, &ResultsView::askSave);
    clear(QStringLiteral("Nothing to show yet."));
}

void ResultsView::clear(const QString &why, Blank)
{
    m_report = m_incoming = {};
    m_texts.reset();
    m_only.clear();
    m_soon.stop();
    m_job.cancel();
    m_which.clear();
    m_groups.clear();
    m_table.reset();
    m_working = false;
    render();
    m_title->setText(why);
}

void ResultsView::setReport(const results::Report &report, std::shared_ptr<const results::TextStore> texts, const QString &problem)
{
    m_incoming = report;
    m_texts = std::move(texts);
    m_title->setText(clean(report.title));
    m_progress->setText(ResultsRead::progress(report));
    m_progress->setStyleSheet(QStringLiteral("color: %1;").arg(ui_style::toneColor(ResultsRead::progressTone(report), palette()).name()));
    if (int(report.rings.size()) + 1 != m_ring->count()) {
        const QSignalBlocker block(m_ring);
        const int keep = ring();
        m_ring->clear();
        m_ring->addItem(QStringLiteral("All rings"), -1);
        for (int i = 0; i < int(report.rings.size()); ++i) m_ring->addItem(q(report.rings[std::size_t(i)].name), i);
        m_ring->setCurrentIndex(qMax(0, m_ring->findData(keep)));
    }
    m_ring->setVisible(!report.rings.empty());
    m_note->setToolTip(problem);
    m_note->setProperty("problem", problem);
    m_working = true;
    if (!m_soon.isActive()) m_soon.start();
}

void ResultsView::onlyMachines(const QStringList &ids)
{
    m_only = ids;
    if (!m_incoming.rows.empty()) work();
}

IgnoreRules ResultsView::ignore() const { return {m_blanks->isChecked(), m_names->isChecked(), IgnoreRules::parse(m_values->text().toStdString())}; }

ResultsRead::Filter ResultsView::filter() const { return {m_outcome->currentData().toInt(), ring(), m_only, m_search->text(), ignore()}; }

ResultFile::Options ResultsView::options() const
{
    ResultFile::Options o;
    o.grouped = m_tabs->currentIndex() != MachinesTab;
    o.ignore = ignore();
    o.which = m_which;
    return o;
}

void ResultsView::work()
{
    if (!m_texts) return;
    m_working = true;
    m_job.start([this, report = m_incoming, texts = m_texts, filter = filter()](const std::atomic<bool> &cancelled) {
        const auto a = ResultsRead::answer(report, *texts, filter, cancelled);
        if (!a) return BackgroundJob::Finish();
        return BackgroundJob::Finish([this, a, report] {
            m_report = report;   // together with the rows and groups that point into it
            m_which = std::move(a->which);
            m_groups = std::move(a->groups);
            m_table = std::move(a->table);
            m_working = false;
            render();
        });
    });
}

void ResultsView::render()
{
    QStringList notes;
    if (const QString p = m_note->property("problem").toString(); !p.isEmpty()) notes << p;
    if (!m_report.rows.empty() && m_which.size() != m_report.rows.size()) notes << QStringLiteral("Showing %1 of %2 machines.").arg(m_which.size()).arg(m_report.rows.size());
    if (const std::string s = ignore().text(); !s.empty() && Groups::outputFirst(m_report)) notes << q(s);
    const bool sealed = std::any_of(m_report.rows.begin(), m_report.rows.end(), [](const results::Row &r) { return r.text == results::Row::Text::Sealed; });
    if (sealed) notes << QStringLiteral("Some output is encrypted.");
    m_openKey->setVisible(sealed);
    m_note->setText(notes.join(u' '));
    m_note->setVisible(!notes.isEmpty());
    const bool byOutput = Groups::outputFirst(m_report);
    for (QWidget *w : std::initializer_list<QWidget *>{m_blanks, m_names, m_values}) w->setEnabled(byOutput);
    m_copy->setEnabled(!m_which.empty());
    m_save->setEnabled(!m_which.empty());
    showSummary();
    showGroups();
    showMachines();
    showValues();
}

void ResultsView::showSummary() { setText(m_summary, m_report.rows.empty() && m_report.pushes.empty() ? QString() : clean(ResultFile::summaryText(m_report, ring()))); }

void ResultsView::showGroups()
{
    const auto *chosen = m_groupTable->currentRow() >= 0 ? m_groupTable->item(m_groupTable->currentRow(), 0) : nullptr;
    const QByteArray keep = chosen ? chosen->data(Qt::UserRole).toByteArray() : QByteArray();
    {
        const QSignalBlocker block(m_groupTable);
        m_groupTable->setRowCount(0);
        int select = 0;
        for (const Group &g : m_groups) {
            const int row = m_groupTable->rowCount();
            m_groupTable->insertRow(row);
            const QString label = clean(g.label);
            m_groupTable->setItem(row, 0, new Cell(QString::number(g.rows.size())));
            m_groupTable->setItem(row, 1, new Cell(label));
            m_groupTable->item(row, 1)->setToolTip(label);
            m_groupTable->item(row, 0)->setForeground(ui_style::toneColor(ResultsRead::toneOf(m_report.rows[g.rows[0]].state), palette()));
            m_groupTable->item(row, 0)->setData(Qt::UserRole, QByteArray::fromStdString(g.key));
            if (QByteArray::fromStdString(g.key) == keep) select = row;
        }
        if (!m_groups.empty()) m_groupTable->selectRow(select);
    }
    showGroup();
}

void ResultsView::showGroup()
{
    const int at = m_groupTable->currentRow();
    const bool some = at >= 0 && at < int(m_groups.size());
    const QString keep = m_groupMachine->currentText();
    {
        const QSignalBlocker block(m_groupMachine);
        m_groupMachine->clear();
        QStringList names;
        if (some) for (const std::size_t i : m_groups[std::size_t(at)].rows) { m_groupMachine->addItem(clean(m_report.rows[i].name), qulonglong(i)); names << clean(m_report.rows[i].name); }
        m_groupMachine->setCurrentIndex(qMax(0, m_groupMachine->findText(keep)));
        m_groupNames->setText(ResultsRead::named(names));
    }
    m_groupMachine->setEnabled(m_groupMachine->count() > 0);
    m_difference->setEnabled(some && at > 0 && m_groups[std::size_t(at)].hasText && m_groups[0].hasText);
    showGroupText();
}

void ResultsView::showGroupText()
{
    const int at = m_groupTable->currentRow();
    if (at < 0 || at >= int(m_groups.size()) || m_groupMachine->count() == 0) { m_groupText->clear(); return; }
    const Row &r = m_report.rows[std::size_t(m_groupMachine->currentData().toULongLong())];
    if (!m_difference->isEnabled() || !m_difference->isChecked()) { setText(m_groupText, ResultsRead::outputOf(r, m_texts.get())); return; }
    setText(m_groupText, ResultsRead::difference(m_report, m_groups[0], r, m_texts.get()));
}

void ResultsView::showMachines()
{
    const auto selected = m_machineTable->selectedItems();
    const QString keep = selected.isEmpty() ? QString() : m_machineTable->item(selected.first()->row(), 0)->data(Qt::UserRole + 1).toString();
    {
        const QSignalBlocker block(m_machineTable);
        m_machineTable->setSortingEnabled(false);
        m_machineTable->setRowCount(int(m_which.size()));
        int row = 0, select = 0;
        for (const std::size_t i : m_which) {
            const Row &r = m_report.rows[i];
            const QStringList cells{clean(r.name), clean(r.stateText()), r.exitCode ? QString::number(*r.exitCode) : QString(), r.seconds ? QString::number(*r.seconds) : QString(),
                                    clean(base::Text::join(r.failedChecks, ", ")), q(Row::textName(r.text))};
            for (int c = 0; c < cells.size(); ++c) m_machineTable->setItem(row, c, new Cell(cells[c]));
            m_machineTable->item(row, 0)->setData(Qt::UserRole, qulonglong(i));
            m_machineTable->item(row, 0)->setData(Qt::UserRole + 1, q(r.command + "/" + r.machine));
            m_machineTable->item(row, 1)->setForeground(ui_style::toneColor(ResultsRead::toneOf(r.state), palette()));
            if (q(r.command + "/" + r.machine) == keep) select = row;
            ++row;
        }
        if (row > 0) m_machineTable->selectRow(select);
        m_machineTable->setSortingEnabled(false);
    }
    showMachine();
}

void ResultsView::showMachine()
{
    const auto sel = m_machineTable->selectedItems();
    if (sel.isEmpty()) { m_machineText->clear(); return; }
    setText(m_machineText, ResultsRead::outputOf(m_report.rows[std::size_t(m_machineTable->item(sel.first()->row(), 0)->data(Qt::UserRole).toULongLong())], m_texts.get()));
}

void ResultsView::showValues()
{
    m_tabs->setTabEnabled(TableTab, m_table.has_value());
    m_valueTable->setSortingEnabled(false);
    m_valueTable->setRowCount(0);
    if (!m_table) return;
    QStringList header{QStringLiteral("Machine")};
    for (const std::string &c : m_table->columns) header << clean(c);
    m_valueTable->setColumnCount(int(header.size()));
    m_valueTable->setHorizontalHeaderLabels(header);
    m_valueTable->setRowCount(int(m_table->entries.size()));
    for (int row = 0; row < m_valueTable->rowCount(); ++row) {
        const auto &e = m_table->entries[std::size_t(row)];
        m_valueTable->setItem(row, 0, new Cell(clean(m_report.rows[e.row].name)));
        for (std::size_t c = 0; c < e.values.size(); ++c) m_valueTable->setItem(row, int(c) + 1, new Cell(clean(e.values[c])));
    }
    m_valueTable->setSortingEnabled(true);
    m_valueTable->sortItems(0);
    m_valueTable->resizeColumnsToContents();
}

QString ResultsView::text() const { return m_texts ? ResultsRead::copied(m_report, *m_texts, options()) : QString(); }

void ResultsView::askSave()
{
    QString filter = ResultsRead::filters().first();
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save results (readable only by you: output can hold secrets)"), QStringLiteral("results.txt"),
                                                      ResultsRead::filters().join(QStringLiteral(";;")), &filter);
    if (!path.isEmpty()) save(path, ResultsRead::formatOf(path, filter));
}

void ResultsView::save(const QString &path, ResultFile::Format format)
{
    if (!m_texts || m_which.empty()) return;
    ResultFile::Options o = options();
    o.format = format;
    m_saving.start([this, report = m_report, texts = m_texts, o, path](const std::atomic<bool> &) {
        bool ok = false;
        const QString message = ResultsRead::save(path, report, *texts, o, &ok);
        return BackgroundJob::Finish([this, ok, message] { emit saved(ok, message); });
    });
}

void ResultsView::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && m_texts) setReport(results::Report(m_incoming), m_texts, m_note->property("problem").toString());
}

// ---- a window ------------------------------------------------------------------------------------------------------

ResultsWindow::ResultsWindow(QtFleetClient *client, QWidget *parent)
    : QWidget(parent, Qt::Window), m_view(new ResultsView), m_watcher(new ResultsWatcher(client, m_view, this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QStringLiteral("Results"));
    resize(980, 700);
    setStyleSheet(ui_style::styleSheet(palette()));
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(16, 14, 16, 14);
    l->addWidget(m_view);
    connect(m_view, &ResultsView::keyRequested, client, &QtFleetClient::keyWanted);
    connect(m_view, &ResultsView::saved, this, [this](bool ok, const QString &message) { if (!ok) QMessageBox::warning(this, QStringLiteral("Results"), message); });
}

void ResultsWindow::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) setStyleSheet(ui_style::styleSheet(palette()));
}

} // namespace updraft::fleet_ui

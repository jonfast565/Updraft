#include "updraft/ide_ui/RequirementsPanel.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QScrollArea>

namespace updraft::ide_ui {

using ui_style::Glyph;
using ui_style::InfoBubble;
using ui_style::Tone;
using uds::FormSource;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }

struct Named { const char *id, *text; };
constexpr Named kSystems[] = {{"windows", "Windows"}, {"macos", "macOS"}, {"linux", "Linux"}};
constexpr Named kRuntimes[] = {{"vcredist-x64", "Visual C++ (x64)"}, {"vcredist-arm64", "Visual C++ (ARM64)"}, {"vcredist-x86", "Visual C++ (x86)"},
                               {"dotnet", ".NET"}, {"dotnet-desktop", ".NET Desktop"}, {"aspnetcore", "ASP.NET Core"}};

QLabel *heading(const QString &text)
{
    auto *l = new QLabel(text);
    QFont f = l->font();
    f.setBold(true);
    l->setFont(f);
    return l;
}

// A titled box. The first column and the version fields are as wide in each, so that they line up.
constexpr int kNameWidth = 150, kVersionWidth = 190;
QFrame *card(QLayout *content)
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("card"));
    content->setContentsMargins(14, 10, 10, 12);
    f->setLayout(content);
    return f;
}

QLabel *atLeast()
{
    auto *l = new QLabel(QStringLiteral("at least"));
    l->setProperty("muted", true);
    return l;
}

// "macos>=12" in its two parts
std::pair<QString, QString> parts(const std::string &value)
{
    const QString s = q(value);
    const qsizetype at = s.indexOf(QLatin1String(">="));
    return at < 0 ? std::pair{s, QString()} : std::pair{s.left(at), s.mid(at + 2)};
}

std::string joined(const std::string &name, const std::string &version) { return version.empty() ? name : name + ">=" + version; }

} // namespace

RequirementsPanel::RequirementsPanel(QWidget *parent)
    : QWidget(parent), m_disk(new QLineEdit), m_memory(new QLineEdit), m_rowLayout(new QVBoxLayout), m_add(new QPushButton(QStringLiteral("Add"))),
      m_check(new QPushButton(QStringLiteral("Check this computer"))), m_results(new QListWidget), m_message(new QLabel)
{
    auto *form = new QWidget;
    auto *f = new QVBoxLayout(form);
    f->setContentsMargins(0, 8, 0, 8);
    f->setSpacing(10);
    f->addWidget(buildSystems());
    f->addWidget(buildSizes());
    f->addWidget(buildPrograms());
    f->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setAccessibleName(QStringLiteral("System requirements"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(form);
    m_message->setAccessibleName(QStringLiteral("Why the change was not made"));
    m_message->setObjectName(QStringLiteral("callout"));
    m_message->setMargin(6);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setWordWrap(true);
    m_message->hide();
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(scroll, 1);
    l->addWidget(m_message);
    l->addWidget(buildCheck());
    setScript({});
}

QWidget *RequirementsPanel::buildSystems()
{
    auto *l = new QGridLayout;
    l->setColumnMinimumWidth(0, kNameWidth);
    auto *head = InfoBubble::beside(heading(QStringLiteral("Systems")), QStringLiteral("systems"),
                                    QStringLiteral("Tick the systems it runs on, with the oldest version if that matters. None ticked: it isn't checked. "
                                                   "Windows 11 is 10.0.22000 and Windows 10 is 10.0; on Linux it is the version of the kernel."));
    l->addLayout(head, 0, 0, 1, 4);
    int row = 1;
    for (const Named &s : kSystems) {
        auto *box = new QCheckBox(QLatin1String(s.text));
        box->setObjectName(QStringLiteral("os-") + QLatin1String(s.id));
        auto *version = new QLineEdit;
        version->setObjectName(QStringLiteral("version-") + QLatin1String(s.id));
        version->setAccessibleName(QStringLiteral("Oldest version of %1").arg(QLatin1String(s.text)));
        version->setPlaceholderText(QStringLiteral("Any version"));
        l->addWidget(box, row, 0);
        l->addWidget(atLeast(), row, 1);
        version->setFixedWidth(kVersionWidth);
        l->addWidget(version, row++, 2);
        connect(box, &QCheckBox::clicked, this, &RequirementsPanel::applySystems);
        connect(version, &QLineEdit::editingFinished, this, &RequirementsPanel::applySystems);
    }
    l->setColumnStretch(3, 1);
    return card(l);
}

QWidget *RequirementsPanel::buildSizes()
{
    auto *l = new QGridLayout;
    l->setColumnMinimumWidth(0, kNameWidth);
    l->addWidget(heading(QStringLiteral("Hardware")), 0, 0, 1, 4);
    int row = 1;
    for (const auto &[edit, name, kind, example] : {std::tuple{m_memory, "Memory", "memory", "Any, or 4 GB"}, {m_disk, "Free disk space", "diskspace", "Any, or 500 MB"}}) {
        edit->setAccessibleName(QLatin1String(name));
        edit->setPlaceholderText(QLatin1String(example));
        edit->setFixedWidth(kVersionWidth);
        l->addWidget(new QLabel(QLatin1String(name)), row, 0);
        l->addWidget(atLeast(), row, 1);
        l->addWidget(edit, row++, 2);
        connect(edit, &QLineEdit::editingFinished, this, [this, edit = edit, kind = kind] { applySize(kind, edit); });
    }
    l->setColumnStretch(3, 1);
    return card(l);
}

QWidget *RequirementsPanel::buildPrograms()
{
    auto *menu = new QMenu(m_add);
    for (const Named &r : kRuntimes) menu->addAction(QLatin1String(r.text), this, [this, id = r.id] { add(QStringLiteral("runtime"), QLatin1String(id)); });
    menu->addSeparator();
    menu->addAction(QStringLiteral("Other program"), this, [this] { add(QStringLiteral("command"), QStringLiteral("program")); });
    m_add->setMenu(menu);
    m_add->setAccessibleName(QStringLiteral("Add a program it needs"));
    auto *l = new QVBoxLayout;
    auto *head = InfoBubble::beside(heading(QStringLiteral("Other programs")), QStringLiteral("other programs"),
                                    QStringLiteral("Runtimes and programs that have to be there, with the oldest version that will do. Another program is looked for by its "
                                                   "command, as in python3. To bring a runtime's installer along, add /installer to its line in the script."));
    head->addWidget(m_add);
    l->addLayout(head);
    m_rowLayout->setContentsMargins(0, 0, 0, 0);
    l->addLayout(m_rowLayout);
    return card(l);
}

QWidget *RequirementsPanel::buildCheck()
{
    m_results->setAccessibleName(QStringLiteral("What this computer has"));
    m_results->setWordWrap(true);
    m_results->setMaximumHeight(170);
    m_results->hide();
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(InfoBubble::beside(m_check, QStringLiteral("the check"),
                                    QStringLiteral("Does here what setup does before it installs, and changes nothing. It runs the commands that find the programs, "
                                                   "and the script's own Requires check functions.")));
    l->addWidget(m_results);
    connect(m_check, &QPushButton::clicked, this, &RequirementsPanel::checkHere);
    connect(&m_job, &ui_style::BackgroundJob::finished, this, [this] { m_check->setEnabled(true); });
    return w;
}

// ---- from the script ------------------------------------------------------------------------------------------------

void RequirementsPanel::setScript(const QString &script)
{
    if (m_source && script == m_script) return;
    m_script = script;
    m_source = std::make_unique<FormSource>(script.toStdString());
    m_message->hide();
    m_results->hide();   // it was about the script as it was
    fill();
}

bool RequirementsPanel::hasLine(int line) const
{
    const auto &all = m_source->requirements();
    return std::any_of(all.begin(), all.end(), [line](const Requirement &r) { return r.line == line; });
}

int RequirementsPanel::only(const char *kind) const
{
    const auto &all = m_source->requirements();
    for (std::size_t i = 0; i < all.size(); ++i) if (all[i].kind == kind && all[i].editable && all[i].always) return int(i);
    return -1;
}

bool RequirementsPanel::inForm(int index) const { return index == only("os") || index == only("memory") || index == only("diskspace"); }

void RequirementsPanel::fill()
{
    m_filling = true;
    const auto &all = m_source->requirements();
    const int os = only("os");
    for (const Named &s : kSystems) {
        QString version;
        bool on = false;
        if (os >= 0) for (const std::string &v : all[std::size_t(os)].values)
            if (const auto [name, from] = parts(v); name.compare(QLatin1String(s.id), Qt::CaseInsensitive) == 0) { on = true; version = from; }
        systemBox(QLatin1String(s.id))->setChecked(on);
        versionEdit(QLatin1String(s.id))->setText(version);
        versionEdit(QLatin1String(s.id))->setEnabled(on);
    }
    for (const auto &[edit, kind] : {std::pair{m_memory, "memory"}, std::pair{m_disk, "diskspace"}}) {
        const int at = only(kind);
        edit->setText(at < 0 ? QString() : q(all[std::size_t(at)].values.front()));
    }
    fillRows();
    m_filling = false;
}

// The rows stay while they stand for the same things: the click that ended an edit may be on one of them.
void RequirementsPanel::fillRows()
{
    QStringList shape;
    QList<int> indexes;
    const auto &all = m_source->requirements();
    for (int i = 0; i < int(all.size()); ++i) {
        if (inForm(i)) continue;
        const Requirement &r = all[std::size_t(i)];
        shape << q(r.kind) + (r.editable ? (r.kind == "command" ? QString() : title(r)) : QStringLiteral("!") + title(r));
        indexes << i;
    }
    if (shape != m_shape) { m_shape = shape; rebuildRows(indexes); }
    for (int n = 0; n < m_rows.size(); ++n) {
        Row &row = m_rows[n];
        row.index = indexes[n];
        const Requirement &r = all[std::size_t(row.index)];
        if (!row.version) continue;
        const auto [name, version] = parts(r.values.front());
        row.name->setText(name);
        row.version->setText(r.kind == "command" ? version : r.values.size() > 1 ? q(r.values[1]) : QString());
    }
}

void RequirementsPanel::rebuildRows(const QList<int> &indexes)
{
    for (const Row &r : std::as_const(m_rows)) { r.box->disconnect(this); r.box->hide(); r.box->deleteLater(); }
    m_rows.clear();
    for (const int i : indexes) {
        m_rows << makeRow(i);
        m_rowLayout->addWidget(m_rows.last().box);
    }
}

QString RequirementsPanel::title(const Requirement &r)
{
    if (r.kind == "runtime" && !r.values.empty()) {
        for (const Named &n : kRuntimes) if (r.values.front() == n.id) return QLatin1String(n.text);
        return q(r.values.front());
    }
    QStringList values;
    for (const std::string &v : r.values) values << q(v);
    return (r.kind == "check" ? QStringLiteral("Own check") : q(r.kind)) + QStringLiteral(": ") + values.join(QStringLiteral(", "));
}

RequirementsPanel::Row RequirementsPanel::makeRow(int index)
{
    const Requirement &r = m_source->requirements()[std::size_t(index)];
    Row row{new QWidget, nullptr, nullptr, new QToolButton, index};
    const int n = int(m_rows.size());
    auto *l = new QHBoxLayout(row.box);
    l->setContentsMargins(0, 0, 0, 0);
    const QString what = title(r);
    if (r.editable && (r.kind == "runtime" || r.kind == "command")) {
        row.name = new QLineEdit;
        row.name->setAccessibleName(QStringLiteral("Command of the program"));
        row.version = new QLineEdit;
        row.version->setAccessibleName(QStringLiteral("Oldest version"));
        row.version->setPlaceholderText(QStringLiteral("Any version"));
        auto *name = r.kind == "runtime" ? static_cast<QWidget *>(new QLabel(what)) : row.name;
        if (r.kind == "runtime") { row.name->setParent(row.box); row.name->hide(); }
        name->setFixedWidth(kNameWidth);
        row.version->setFixedWidth(kVersionWidth);
        l->addWidget(name);
        l->addWidget(atLeast());
        l->addWidget(row.version);
        l->addStretch(1);
        for (QLineEdit *e : {row.name, row.version}) connect(e, &QLineEdit::editingFinished, this, [this, n] { applyRow(n); });
    } else {
        auto *label = new QLabel(r.editable ? what : what + QStringLiteral(" · Edit in the script"));
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        l->addWidget(label, 1);
    }
    row.remove->setObjectName(QStringLiteral("flat"));
    row.remove->setIcon(ui_style::icon(Glyph::Cancel));
    row.remove->setAccessibleName(QStringLiteral("Remove %1").arg(r.kind == "command" ? QStringLiteral("program") : what));
    row.remove->setToolTip(QStringLiteral("Remove"));
    row.remove->setEnabled(r.editable);
    connect(row.remove, &QToolButton::clicked, this, [this, n] { ask(m_source->removeRequirement(m_rows[n].index)); });
    l->addWidget(row.remove);
    return row;
}

// ---- to the script --------------------------------------------------------------------------------------------------

std::string RequirementsPanel::typedVersion(const QLineEdit *e) { return e->text().trimmed().toStdString(); }

// The one line of a kind: made, changed, or taken away when there is nothing to ask for.
void RequirementsPanel::set(const char *kind, const std::vector<std::string> &values)
{
    const int at = only(kind);
    Requirement r;
    if (at >= 0) r = m_source->requirements()[std::size_t(at)];
    if (r.values == values) { m_message->hide(); return; }
    r.kind = kind;
    r.values = values;
    ask(values.empty() ? m_source->removeRequirement(at) : at < 0 ? m_source->addRequirement(r) : m_source->changeRequirement(at, r));
}

void RequirementsPanel::applySystems()
{
    if (m_filling) return;
    std::vector<std::string> values;
    for (const Named &s : kSystems) {
        const bool on = systemBox(QLatin1String(s.id))->isChecked();
        versionEdit(QLatin1String(s.id))->setEnabled(on);
        if (on) values.push_back(joined(s.id, typedVersion(versionEdit(QLatin1String(s.id)))));
    }
    // the same ones in another order or case are left as they were written
    if (const int at = only("os"); at >= 0) {
        std::vector<std::string> now;
        for (const std::string &v : m_source->requirements()[std::size_t(at)].values) now.push_back(q(v).toLower().toStdString());
        std::vector<std::string> then = values;
        std::sort(now.begin(), now.end());
        std::sort(then.begin(), then.end());
        if (now == then) return;
    }
    set("os", values);
}

void RequirementsPanel::applySize(const char *kind, QLineEdit *edit)
{
    if (m_filling) return;
    const std::string text = edit->text().trimmed().toStdString();
    set(kind, text.empty() ? std::vector<std::string>() : std::vector<std::string>{text});
}

void RequirementsPanel::applyRow(int row)
{
    if (m_filling || row >= m_rows.size()) return;
    const Row &w = m_rows[row];
    Requirement r = m_source->requirements()[std::size_t(w.index)];
    const std::vector<std::string> before = r.values;
    const std::string version = typedVersion(w.version);
    if (r.kind == "command") r.values = {joined(w.name->text().trimmed().toStdString(), version)};
    else if (version.empty()) r.values.resize(1);
    else r.values = {r.values.front(), version};
    if (r.values != before) ask(m_source->changeRequirement(w.index, r));
}

void RequirementsPanel::add(const QString &kind, const QString &name)
{
    Requirement r;
    r.kind = kind.toStdString();
    r.values = {name.toStdString()};
    if (!ask(m_source->addRequirement(r)) || m_rows.isEmpty()) return;
    QLineEdit *next = kind == QLatin1String("command") ? m_rows.last().name : m_rows.last().version;
    if (next) { next->setFocus(); next->selectAll(); }
}

void RequirementsPanel::commit()
{
    applySystems();
    applySize("memory", m_memory);
    applySize("diskspace", m_disk);
    for (int i = 0; i < m_rows.size(); ++i) if (m_rows[i].version) applyRow(i);
}

// The script comes back through setScript() while `changed` is emitted.
bool RequirementsPanel::ask(const FormSource::Change &change)
{
    if (change.ok()) {
        emit changed(change.edits);
        if (!change.edits.front().lines.empty()) emit lineWanted(change.edits.front().line + int(change.edits.front().lines.size()) - 1);
        return true;
    }
    m_message->setText(q(change.error));
    ui_style::Callout::apply(m_message, Tone::Warning);
    m_message->show();
    return false;
}

// ---- this computer --------------------------------------------------------------------------------------------------

void RequirementsPanel::checkHere()
{
    commit();
    if (!m_build || m_job.running()) return;
    m_check->setEnabled(false);
    m_job.start([this, script = m_build()] {
        const auto found = ScriptBuild::checkHere(script);
        return std::function<void()>([this, found] {
            std::vector<std::pair<bool, QString>> lines;
            for (const auto &r : found.results) lines.emplace_back(r.met, r.met ? q(r.what + " (here: " + r.found + ")") : q(r.message));
            showResults(lines, q(found.error));
            emit checked();
        });
    });
}

void RequirementsPanel::showResults(const std::vector<std::pair<bool, QString>> &lines, const QString &error)
{
    m_results->clear();
    const auto line = [this](Glyph glyph, Tone tone, const QString &text) { m_results->addItem(new QListWidgetItem(ui_style::icon(glyph, ui_style::toneColor(tone, palette())), text)); };
    if (!error.isEmpty()) line(Glyph::Alert, Tone::Danger, error);
    else if (lines.empty()) line(Glyph::Info, Tone::Accent, QStringLiteral("Nothing is required."));
    for (const auto &[met, text] : lines) line(met ? Glyph::Check : Glyph::Alert, met ? Tone::Success : Tone::Danger, text);
    m_results->show();
}

} // namespace updraft::ide_ui

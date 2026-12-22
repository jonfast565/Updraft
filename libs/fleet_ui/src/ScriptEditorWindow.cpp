#include "updraft/fleet_ui/ScriptEditorWindow.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet_ui/WorkControls.h"
#include "updraft/ui_style/Theme.h"

#include <QCloseEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>
#include <QSplitter>
#include <QVBoxLayout>

#include <cmath>

namespace updraft::fleet_ui {

using Eol = ScriptText::Eol;
using fleet::ScriptLanguages;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
constexpr int kDraftEveryMs = 1500;
}

ScriptEditorWindow::ScriptEditorWindow(const QString &draftsDir, QWidget *parent)
    : QMainWindow(parent), m_drafts(draftsDir), m_edit(new ScriptEdit), m_find(new ScriptFindBar(m_edit)), m_targets(new ScriptTargetPanel), m_language(new QComboBox),
      m_eol(new QComboBox), m_indent(new QComboBox), m_origin(new QLabel), m_status(new QLabel), m_size(new QLabel), m_syntax(new QLabel), m_warnings(new QListWidget),
      m_bottom(new QTabWidget), m_live(new ScriptOutputView), m_results(new ResultsView), m_run(new QPushButton(QStringLiteral("Run…"))),
      m_again(new QPushButton(QStringLiteral("Run again"))), m_stage(new QPushButton(QStringLiteral("Stage this instead…"))), m_check(new QPushButton(QStringLiteral("Check syntax"))),
      m_stop(new QPushButton(QStringLiteral("Stop"))), m_stopAll(new QPushButton(QStringLiteral("Stop everywhere")))
{
    setAccessibleName(QStringLiteral("Script editor"));
    resize(1240, 860);
    setStyleSheet(ui_style::styleSheet(palette()));
    for (const auto &d : ScriptLanguages::all()) m_language->addItem(q(d.name), q(d.id));
    m_language->setAccessibleName(QStringLiteral("Language"));
    m_eol->setAccessibleName(QStringLiteral("Line ends"));
    m_eol->addItem(QStringLiteral("LF"), int(Eol::Lf));
    m_eol->addItem(QStringLiteral("CRLF"), int(Eol::Crlf));
    m_indent->setAccessibleName(QStringLiteral("Indent with"));
    for (const auto &[text, width] : {std::pair{"4 spaces", 4}, {"2 spaces", 2}, {"8 spaces", 8}, {"Tabs", -4}}) m_indent->addItem(QLatin1String(text), width);

    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(m_targets, 1);
    auto *buttons = new QHBoxLayout;
    m_run->setObjectName(QStringLiteral("primary"));
    m_run->setAccessibleName(QStringLiteral("Run the script on the chosen machines"));
    m_again->setAccessibleName(QStringLiteral("Run again on the same machines"));
    m_stage->setAccessibleName(QStringLiteral("Stage this script in rings instead"));
    buttons->addWidget(m_run, 1);
    buttons->addWidget(m_again, 1);
    rl->addLayout(buttons);
    rl->addWidget(m_stage);
    auto *left = new QSplitter(Qt::Vertical);
    left->addWidget(buildEditor());
    left->addWidget(buildBottom());
    left->setStretchFactor(0, 1);
    left->setSizes({560, 230});
    auto *all = new QSplitter(Qt::Horizontal);
    all->addWidget(left);
    all->addWidget(right);
    all->setStretchFactor(0, 1);
    all->setSizes({880, 330});
    for (QSplitter *s : {left, all}) { s->setChildrenCollapsible(false); s->setHandleWidth(10); }
    auto *central = new QWidget;
    auto *l = new QVBoxLayout(central);
    l->setContentsMargins(14, 10, 14, 12);
    l->addWidget(all);
    setCentralWidget(central);
    buildMenus();

    connect(m_run, &QPushButton::clicked, this, &ScriptEditorWindow::runRequested);
    connect(m_again, &QPushButton::clicked, this, &ScriptEditorWindow::runAgainRequested);
    connect(m_stage, &QPushButton::clicked, this, &ScriptEditorWindow::stageRequested);
    connect(m_edit->document(), &QTextDocument::contentsChanged, this, &ScriptEditorWindow::onChanged);
    connect(m_edit->document(), &QTextDocument::modificationChanged, this, [this] { title(); showOrigin(); });
    connect(m_edit, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        const QTextCursor c = m_edit->textCursor();
        m_status->setText(QStringLiteral("Line %1, column %2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1));
    });
    connect(m_language, &QComboBox::currentIndexChanged, this, [this] {
        m_edit->setInterpreter(interpreter());
        m_targets->setInterpreter(interpreter());
        fillTemplates();
        m_syntax->clear();
        refresh();
    });
    connect(m_eol, &QComboBox::currentIndexChanged, this, [this] { if (!m_setting) m_edit->document()->setModified(true); onChanged(); });
    connect(m_indent, &QComboBox::currentIndexChanged, this, [this] { const int w = m_indent->currentData().toInt(); m_edit->setIndent(qAbs(w), w < 0); });
    connect(m_targets, &ScriptTargetPanel::changed, this, &ScriptEditorWindow::refresh);
    connect(m_warnings, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) { if (const int line = it->data(Qt::UserRole).toInt(); line > 0) m_edit->goToLine(line); });
    m_soon.setSingleShot(true);
    m_soon.setInterval(250);
    connect(&m_soon, &QTimer::timeout, this, &ScriptEditorWindow::refresh);
    m_draftSoon.setSingleShot(true);
    m_draftSoon.setInterval(kDraftEveryMs);
    connect(&m_draftSoon, &QTimer::timeout, this, &ScriptEditorWindow::keepDraft);
    m_ask = [this] {
        const auto answer = QMessageBox::question(this, QStringLiteral("Unsaved changes"), QStringLiteral("Save the changes to this script?"),
                                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        return answer == QMessageBox::Save ? Unsaved::Save : answer == QMessageBox::Discard ? Unsaved::Discard : Unsaved::Cancel;
    };
    setRunAgain({});
    newScript(QStringLiteral("bash"));
    askRecover();
}

// ---- layout ---------------------------------------------------------------------------------------------------------

QWidget *ScriptEditorWindow::buildEditor()
{
    m_origin->setTextFormat(Qt::PlainText);
    m_origin->setWordWrap(true);
    m_origin->setAccessibleName(QStringLiteral("Where this script came from"));
    m_origin->hide();
    m_status->setAccessibleName(QStringLiteral("Cursor position"));
    m_size->setAccessibleName(QStringLiteral("Size of the script against the limit"));
    m_syntax->setAccessibleName(QStringLiteral("Result of the syntax check"));
    m_syntax->setTextFormat(Qt::PlainText);
    m_syntax->setWordWrap(true);
    m_check->setAccessibleName(QStringLiteral("Check the syntax on this computer"));
    m_check->setToolTip(QStringLiteral("Asks the interpreter on this computer, in a mode that runs none of the script."));
    connect(m_check, &QPushButton::clicked, this, &ScriptEditorWindow::checkSyntax);
    auto *bar = new QHBoxLayout;
    for (const auto &[text, box] : {std::pair{"Language", m_language}, {"Line ends", m_eol}, {"Indent", m_indent}}) {
        bar->addWidget(new QLabel(QLatin1String(text)));
        bar->addWidget(box);
    }
    bar->addStretch(1);
    bar->addWidget(m_check);
    auto *foot = new QHBoxLayout;
    foot->addWidget(m_status);
    foot->addWidget(m_syntax, 1);
    foot->addWidget(m_size);
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(bar);
    l->addWidget(m_origin);
    l->addWidget(m_edit, 1);
    l->addWidget(m_find);
    l->addLayout(foot);
    return w;
}

QWidget *ScriptEditorWindow::buildBottom()
{
    m_warnings->setAccessibleName(QStringLiteral("Warnings about this script"));
    m_warnings->setWordWrap(true);
    m_stop->setAccessibleName(QStringLiteral("Stop the script on the selected machine"));
    m_stopAll->setAccessibleName(QStringLiteral("Stop the script on every machine it was sent to"));
    auto *live = new QWidget;
    auto *l = new QVBoxLayout(live);
    auto *row = new QHBoxLayout;
    row->addWidget(m_stop);
    row->addWidget(m_stopAll);
    row->addStretch(1);
    l->addLayout(row);
    l->addWidget(m_live, 1);
    connect(m_stop, &QPushButton::clicked, this, [this] { emit stopRequested(false); });
    connect(m_stopAll, &QPushButton::clicked, this, [this] { emit stopRequested(true); });
    connect(m_live, &ScriptOutputView::resultsChanged, this, &ScriptEditorWindow::updateStop);
    connect(m_live, &ScriptOutputView::machineSelected, this, &ScriptEditorWindow::updateStop);
    m_bottom->setAccessibleName(QStringLiteral("Warnings, live output and results"));
    m_bottom->addTab(m_warnings, QStringLiteral("Warnings"));
    m_bottom->addTab(live, QStringLiteral("Live output"));
    m_bottom->addTab(m_results, QStringLiteral("Results"));
    updateStop();
    return m_bottom;
}

void ScriptEditorWindow::updateStop()
{
    const auto running = [](const QJsonObject &m) { QJsonObject j = m; j.insert(QStringLiteral("action"), QStringLiteral("run-script")); return !m.isEmpty() && JobControls::of(j).stop; };
    bool any = false;
    for (const QJsonValue &v : m_live->machines()) any = any || running(v.toObject());
    m_stop->setEnabled(running(m_live->selectedResult()));
    m_stopAll->setEnabled(any);
}

void ScriptEditorWindow::buildMenus()
{
    const auto add = [this](QMenu *menu, const QString &text, const QKeySequence &keys, auto then) {
        QAction *a = menu->addAction(text);
        a->setShortcut(keys);
        connect(a, &QAction::triggered, this, then);
        return a;
    };
    using K = QKeySequence;
    QMenu *file = menuBar()->addMenu(QStringLiteral("&File"));
    add(file, QStringLiteral("&New"), K::New, [this] { if (mayReplace()) newScript(interpreter()); });
    m_templates = file->addMenu(QStringLiteral("New from &template"));
    add(file, QStringLiteral("&Open…"), K::Open, [this] { chooseOpen(); });
    m_recent = file->addMenu(QStringLiteral("Open &recent"));
    connect(m_recent, &QMenu::aboutToShow, this, &ScriptEditorWindow::fillRecent);
    file->addSeparator();
    add(file, QStringLiteral("&Save"), K::Save, [this] { save(); });
    add(file, QStringLiteral("Save &as…"), K::SaveAs, [this] { chooseSave(); });
    file->addSeparator();
    add(file, QStringLiteral("&Close"), K::Close, [this] { close(); });

    QMenu *edit = menuBar()->addMenu(QStringLiteral("&Edit"));
    add(edit, QStringLiteral("&Undo"), K::Undo, [this] { m_edit->undo(); });
    add(edit, QStringLiteral("&Redo"), K::Redo, [this] { m_edit->redo(); });
    edit->addSeparator();
    add(edit, QStringLiteral("&Find…"), K::Find, [this] { m_find->open(false); });
    add(edit, QStringLiteral("Find &next"), K::FindNext, [this] { m_find->nextButton()->click(); });
    add(edit, QStringLiteral("Find &previous"), K::FindPrevious, [this] { m_find->previousButton()->click(); });
    add(edit, QStringLiteral("R&eplace…"), K(QStringLiteral("Ctrl+Alt+F")), [this] { m_find->open(true); });
    add(edit, QStringLiteral("&Go to line…"), K(QStringLiteral("Ctrl+L")), [this] { goToLineDialog(); });
    edit->addSeparator();
    add(edit, QStringLiteral("&Indent"), K(QStringLiteral("Ctrl+]")), [this] { m_edit->indentSelection(); });
    add(edit, QStringLiteral("Unin&dent"), K(QStringLiteral("Ctrl+[")), [this] { m_edit->unindentSelection(); });
    add(edit, QStringLiteral("&Comment or uncomment"), K(QStringLiteral("Ctrl+/")), [this] { m_edit->toggleComment(); });
    add(edit, QStringLiteral("Comp&lete word"), {}, [this] { m_edit->complete(); });

    QMenu *view = menuBar()->addMenu(QStringLiteral("&View"));
    add(view, QStringLiteral("Zoom &in"), K::ZoomIn, [this] { m_edit->zoomIn(1); });
    add(view, QStringLiteral("Zoom &out"), K::ZoomOut, [this] { m_edit->zoomOut(1); });
    add(view, QStringLiteral("&Normal size"), K(QStringLiteral("Ctrl+0")), [this] { m_edit->resetZoom(); });

    QMenu *run = menuBar()->addMenu(QStringLiteral("&Run"));
    add(run, QStringLiteral("&Run…"), K(QStringLiteral("Ctrl+Return")), [this] { m_run->click(); });
    add(run, QStringLiteral("Run &again"), K(QStringLiteral("Ctrl+Shift+Return")), [this] { m_again->click(); });
    add(run, QStringLiteral("&Check syntax"), K(QStringLiteral("Ctrl+Shift+K")), [this] { checkSyntax(); });
}

void ScriptEditorWindow::fillTemplates()
{
    if (!m_templates) return;
    m_templates->clear();
    for (const fleet::ScriptTemplate &t : fleet::ScriptTemplate::of(interpreter().toStdString()))
        connect(m_templates->addAction(q(t.name)), &QAction::triggered, this, [this, t] { if (mayReplace()) newScript(q(t.interpreter), t.body); });
}

void ScriptEditorWindow::fillRecent()
{
    m_recent->clear();
    for (const QString &path : m_drafts.recent()) {
        connect(m_recent->addAction(QFileInfo(path).fileName() + QStringLiteral("  –  ") + QFileInfo(path).path()), &QAction::triggered, this, [this, path] {
            if (!mayReplace()) return;
            if (const QString why = openFile(path); !why.isEmpty()) QMessageBox::warning(this, QStringLiteral("Open"), why);
        });
    }
    if (m_recent->isEmpty()) m_recent->addAction(QStringLiteral("No recent files"))->setEnabled(false);
}

// ---- the text and its file ------------------------------------------------------------------------------------------

void ScriptEditorWindow::setContent(const QString &text, const QString &interpreter, Eol eol, const QString &path, const QString &origin)
{
    m_setting = true;
    m_draftSoon.stop();
    m_drafts.discard();
    m_path = path;
    m_originText = origin;
    m_edit->setPlainText(text);
    setInterpreter(interpreter);
    m_eol->setCurrentIndex(m_eol->findData(int(eol)));
    m_edit->document()->setModified(false);
    m_syntax->clear();
    m_setting = false;
    title();
    showOrigin();
    refresh();
}

void ScriptEditorWindow::setInterpreter(const QString &interpreter)
{
    const int at = m_language->findData(interpreter);
    if (at < 0) return;
    m_language->setCurrentIndex(at);
    m_edit->setInterpreter(interpreter);
    m_targets->setInterpreter(interpreter);
    fillTemplates();
}

void ScriptEditorWindow::newScript(const QString &interpreter, const std::string &body)
{
    const auto *d = ScriptLanguages::find(interpreter.toStdString());
    const auto loaded = ScriptText::load(QByteArray::fromStdString(body), d ? d->eol : Eol::Lf);
    m_bom = false;
    setContent(loaded.text, interpreter, loaded.eol, {}, {});
    m_edit->setFocus();
}

QString ScriptEditorWindow::openFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("Can't open %1: %2.").arg(path, f.errorString());
    const QByteArray bytes = f.read(ScriptText::kMaxOpen + 1);
    const auto detected = ScriptLanguages::detect(path.toStdString(), std::string_view(bytes.constData(), std::size_t(bytes.size())));
    const QString language = detected.id.empty() ? interpreter() : q(detected.id);
    const auto loaded = ScriptText::load(bytes, ScriptLanguages::find(language.toStdString())->eol);
    if (!loaded.error.isEmpty()) return QStringLiteral("%1 can't be edited here. %2").arg(QFileInfo(path).fileName(), loaded.error);
    QStringList notes;
    if (detected.id.empty()) notes << QStringLiteral("Choose its language: %1.").arg(q(detected.reason()));
    if (!loaded.note.isEmpty()) notes << loaded.note;
    if (loaded.bom) notes << QStringLiteral("It starts with a byte order mark, which is kept in the file but never sent.");
    setContent(loaded.text, language, loaded.eol, path, notes.join(u' '));
    m_bom = loaded.bom;
    if (!loaded.note.isEmpty()) m_edit->document()->setModified(true);   // it is no longer what the file holds
    m_drafts.addRecent(path);
    return {};
}

QString ScriptEditorWindow::openText(const QString &interpreter, const QByteArray &body, const QString &origin)
{
    const auto loaded = ScriptText::load(body, Eol::Lf);
    if (!loaded.error.isEmpty()) return QStringLiteral("That script can't be edited here. %1").arg(loaded.error);
    m_bom = false;
    setContent(loaded.text, interpreter, loaded.eol, {}, loaded.note.isEmpty() ? origin : origin + u' ' + loaded.note);
    return {};
}

bool ScriptEditorWindow::save() { return m_path.isEmpty() ? chooseSave() : saveTo(m_path); }

bool ScriptEditorWindow::chooseSave()
{
    const auto *d = ScriptLanguages::find(interpreter().toStdString());
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save script"), m_path.isEmpty() ? QStringLiteral("script.") + q(d->extensions[0]) : m_path);
    return !path.isEmpty() && saveTo(path);
}

bool ScriptEditorWindow::saveTo(const QString &path)
{
    QSaveFile f(path);
    const QByteArray bytes = (m_bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + body();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        QMessageBox::warning(this, QStringLiteral("Save"), QStringLiteral("Couldn't save %1: %2.").arg(path, f.errorString()));
        return false;
    }
    m_path = path;
    m_edit->document()->setModified(false);
    m_draftSoon.stop();
    m_drafts.discard();
    m_drafts.addRecent(path);
    title();
    return true;
}

void ScriptEditorWindow::chooseOpen()
{
    if (!mayReplace()) return;
    QStringList patterns;
    for (const auto &d : ScriptLanguages::all()) for (const std::string &e : d.extensions) if (const QString p = QStringLiteral("*.") + q(e); !patterns.contains(p)) patterns << p;
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open script"), {}, QStringLiteral("Scripts (%1);;All files (*)").arg(patterns.join(u' ')));
    if (path.isEmpty()) return;
    if (const QString why = openFile(path); !why.isEmpty()) QMessageBox::warning(this, QStringLiteral("Open"), why);
}

bool ScriptEditorWindow::mayReplace()
{
    if (!m_edit->document()->isModified()) return true;
    const Unsaved answer = m_ask();
    if (answer == Unsaved::Cancel) return false;
    return answer == Unsaved::Discard || save();
}

void ScriptEditorWindow::closeEvent(QCloseEvent *e)
{
    if (!mayReplace()) { e->ignore(); return; }
    if (m_edit->document()->isModified()) newScript(interpreter());   // thrown away on purpose: no draft of it stays
    m_draftSoon.stop();
    m_drafts.discard();
    QMainWindow::closeEvent(e);
}

// Text an editor that is gone never saved, with a word about it. It counts as unsaved until it is.
void ScriptEditorWindow::askRecover()
{
    const auto d = m_drafts.recover();
    if (!d) return;
    const ScriptDraft draft = *d;
    setContent(draft.text, draft.interpreter, draft.crlf ? Eol::Crlf : Eol::Lf, draft.path, {});
    m_bom = draft.bom;
    m_originText = QStringLiteral("Recovered: this text was not saved when the editor last ended%1. Save it, or start a new script to throw it away. Until then it is kept in a file only you can read.")
                       .arg(draft.path.isEmpty() ? QString() : QStringLiteral(" (from %1)").arg(draft.path));
    m_edit->document()->setModified(true);
    keepDraft();
    showOrigin();
}

void ScriptEditorWindow::keepDraft()
{
    if (!m_edit->document()->isModified()) return;
    m_drafts.save({QString::fromUtf8(ScriptText::bytes(*m_edit->document(), Eol::Lf)), interpreter(), m_path, eol() == Eol::Crlf, m_bom});
}

void ScriptEditorWindow::title()
{
    setWindowTitle((m_path.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_path).fileName()) + QStringLiteral("[*] – Script editor"));
    setWindowModified(m_edit->document()->isModified());
}

void ScriptEditorWindow::showOrigin()
{
    const bool edited = m_edit->document()->isModified() && !m_originText.isEmpty();
    m_origin->setText(edited ? m_originText + QStringLiteral(" Edited since.") : m_originText);
    m_origin->setVisible(!m_originText.isEmpty());
}

// ---- what can be said about it --------------------------------------------------------------------------------------

void ScriptEditorWindow::onChanged()
{
    if (m_setting) return;
    m_syntax->clear();
    m_soon.start();
    if (m_edit->document()->isModified() && !m_draftSoon.isActive()) m_draftSoon.start();
}

std::vector<fleet::ScriptWarning> ScriptEditorWindow::warnings() const
{
    std::vector<std::string> platforms;
    for (const QString &p : ScriptReach::platforms(m_targets->machines(), m_targets->target())) platforms.push_back(p.toStdString());
    return fleet::ScriptLint::check(interpreter().toStdString(), body().toStdString(), platforms);
}

int ScriptEditorWindow::fullness() const
{
    fleet::Command c;
    QString why;
    c.action = fleet::CommandAction::RunScript;
    c.id = std::string(20, 'x');
    c.serial = 1'000'000'000;
    c.script.interpreter = interpreter().toStdString();
    c.script.body = body().toStdString();
    m_targets->limits(&c.script, &why);
    const PushTarget t = m_targets->target();
    c.allMachines = t.all;
    c.machines = t.machines;
    c.hostGroups = t.groups;
    const double text = double(c.script.body.size()) / fleet::Script::kMaxBody, whole = double(fleet::CommandCodec::encode(c).size()) / fleet::CommandCodec::kMaxPayloadBytes;
    return int(std::ceil(qMax(text, whole) * 100));
}

void ScriptEditorWindow::refresh()
{
    const qsizetype size = body().size();
    const int full = fullness();
    m_size->setText(QStringLiteral("%1 of %2 KiB (%3%)").arg(double(size) / 1024, 0, 'f', 1).arg(fleet::Script::kMaxBody / 1024).arg(full));
    m_size->setToolTip(QStringLiteral("The script may be 48 KiB, and the whole command, with its arguments, checks and named machines, 64 KiB once written as JSON."));
    const auto tone = full > 100 ? ui_style::Tone::Danger : full > 85 ? ui_style::Tone::Warning : ui_style::Tone::None;
    m_size->setStyleSheet(tone == ui_style::Tone::None ? QString() : QStringLiteral("color: %1;").arg(ui_style::toneColor(tone, palette()).name()));
    m_size->setAccessibleDescription(full > 100 ? QStringLiteral("Too large to send") : QString());
    const auto found = warnings();
    m_warnings->clear();
    for (const fleet::ScriptWarning &w : found) (new QListWidgetItem(q(w.text), m_warnings))->setData(Qt::UserRole, w.line);
    if (found.empty()) (new QListWidgetItem(QStringLiteral("No warnings."), m_warnings))->setFlags(Qt::ItemIsEnabled);
    m_bottom->setTabText(WarningsTab, found.empty() ? QStringLiteral("Warnings") : QStringLiteral("Warnings (%1)").arg(found.size()));
    m_run->setEnabled(size > 0 && full <= 100 && !m_targets->target().isEmpty());
    m_stage->setEnabled(size > 0 && full <= 100);
}

std::optional<ScriptRunRequest> ScriptEditorWindow::request(QString *why) const
{
    ScriptRunRequest r;
    r.script.interpreter = interpreter().toStdString();
    r.script.body = body().toStdString();
    r.target = m_targets->target();
    r.validMinutes = m_targets->validMinutes();
    r.name = m_path.isEmpty() ? QString() : QFileInfo(m_path).fileName();
    if (!m_targets->limits(&r.script, why)) return std::nullopt;
    if (r.script.body.empty()) { *why = QStringLiteral("The script is empty."); return std::nullopt; }
    return r;
}

void ScriptEditorWindow::checkSyntax()
{
    m_syntax->setText(QStringLiteral("Checking…"));
    m_checking.start([this, id = interpreter().toStdString(), text = body().toStdString()](const std::atomic<bool> &cancelled) {
        const auto r = fleet::ScriptSyntax::check(id, text, [&cancelled] { return cancelled.load(); });
        return BackgroundJob::Finish([this, r] {
            using S = fleet::ScriptSyntax::State;
            const QString first = q(r.text).section(u'\n', 0, 1);
            m_syntax->setText(r.state == S::Ok ? QStringLiteral("Syntax OK, says %1 on this computer.").arg(q(r.checker)) : r.state == S::Problems ? QStringLiteral("%1: %2").arg(q(r.checker), first)
                                                                                                                    : QStringLiteral("Not checked. %1").arg(first));
            m_syntax->setToolTip(q(r.text));
        });
    });
}

// ---- running --------------------------------------------------------------------------------------------------------

void ScriptEditorWindow::setRunAgain(const QString &where)
{
    m_again->setEnabled(!where.isEmpty());
    m_again->setToolTip(where.isEmpty() ? QStringLiteral("Nothing has run from this editor yet.") : QStringLiteral("On %1").arg(where));
}

void ScriptEditorWindow::say(const QString &text) { m_syntax->setText(text); }

void ScriptEditorWindow::showSent(const QString &text)
{
    say(text);
    m_bottom->setCurrentIndex(LiveTab);
}

void ScriptEditorWindow::goToLineDialog()
{
    bool ok = false;
    const int line = QInputDialog::getInt(this, QStringLiteral("Go to line"), QStringLiteral("Line (1 to %1):").arg(m_edit->blockCount()), m_edit->textCursor().blockNumber() + 1, 1,
                                          m_edit->blockCount(), 1, &ok);
    if (ok) m_edit->goToLine(line);
}

void ScriptEditorWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) { setStyleSheet(ui_style::styleSheet(palette())); refresh(); }
}

} // namespace updraft::fleet_ui

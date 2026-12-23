#include "updraft/ide_ui/IdeWindow.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/ide_ui/BuildDialog.h"
#include "updraft/ide_ui/UdsLanguage.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/SetupWizard.h"
#include "updraft/ui_style/Icons.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBlock>
#include <QUrl>

namespace updraft::ide_ui {

using code_edit::ScriptEdit;
using code_edit::ScriptFindBar;
using code_edit::ScriptText;
using ui_style::Glyph;
using ui_style::Tone;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }

constexpr auto kTemplate = R"(; What it is
Product "my-app"
Name "My App"
Version "1.0.0"
InstallDir "$APPDIR/My App"
RequestExecutionLevel user

; The wizard
Page welcome
Page directory
Page instfiles
Page finish

; What it does
Section "My App" MAIN /required
  SetOutPath "$INSTDIR"
  File /r "*"
  AddUninstallEntry "my-app" "$NAME" "$VERSION" "My Company" "updraft-setup --uninstall $INSTDIR"
SectionEnd
)";
}

// A wizard that is walked through: its package and its made-up computer go when it does.
struct IdeWindow::Preview {
    base::ScratchDir folder;
    std::unique_ptr<setup::SetupSession> session;
    std::unique_ptr<setup_ui::SetupWizard> wizard;
};

IdeWindow::IdeWindow(QSettings *settings, QWidget *parent)
    : QMainWindow(parent), m_settings(settings), m_edit(new ScriptEdit), m_find(new ScriptFindBar(m_edit)), m_designer(new FormDesigner), m_requirements(new RequirementsPanel), m_tabs(new QTabWidget), m_problems(new QListWidget),
      m_count(new QLabel), m_position(new QLabel), m_message(new QLabel), m_messageFrame(new QFrame), m_preview(new QPushButton(QStringLiteral("Preview"))),
      m_build(new QPushButton(QStringLiteral("Build…"))), m_reveal(new QPushButton(QStringLiteral("Show in folder")))
{
    setAccessibleName(QStringLiteral("Updraft IDE"));
    resize(1240, 860);
    m_tabs->setAccessibleName(QStringLiteral("Forms"));
    m_tabs->addTab(m_designer, QStringLiteral("Wizard pages"));
    m_tabs->addTab(m_requirements, QStringLiteral("Requirements"));
    m_edit->setIndent(2, false);
    m_edit->setSuggests(true);
    m_edit->setLanguage(std::make_shared<UdsLanguage>());

    auto *left = new QWidget;
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->addWidget(m_edit, 1);
    ll->addWidget(m_find);
    auto *sides = new QSplitter(Qt::Horizontal);
    sides->addWidget(left);
    sides->addWidget(m_tabs);
    sides->setStretchFactor(0, 3);
    sides->setStretchFactor(1, 2);
    sides->setSizes({640, 560});
    sides->setChildrenCollapsible(false);
    sides->setHandleWidth(14);
    auto *all = m_split = new QSplitter(Qt::Vertical);
    all->addWidget(sides);
    all->addWidget(buildBottom());
    all->setStretchFactor(0, 1);
    all->setSizes({640, 90});
    all->setHandleWidth(10);
    all->setChildrenCollapsible(false);
    auto *inside = new QWidget;
    auto *l = new QVBoxLayout(inside);
    l->setContentsMargins(14, 10, 14, 10);
    l->addWidget(buildBar());
    l->addWidget(m_messageFrame);
    l->addWidget(all, 1);
    setCentralWidget(inside);
    buildMenus();
    setStyleSheet(ui_style::styleSheet(palette()));

    m_soon.setSingleShot(true);
    m_soon.setInterval(350);
    connect(&m_soon, &QTimer::timeout, this, &IdeWindow::check);
    connect(m_edit, &QPlainTextEdit::textChanged, &m_soon, qOverload<>(&QTimer::start));
    connect(m_edit->document(), &QTextDocument::modificationChanged, this, &IdeWindow::title);
    connect(m_edit, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        const QTextCursor c = m_edit->textCursor();
        m_position->setText(QStringLiteral("Line %1, column %2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1));
        if (!m_following && m_edit->hasFocus() && !m_soon.isActive()) follow(c.blockNumber() + 1);
    });
    connect(m_designer, &FormDesigner::changed, this, &IdeWindow::apply);
    connect(m_designer, &FormDesigner::lineWanted, this, &IdeWindow::moveTo);
    connect(m_requirements, &RequirementsPanel::changed, this, &IdeWindow::apply);
    connect(m_requirements, &RequirementsPanel::lineWanted, this, &IdeWindow::moveTo);
    m_requirements->setBuildSource([this] { return script(); });
    connect(&m_job, &ui_style::BackgroundJob::finished, this, [this] { m_build->setEnabled(true); m_build->setText(QStringLiteral("Build…")); });
    m_ask = [this] {
        const auto answer = QMessageBox::question(this, QStringLiteral("Unsaved changes"), QStringLiteral("Save the changes to this script?"),
                                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        return answer == QMessageBox::Save ? Unsaved::Save : answer == QMessageBox::Discard ? Unsaved::Discard : Unsaved::Cancel;
    };
    newScript();
}

IdeWindow::~IdeWindow() = default;

// ---- layout ---------------------------------------------------------------------------------------------------------

QWidget *IdeWindow::buildBar()
{
    auto *open = new QPushButton(QStringLiteral("Open…")), *save = new QPushButton(QStringLiteral("Save"));
    m_preview->setIcon(ui_style::icon(Glyph::Play));
    m_preview->setToolTip(QStringLiteral("Walk through the wizard. Nothing is installed."));
    m_build->setObjectName(QStringLiteral("primary"));
    m_build->setToolTip(QStringLiteral("Make a package of the script and its files"));
    connect(open, &QPushButton::clicked, this, &IdeWindow::chooseOpen);
    connect(save, &QPushButton::clicked, this, &IdeWindow::save);
    connect(m_preview, &QPushButton::clicked, this, &IdeWindow::preview);
    connect(m_build, &QPushButton::clicked, this, &IdeWindow::askBuild);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setWordWrap(true);
    m_message->setAccessibleName(QStringLiteral("How it went"));
    auto *ml = new QHBoxLayout(m_messageFrame);
    ml->setContentsMargins(10, 6, 10, 6);
    ml->addWidget(m_message, 1);
    ml->addWidget(m_reveal);
    connect(m_reveal, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_madeFile).path())); });
    m_messageFrame->setObjectName(QStringLiteral("callout"));
    m_messageFrame->hide();
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(open);
    l->addWidget(save);
    l->addStretch(1);
    l->addWidget(m_preview);
    l->addWidget(m_build);
    return w;
}

QWidget *IdeWindow::buildBottom()
{
    m_problems->setAccessibleName(QStringLiteral("Problems"));
    m_problems->setWordWrap(true);
    m_count->setAccessibleName(QStringLiteral("Number of problems"));
    m_position->setAccessibleName(QStringLiteral("Cursor position"));
    m_position->setProperty("muted", true);
    connect(m_problems, &QListWidget::itemActivated, this, &IdeWindow::goToProblem);
    connect(m_problems, &QListWidget::itemClicked, this, &IdeWindow::goToProblem);
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    auto *head = new QHBoxLayout;
    head->addWidget(m_count, 1);
    head->addWidget(m_position);
    l->addLayout(head);
    l->addWidget(m_problems, 1);
    return w;
}

void IdeWindow::buildMenus()
{
    const auto add = [this](QMenu *menu, const QString &text, const QKeySequence &keys, auto then) {
        QAction *a = menu->addAction(text);
        a->setShortcut(keys);
        connect(a, &QAction::triggered, this, then);
    };
    using K = QKeySequence;
    QMenu *file = menuBar()->addMenu(QStringLiteral("&File"));
    add(file, QStringLiteral("&New"), K::New, [this] { if (mayReplace()) newScript(); });
    add(file, QStringLiteral("&Open…"), K::Open, [this] { chooseOpen(); });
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
    add(edit, QStringLiteral("&Go to line…"), K(QStringLiteral("Ctrl+L")), [this] {
        bool ok = false;
        const int line = QInputDialog::getInt(this, QStringLiteral("Go to line"), QStringLiteral("Line"), m_edit->textCursor().blockNumber() + 1, 1, m_edit->blockCount(), 1, &ok);
        if (ok) m_edit->goToLine(line);
    });
    edit->addSeparator();
    add(edit, QStringLiteral("&Comment or uncomment"), K(QStringLiteral("Ctrl+/")), [this] { m_edit->toggleComment(); });
    add(edit, QStringLiteral("Comp&lete word"), {}, [this] { m_edit->setFocus(); m_edit->complete(); });

    QMenu *run = menuBar()->addMenu(QStringLiteral("&Installer"));
    add(run, QStringLiteral("&Preview"), K(QStringLiteral("Ctrl+R")), [this] { preview(); });
    add(run, QStringLiteral("&Build…"), K(QStringLiteral("Ctrl+B")), [this] { askBuild(); });

    QMenu *view = menuBar()->addMenu(QStringLiteral("&View"));
    add(view, QStringLiteral("Zoom &in"), K::ZoomIn, [this] { m_edit->zoomIn(1); });
    add(view, QStringLiteral("Zoom &out"), K::ZoomOut, [this] { m_edit->zoomOut(1); });
    add(view, QStringLiteral("&Normal size"), K(QStringLiteral("Ctrl+0")), [this] { m_edit->resetZoom(); });
}

void IdeWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) setStyleSheet(ui_style::styleSheet(palette()));
}

void IdeWindow::title()
{
    setWindowTitle((m_path.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_path).fileName()) + QStringLiteral("[*] – Updraft IDE"));
    setWindowModified(m_edit->document()->isModified());
}

void IdeWindow::say(const QString &text, Tone tone, const QString &reveal)
{
    m_message->setText(text);
    m_madeFile = reveal;
    m_reveal->setVisible(!reveal.isEmpty());
    ui_style::Callout::apply(m_messageFrame, tone);
    m_messageFrame->setVisible(!text.isEmpty());
}

// ---- the text and its file ------------------------------------------------------------------------------------------

void IdeWindow::setContent(const ScriptText::Loaded &loaded, const QString &path)
{
    m_path = path;
    m_payload.clear();
    m_eol = loaded.eol;
    m_bom = loaded.bom;
    m_edit->setPlainText(loaded.text);
    m_edit->document()->setModified(!loaded.note.isEmpty());   // then it is no longer what the file holds
    say(loaded.note, Tone::Warning);
    title();
    check();
}

void IdeWindow::newScript()
{
    ScriptText::Loaded l;
    l.text = QString::fromLatin1(kTemplate);
    setContent(l, {});
    m_edit->setFocus();
}

QString IdeWindow::openFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("Can't open %1: %2.").arg(path, f.errorString());
    const auto loaded = ScriptText::load(f.read(ScriptText::kMaxOpen + 1), ScriptText::Eol::Lf);
    if (!loaded.error.isEmpty()) return QStringLiteral("%1 can't be edited here. %2").arg(QFileInfo(path).fileName(), loaded.error);
    setContent(loaded, QFileInfo(path).absoluteFilePath());
    return {};
}

void IdeWindow::chooseOpen()
{
    if (!mayReplace()) return;
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open script"), QFileInfo(m_path).path(), QStringLiteral("Installer scripts (*.uds);;All files (*)"));
    if (path.isEmpty()) return;
    if (const QString why = openFile(path); !why.isEmpty()) QMessageBox::warning(this, QStringLiteral("Open"), why);
}

bool IdeWindow::save()
{
    commit();
    return m_path.isEmpty() ? chooseSave() : saveTo(m_path);
}

bool IdeWindow::chooseSave()
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save script"), m_path.isEmpty() ? QStringLiteral("installer.uds") : m_path, QStringLiteral("Installer scripts (*.uds)"));
    return !path.isEmpty() && saveTo(path);
}

bool IdeWindow::saveTo(const QString &path)
{
    QSaveFile f(path);
    const QByteArray bytes = (m_bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + ScriptText::bytes(*m_edit->document(), m_eol);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        QMessageBox::warning(this, QStringLiteral("Save"), QStringLiteral("Couldn't save %1: %2.").arg(path, f.errorString()));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    if (!m_payload.isEmpty()) remember(m_payload);
    m_edit->document()->setModified(false);
    title();
    check();   // an !include may be beside it now
    return true;
}

bool IdeWindow::mayReplace()
{
    commit();
    if (!m_edit->document()->isModified()) return true;
    const Unsaved answer = m_ask();
    return answer == Unsaved::Discard || (answer == Unsaved::Save && save());
}

void IdeWindow::closeEvent(QCloseEvent *e)
{
    if (!mayReplace()) { e->ignore(); return; }
    m_edit->document()->setModified(false);   // thrown away on purpose: it is not asked about twice
    m_shown.reset();
    QMainWindow::closeEvent(e);
}

void IdeWindow::commit()
{
    m_designer->commit();
    m_requirements->commit();
}

void IdeWindow::follow(int line)
{
    if (m_designer->showLine(line)) m_tabs->setCurrentWidget(m_designer);
    else if (m_requirements->hasLine(line)) m_tabs->setCurrentWidget(m_requirements);
}

void IdeWindow::moveTo(int line)
{
    m_following = true;
    m_edit->setTextCursor(QTextCursor(m_edit->document()->findBlockByNumber(line - 1)));
    m_edit->ensureCursorVisible();
    m_following = false;
}

// One step to undo, from the bottom up so that the lines above keep their numbers.
void IdeWindow::apply(const std::vector<uds::FormSource::Edit> &edits)
{
    m_following = true;
    QTextCursor c(m_edit->document());
    c.beginEditBlock();
    for (auto e = edits.rbegin(); e != edits.rend(); ++e) {
        const QTextBlock block = m_edit->document()->findBlockByNumber(e->line - 1);
        QStringList lines;
        for (const std::string &l : e->lines) lines << q(l);
        c.setPosition(block.position());
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        if (lines.isEmpty() && !c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor)) {   // the last line: with the break before it
            c.setPosition(qMax(0, block.position() - 1));
            c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        }
        c.insertText(lines.join(u'\n'));
    }
    c.endEditBlock();
    m_following = false;
    check();
}

// ---- problems -------------------------------------------------------------------------------------------------------

ScriptBuild::Script IdeWindow::script() const
{
    const QFileInfo f(m_path);
    return {m_path.isEmpty() ? std::string("Untitled") : m_path.toStdString(), m_edit->toPlainText().toStdString(), m_path.isEmpty() ? std::string() : f.path().toStdString(), payload().toStdString()};
}

void IdeWindow::check()
{
    m_soon.stop();
    m_designer->setScript(m_edit->toPlainText());
    m_requirements->setScript(m_edit->toPlainText());
    showDiagnostics(ScriptBuild::check(script()));
}

void IdeWindow::showDiagnostics(const std::vector<uds::Diagnostic> &found)
{
    const std::string own = script().name;
    QList<ScriptEdit::Problem> marks;
    int errors = 0;
    m_problems->clear();
    for (const uds::Diagnostic &d : found) {
        const bool error = d.severity == uds::Diagnostic::Severity::Error, here = d.file == own;
        errors += error;
        const QString where = (here ? QStringLiteral("Line ") : QFileInfo(q(d.file)).fileName() + QStringLiteral(", line ")) + QString::number(d.line);
        auto *item = new QListWidgetItem(ui_style::icon(error ? Glyph::Alert : Glyph::Info, ui_style::toneColor(error ? Tone::Danger : Tone::Warning, palette())), where + QStringLiteral(": ") + q(d.message));
        item->setData(Qt::UserRole, here ? d.line : 0);
        m_problems->addItem(item);
        if (here) marks << ScriptEdit::Problem{d.line, d.col, q(d.message), error};
    }
    m_edit->setProblems(marks);
    if (m_problems->isHidden() != found.empty()) {   // without any the room is the script's
        const int line = m_count->sizeHint().height(), room = found.empty() ? line : line + 100;
        m_problems->setHidden(found.empty());
        m_problems->parentWidget()->setMaximumHeight(found.empty() ? line : QWIDGETSIZE_MAX);
        m_split->setSizes({qMax(1, m_split->height() - room - m_split->handleWidth()), room});
    }
    const int warnings = int(found.size()) - errors;
    const auto counted = [](int n, const char *one) { return QStringLiteral("%1 %2%3").arg(n).arg(QLatin1String(one), n == 1 ? QString() : QStringLiteral("s")); };
    QStringList parts;
    if (errors) parts << counted(errors, "problem");
    if (warnings) parts << counted(warnings, "warning");
    m_count->setText(parts.isEmpty() ? QStringLiteral("No problems") : parts.join(QStringLiteral(", ")));
}

void IdeWindow::goToProblem(QListWidgetItem *item)
{
    if (const int line = item->data(Qt::UserRole).toInt(); line > 0) m_edit->goToLine(line);
}

// ---- preview and build ----------------------------------------------------------------------------------------------

setup_ui::SetupWizard *IdeWindow::preview()
{
    commit();
    m_shown.reset();
    auto p = std::make_unique<Preview>();
    const std::string file = p->folder.path() + "/preview.upkg";
    const auto made = ScriptBuild::preview(script(), file);
    if (!made.ok()) {
        check();
        say(QStringLiteral("Can't preview: %1").arg(q(made.error)), Tone::Danger);
        return nullptr;
    }
    setup::SetupOptions o;
    o.package = file;
    o.trustedSha256 = base::Crypto::toHex(base::Sha256::file(file).value_or(""));   // made a moment ago, here
    o.sandbox = p->folder.path() + "/computer";
    o.dryRun = true;
    std::error_code ec;
    std::filesystem::create_directories(base::Fs::path(o.sandbox), ec);
    p->session = std::make_unique<setup::SetupSession>(o);
    std::string why;
    if (!p->session->load(&why)) { say(QStringLiteral("Can't preview: %1").arg(q(why)), Tone::Danger); return nullptr; }
    p->wizard = std::make_unique<setup_ui::SetupWizard>(*p->session, setup_ui::SetupWizard::Install);
    p->wizard->setWindowTitle(QStringLiteral("Preview: nothing is installed"));
    p->wizard->show();
    say({}, Tone::None);
    m_shown = std::move(p);
    return m_shown->wizard.get();
}

QString IdeWindow::payload() const
{
    if (!m_payload.isEmpty()) return m_payload;
    if (m_path.isEmpty()) return {};
    if (m_settings) if (const QString known = m_settings->value(QStringLiteral("ide/payload")).toMap().value(m_path).toString(); QFileInfo(known).isDir()) return known;
    const QString beside = QFileInfo(m_path).path() + QStringLiteral("/payload");
    return QFileInfo(beside).isDir() ? beside : QString();
}

void IdeWindow::remember(const QString &payload)
{
    m_payload = payload;
    if (!m_settings || m_path.isEmpty()) return;
    QVariantMap all = m_settings->value(QStringLiteral("ide/payload")).toMap();
    all.insert(m_path, payload);
    m_settings->setValue(QStringLiteral("ide/payload"), all);
}

void IdeWindow::askBuild()
{
    commit();
    if (building()) return;
    const QString folder = m_settings ? m_settings->value(QStringLiteral("ide/output")).toString() : QString();
    const QString platform = m_settings ? m_settings->value(QStringLiteral("ide/platform")).toString() : QString();
    BuildDialog d(payload(), platform.isEmpty() ? q(base::Platform::currentPlatformId()) : platform,
                  folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : folder, this);
    if (d.exec() != QDialog::Accepted) return;
    if (m_settings) { m_settings->setValue(QStringLiteral("ide/output"), d.folder()); m_settings->setValue(QStringLiteral("ide/platform"), d.platform()); }
    build(d.payload(), d.platform(), d.folder());
}

void IdeWindow::build(const QString &payload, const QString &platform, const QString &folder)
{
    remember(payload);
    ScriptBuild::Script s = script();
    s.payload = payload.toStdString();
    const auto r = uds::compileSource(s.name, s.text, {.target = uds::Target::parse(platform.toStdString()).value_or(uds::Target{}), .payloadDir = {}, .defines = {}, .includeRoot = s.folder, .readFile = {}});
    if (!r.ok()) {
        check();
        say(QStringLiteral("Can't build: the script has problems."), Tone::Danger);
        emit built({});
        return;
    }
    const QString file = folder + u'/' + q(r.program->product + "-" + r.program->version + "-") + platform + QStringLiteral(".upkg");
    m_build->setEnabled(false);
    m_build->setText(QStringLiteral("Building…"));
    say({}, Tone::None);
    m_job.start([this, s, platform = platform.toStdString(), file] {
        const auto made = ScriptBuild::package(s, platform, file.toStdString());
        return std::function<void()>([this, made, file] {
            if (!made.diagnostics.empty()) showDiagnostics(made.diagnostics);
            const QString text = made.ok() ? QStringLiteral("Built %1").arg(QFileInfo(file).fileName()) : QStringLiteral("Can't build: %1").arg(q(made.error));
            say(text, made.ok() ? Tone::Success : Tone::Danger, made.ok() ? file : QString());
            emit built(made.ok() ? file : QString());
        });
    });
}

} // namespace updraft::ide_ui

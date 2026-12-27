#include "updraft/ide_ui/IdeDesk.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/ide_ui/UdsLanguage.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace updraft::ide_ui
{

using code_edit::ScriptText;
using ui_style::Tone;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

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

} // namespace

// A wizard that is walked through: its package and its made-up computer go when it does.
struct IdeDesk::Preview
{
    base::ScratchDir folder;
    std::unique_ptr<setup::SetupSession> session;
};

IdeDesk::IdeDesk(QSettings* settings, QObject* parent)
    : QObject(parent),
      m_settings(settings),
      m_ask(FileAsk::native()),
      m_show(
          [](const QUrl& u)
          {
              QDesktopServices::openUrl(u);
          }),
      m_pages(
          [this](const auto& c)
          {
              return judge(c);
          }),
      m_needs(
          [this](const auto& c)
          {
              return judge(c);
          },
          [this]
          {
              return script();
          })
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(350);
    connect(&m_soon, &QTimer::timeout, this, &IdeDesk::check);
    connect(&m_text, &IdeText::edited, &m_soon, qOverload<>(&QTimer::start));
    connect(&m_text, &IdeText::moved, this, &IdeDesk::moved);
    connect(&m_text, &IdeText::modifiedChanged, this, &IdeDesk::fileChanged);
    connect(&m_pages, &PagesDesk::changed, this, &IdeDesk::apply);
    connect(&m_pages, &PagesDesk::lineWanted, &m_text, &IdeText::moveTo);
    connect(&m_needs, &NeedsForm::edited, this, &IdeDesk::apply);
    connect(&m_needs, &NeedsForm::lineWanted, &m_text, &IdeText::moveTo);
    connect(&m_job, &ui_style::BackgroundJob::committed, this,
            [this]
            {
                m_stoppable = false;
                emit progressChanged();
            });
    connect(&m_job, &ui_style::BackgroundJob::finished, this,
            [this]
            {
                emit progressChanged();

                if (m_ended)
                {
                    return; // it said how it went
                }

                say(tr("Stopped. Nothing was made."));
                emit built({});
            });
    start();
}

IdeDesk::~IdeDesk() = default;

// ---- the text and its file ------------------------------------------------------------------------------------------

QString IdeDesk::name() const
{
    return m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName();
}

QString IdeDesk::folder() const
{
    return m_path.isEmpty() ? tr("Not saved yet") : QDir::toNativeSeparators(QFileInfo(m_path).path());
}

void IdeDesk::setContent(const ScriptText::Loaded& loaded, const QString& path)
{
    m_path = path;
    m_payload.clear();
    m_eol = loaded.eol;
    m_bom = loaded.bom;
    m_text.setText(loaded.text);
    m_text.setModified(!loaded.note.isEmpty()); // then it is no longer what the file holds
    say(loaded.note, Tone::Warning);
    check();
    m_text.moveTo(1);
    go(Script);
    emit fileChanged();
}

void IdeDesk::start()
{
    ScriptText::Loaded l;
    l.text = QString::fromLatin1(kTemplate);
    setContent(l, {});
}

QString IdeDesk::load(const QString& path)
{
    QFile f(path);

    if (!f.open(QIODevice::ReadOnly))
    {
        return tr("Can't open %1: %2.").arg(QFileInfo(path).fileName(), f.errorString());
    }

    const auto loaded = ScriptText::load(f.read(ScriptText::kMaxOpen + 1), ScriptText::Eol::Lf);

    if (!loaded.error.isEmpty())
    {
        return tr("%1 can't be edited here. %2").arg(QFileInfo(path).fileName(), loaded.error);
    }

    setContent(loaded, QFileInfo(path).absoluteFilePath());
    emit fileUsed(m_path);
    return {};
}

bool IdeDesk::outdated() const
{
    QFile f(m_path);
    return !modified() && f.open(QIODevice::ReadOnly) && f.read(ScriptText::kMaxOpen + 1) != bytes();
}

QByteArray IdeDesk::bytes() const
{
    return (m_bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + ScriptText::bytes(m_text.document(), m_eol);
}

bool IdeDesk::save()
{
    commit();
    return m_path.isEmpty() ? saveAs() : saveTo(m_path);
}

bool IdeDesk::saveAs()
{
    commit();
    const QString path =
        m_ask(FileAsk::For::Save, tr("Save script"), m_path.isEmpty() ? QStringLiteral("installer.uds") : m_path);
    return !path.isEmpty() && saveTo(path);
}

bool IdeDesk::saveTo(const QString& path)
{
    if (m_taken && m_taken(path))
    {
        say(tr("%1 is open in another tab.").arg(QFileInfo(path).fileName()), Tone::Danger);
        return false;
    }

    QSaveFile f(path);
    const QByteArray bytes = this->bytes();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
    {
        say(tr("Couldn't save %1: %2.").arg(QFileInfo(path).fileName(), f.errorString()), Tone::Danger);
        return false;
    }

    m_path = QFileInfo(path).absoluteFilePath();

    if (!m_payload.isEmpty())
    {
        remember(m_payload);
    }

    m_text.setModified(false);

    if (m_tone == Tone::Danger || m_tone == Tone::Warning)
    {
        say({}); // it was about what is saved now
    }

    emit fileUsed(m_path);
    emit fileChanged();
    check(); // an !include may be beside it now
    return true;
}

// What was given up is not shown again when the window comes back.
void IdeDesk::answerUnsaved(int answer)
{
    if (!std::exchange(m_asking, false) || answer == Cancel || (answer == Save && !save()))
    {
        return;
    }

    if (modified() && (m_path.isEmpty() || !load(m_path).isEmpty()))
    {
        start();
    }

    emit freed();
}

bool IdeDesk::mayClose()
{
    commit();

    if (!modified())
    {
        return true;
    }

    m_asking = true;
    emit unsavedAsked();
    return false;
}

void IdeDesk::commit()
{
    m_pages.commit();
    m_needs.commit();
}

void IdeDesk::attach(code_edit::ScriptDocument* editor)
{
    if (!editor)
    {
        return;
    }

    editor->setIndent(2, false);
    editor->setSuggests(true);
    editor->setLanguage(std::make_shared<UdsLanguage>());
    m_text.showIn(editor);
    check();
}

void IdeDesk::undo()
{
    m_text.undo();
    check();
}

void IdeDesk::redo()
{
    m_text.redo();
    check();
}

// One step to undo, and the forms show it at once.
void IdeDesk::apply(const std::vector<uds::FormSource::Edit>& edits)
{
    m_text.apply(edits);
    check();
}

QString IdeDesk::judge(const uds::FormSource::Change& change) const
{
    if (!change.ok())
    {
        return q(change.error);
    }

    ScriptBuild::Script then = script();
    then.text = uds::FormSource::apply(then.text, change.edits);

    for (const uds::Diagnostic& d : ScriptBuild::check(then))
    {
        if (d.severity == uds::Diagnostic::Severity::Error && !m_errors.contains(d.message))
        {
            return q(d.message);
        }
    }

    return {};
}

QString IdeDesk::lineProblem(const QString& line) const
{
    bool ok = false;
    const int n = line.trimmed().toInt(&ok), last = m_text.document().blockCount();
    return line.trimmed().isEmpty() || (ok && n >= 1 && n <= last) ? QString() : tr("A number from 1 to %1").arg(last);
}

void IdeDesk::goToLine(int line)
{
    if (line < 1)
    {
        return;
    }

    showScript();
    m_text.moveTo(line);
}

// ---- its forms ------------------------------------------------------------------------------------------------------

void IdeDesk::go(Place place)
{
    if (place == m_place)
    {
        return;
    }

    commit();
    m_needs.letGo();
    m_place = place;
    emit placeChanged();
}

void IdeDesk::showScript()
{
    go(Script);
    emit scriptWanted();
}

void IdeDesk::showPage(int page)
{
    if (m_soon.isActive())
    {
        check();
    }

    m_pages.showPage(page);
    go(Pages);
}

void IdeDesk::showNeeds()
{
    if (m_soon.isActive())
    {
        check();
    }

    go(Needs);
}

void IdeDesk::openForm()
{
    if (m_soon.isActive())
    {
        check();
    }

    const int line = m_text.line();

    if (m_needs.hasLine(line))
    {
        return go(Needs);
    }

    if (m_pages.pageAt(line) < 0)
    {
        return;
    }

    m_pages.showLine(line);
    go(Pages);
}

void IdeDesk::addPage()
{
    if (m_soon.isActive())
    {
        check();
    }

    m_pages.addPage();
    go(Pages);
}

// ---- problems -------------------------------------------------------------------------------------------------------

ScriptBuild::Script IdeDesk::script() const
{
    const bool saved = !m_path.isEmpty();
    return
    {
        saved ? m_path.toStdString() : std::string("Untitled"), m_text.text().toStdString(),
        saved ? QFileInfo(m_path).path().toStdString() : std::string(), payload().toStdString()
    };
}

void IdeDesk::check()
{
    m_soon.stop();
    const QString now = m_text.text();
    m_pages.setScript(now);
    m_needs.setScript(now);
    showDiagnostics(ScriptBuild::check(script()));
    emit moved();
}

void IdeDesk::showDiagnostics(const std::vector<uds::Diagnostic>& found)
{
    const std::string own = script().name;
    QList<code_edit::ScriptDocument::Problem> marks;
    int errors = 0;
    m_problems.clear();
    m_errors.clear();

    for (const uds::Diagnostic& d : found)
    {
        const bool error = d.severity == uds::Diagnostic::Severity::Error, here = d.file == own;
        errors += error;

        if (error)
        {
            m_errors.insert(d.message);
        }

        const QString where =
            here ? tr("Line %1").arg(d.line) : tr("%1, line %2").arg(QFileInfo(q(d.file)).fileName()).arg(d.line);
        m_problems << QVariantMap
        {
            {
                "text",
                where + QStringLiteral(": ") + q(d.message)
            },
            {
                "tone",
                int(error ? Tone::Danger : Tone::Warning)
            },
            {
                "line",
                here ? d.line : 0
            }
        };

        if (here)
        {
            marks << code_edit::ScriptDocument::Problem
            {
                d.line,
                d.col,
                q(d.message),
                error
            };
        }
    }

    if (m_text.editor())
    {
        m_text.editor()->setProblems(marks);
    }

    const int warnings = int(found.size()) - errors;
    QStringList parts;

    if (errors)
    {
        parts << (errors == 1 ? tr("1 problem") : tr("%1 problems").arg(errors));
    }

    if (warnings)
    {
        parts << (warnings == 1 ? tr("1 warning") : tr("%1 warnings").arg(warnings));
    }

    m_count = parts.isEmpty() ? tr("No problems") : parts.join(QStringLiteral(", "));
    m_countTone = int(errors ? Tone::Danger : warnings ? Tone::Warning : Tone::Success);
    emit checked();
}

// ---- preview and build ----------------------------------------------------------------------------------------------

void IdeDesk::say(const QString& text, Tone tone, const QString& madeIn)
{
    m_message = text;
    m_tone = tone;
    m_madeIn = madeIn;
    emit messageChanged();
}

setup::SetupSession* IdeDesk::session() const
{
    return m_preview ? m_preview->session.get() : nullptr;
}

void IdeDesk::preview()
{
    commit();
    emit previewEnding();
    m_preview.reset();
    auto p = std::make_unique<Preview>();
    const std::string file = p->folder.path() + "/preview.upkg";

    const auto made = ScriptBuild::preview(script(), file);
    if (!made.ok())
    {
        check();
        return say(tr("Can't preview: %1").arg(q(made.error)), Tone::Danger);
    }

    setup::SetupOptions o;
    o.package = file;
    o.trustedSha256 = base::Crypto::toHex(base::Sha256::file(file).value_or("")); // made a moment ago, here
    o.sandbox = p->folder.path() + "/computer";
    o.dryRun = true;
    std::error_code ec;
    std::filesystem::create_directories(base::Fs::path(o.sandbox), ec);
    p->session = std::make_unique<setup::SetupSession>(o);

    std::string why;
    if (!p->session->load(&why))
    {
        return say(tr("Can't preview: %1").arg(q(why)), Tone::Danger);
    }

    say({});
    m_preview = std::move(p);
    emit previewMade();
}

QString IdeDesk::payload() const
{
    if (!m_payload.isEmpty())
    {
        return m_payload;
    }

    if (m_path.isEmpty())
    {
        return {};
    }

    if (m_settings)
    {
        if (const QString known = m_settings->value(QStringLiteral("ide/payload")).toMap().value(m_path).toString();
            QFileInfo(known).isDir())
        {
            return known;
        }
    }

    const QString beside = QFileInfo(m_path).path() + QStringLiteral("/payload");
    return QFileInfo(beside).isDir() ? beside : QString();
}

void IdeDesk::remember(const QString& payload)
{
    m_payload = payload;

    if (!m_settings || m_path.isEmpty())
    {
        return;
    }

    QVariantMap all = m_settings->value(QStringLiteral("ide/payload")).toMap();
    all.insert(m_path, payload);
    m_settings->setValue(QStringLiteral("ide/payload"), all);
}

void IdeDesk::askBuild()
{
    commit();

    if (building())
    {
        return;
    }

    check();

    if (m_countTone == int(Tone::Danger))
    {
        return say(tr("Can't build: the script has problems."), Tone::Danger);
    }

    const QString folder = m_settings ? m_settings->value(QStringLiteral("ide/output")).toString() : QString();
    const QString platform = m_settings ? m_settings->value(QStringLiteral("ide/platform")).toString() : QString();
    m_form.begin(script(), platform.isEmpty() ? q(base::Platform::currentPlatformId()) : platform,
                 folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : folder);
    emit buildAsked();
}

void IdeDesk::build(bool replace)
{
    if (building() || !m_form.whyNot().isEmpty())
    {
        return;
    }

    const QString file = m_form.file();

    if (!replace && m_form.replaces())
    {
        emit replaceAsked(m_form.fileName());
        return;
    }

    remember(m_form.payload().trimmed());

    if (m_settings)
    {
        m_settings->setValue(QStringLiteral("ide/output"), m_form.folder().trimmed());
        m_settings->setValue(QStringLiteral("ide/platform"), m_form.platformId());
    }

    say({});
    m_progress = -1;
    m_stoppable = true;
    m_ended = false;
    m_job.start(
        [this, s = m_form.script(), platform = m_form.platformId().toStdString(), file, replace]
        {
            int percent = -1;
            ScriptBuild::Host host;
            host.replace = replace;
            host.commit = [this]
            {
                return m_job.commit();
            };

            host.progress = [this, &percent](std::int64_t done, std::int64_t total)
            {
                const int now = total > 0 ? int(100 * done / total) : 0;

                if (now != percent)
                {
                    QMetaObject::invokeMethod(
                        this,
                        [this, now]
                        {
                            setProgress(now / 100.0);
                        },
                        Qt::QueuedConnection);
                }

                percent = now;
                return !m_job.cancelled();
            };

            const auto made = ScriptBuild::package(s, platform, file.toStdString(), host);
            return std::function<void()>(
                [this, made, file]
                {
                    finish(made, file);
                });
        });
    emit progressChanged();
}

void IdeDesk::setProgress(double progress)
{
    m_progress = progress;
    emit progressChanged();
}

void IdeDesk::stop()
{
    m_job.cancel();
    m_stoppable = false;
    emit progressChanged();
}

void IdeDesk::finish(const ScriptBuild::Made& made, const QString& file)
{
    m_ended = true;

    if (made.there)
    {
        emit replaceAsked(QFileInfo(file).fileName());
        return;
    } // it came meanwhile

    if (!made.diagnostics.empty())
    {
        showDiagnostics(made.diagnostics);
    }

    if (made.ok())
    {
        say(tr("Built %1 in %2").arg(QFileInfo(file).fileName(), QDir::toNativeSeparators(QFileInfo(file).path())),
            Tone::Success, QFileInfo(file).path());
    }
    else
    {
        say(tr("Can't build: %1").arg(q(made.error)), Tone::Danger);
    }

    emit built(made.ok() ? file : QString());
}

} // namespace updraft::ide_ui

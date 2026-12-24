#include "updraft/fleet_ui/ScriptSource.h"
#include "updraft/fleet/ScriptLanguages.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>

#include <iterator>
#include <utility>

namespace updraft::fleet_ui {

using code_edit::ScriptText;
using fleet::ScriptLanguages;
using ui_style::Tone;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
constexpr int kDraftEveryMs = 1500;
struct Indentation { int width; bool tabs; };
constexpr Indentation kIndents[] = {{4, false}, {2, false}, {8, false}, {4, true}};   // as indents() lists them

QString patterns()
{
    QStringList out;
    for (const auto &d : ScriptLanguages::all()) for (const std::string &e : d.extensions) if (const QString p = QStringLiteral("*.") + q(e); !out.contains(p)) out << p;
    return out.join(u' ');
}
}

ScriptSource::ScriptSource(const QString &draftsDir, QObject *parent) : QObject(parent), m_drafts(draftsDir)
{
    m_askOpen = [](const QString &) { return QFileDialog::getOpenFileName(nullptr, tr("Open script"), {}, tr("Scripts (%1);;All files (*)").arg(patterns())); };
    m_askSave = [](const QString &now) { return QFileDialog::getSaveFileName(nullptr, tr("Save script"), now); };
    m_draftSoon.setSingleShot(true);
    m_draftSoon.setInterval(kDraftEveryMs);
    connect(&m_draftSoon, &QTimer::timeout, this, &ScriptSource::keepDraft);
}

void ScriptSource::attach(code_edit::ScriptDocument *document)
{
    if (m_document || !document || !document->document()) return;
    m_document = document;
    connect(document->document(), &QTextDocument::contentsChanged, this, &ScriptSource::onEdited);
    connect(document->document(), &QTextDocument::modificationChanged, this, &ScriptSource::changed);
    connect(document, &code_edit::ScriptDocument::moved, this, &ScriptSource::moved);
    newScript(m_interpreter);
    recover();
}

// ---- the text -------------------------------------------------------------------------------------------------------

ScriptSource::Eol ScriptSource::usualEol(const QString &interpreter)
{
    const auto *d = ScriptLanguages::find(interpreter.toStdString());
    return d ? d->eol : Eol::Lf;
}

void ScriptSource::put(const Content &c)
{
    m_putting = true;
    dropDraft();
    m_path = c.path;
    m_origin = c.origin;
    m_eol = c.eol;
    m_bom = c.bom;
    m_interpreter = c.interpreter;
    m_document->setInterpreter(c.interpreter);
    m_document->setText(c.text);
    m_putting = false;
    emit changed();
    emit replaced();
    emit moved();
}

void ScriptSource::newScript(const QString &interpreter, const std::string &body)
{
    const auto loaded = ScriptText::load(QByteArray::fromStdString(body), usualEol(interpreter));
    put({loaded.text, interpreter, {}, {}, loaded.eol, false});
}

QString ScriptSource::openFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return tr("Can't open %1: %2.").arg(path, f.errorString());
    const QByteArray bytes = f.read(ScriptText::kMaxOpen + 1);
    const auto detected = ScriptLanguages::detect(path.toStdString(), std::string_view(bytes.constData(), std::size_t(bytes.size())));
    const QString language = detected.id.empty() ? m_interpreter : q(detected.id);
    const auto loaded = ScriptText::load(bytes, usualEol(language));
    if (!loaded.error.isEmpty()) return tr("%1 can't be edited here. %2").arg(QFileInfo(path).fileName(), loaded.error);
    QStringList notes;
    if (detected.id.empty()) notes << tr("Choose its language: %1.").arg(q(detected.reason()));
    if (!loaded.note.isEmpty()) notes << loaded.note;
    if (loaded.bom) notes << tr("It starts with a byte order mark, which is kept in the file but never sent.");
    put({loaded.text, language, path, notes.join(u' '), loaded.eol, loaded.bom});
    if (!loaded.note.isEmpty()) m_document->document()->setModified(true);   // it is no longer what the file holds
    m_drafts.addRecent(path);
    emit recentChanged();
    return {};
}

QString ScriptSource::openText(const QString &interpreter, const QByteArray &body, const QString &origin)
{
    const auto loaded = ScriptText::load(body, Eol::Lf);
    if (!loaded.error.isEmpty()) return tr("That script can't be edited here. %1").arg(loaded.error);
    put({loaded.text, interpreter, {}, loaded.note.isEmpty() ? origin : origin + u' ' + loaded.note, loaded.eol, false});
    return {};
}

void ScriptSource::onEdited()
{
    if (m_putting) return;
    if (modified() && !m_draftSoon.isActive()) m_draftSoon.start();
    emit edited();
}

QByteArray ScriptSource::body() const { return m_document ? ScriptText::bytes(*m_document->document(), m_eol) : QByteArray(); }
QString ScriptSource::name() const { return m_path.isEmpty() ? QString() : QFileInfo(m_path).fileName(); }
QString ScriptSource::title() const { return m_path.isEmpty() ? tr("Untitled") : name(); }
QString ScriptSource::origin() const { return modified() && !m_origin.isEmpty() ? m_origin + u' ' + tr("Edited since.") : m_origin; }

QString ScriptSource::position() const
{
    if (!m_document) return {};
    const QTextCursor c = m_document->cursor();
    return tr("Line %1, column %2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1);
}

// ---- how it is written ----------------------------------------------------------------------------------------------

QStringList ScriptSource::languages()
{
    QStringList out;
    for (const auto &d : ScriptLanguages::all()) out << q(d.name);
    return out;
}

int ScriptSource::language() const
{
    const auto &all = ScriptLanguages::all();
    for (std::size_t i = 0; i < all.size(); ++i) if (all[i].id == m_interpreter.toStdString()) return int(i);
    return -1;
}

void ScriptSource::setLanguage(int i)
{
    if (i >= 0 && i < int(ScriptLanguages::all().size())) setInterpreter(q(ScriptLanguages::all()[std::size_t(i)].id));
}

void ScriptSource::setInterpreter(const QString &interpreter)
{
    if (interpreter == m_interpreter || !ScriptLanguages::find(interpreter.toStdString())) return;
    m_interpreter = interpreter;
    if (m_document) m_document->setInterpreter(interpreter);
    emit changed();
    emit edited();
}

void ScriptSource::setLineEnd(int i)
{
    const Eol eol = i == 1 ? Eol::Crlf : Eol::Lf;
    if (eol == m_eol || !m_document) return;
    m_eol = eol;
    m_document->document()->setModified(true);
    onEdited();
    emit changed();
}

void ScriptSource::setIndent(int i)
{
    if (i < 0 || i >= int(std::size(kIndents)) || !m_document) return;
    m_indent = i;
    m_document->setIndent(kIndents[i].width, kIndents[i].tabs);
    emit changed();
}

QStringList ScriptSource::templates() const
{
    QStringList out;
    for (const fleet::ScriptTemplate &t : fleet::ScriptTemplate::of(m_interpreter.toStdString())) out << q(t.name);
    return out;
}

QVariantList ScriptSource::recent() const
{
    QVariantList out;
    for (const QString &path : m_drafts.recent()) out << QVariantMap{{"name", QFileInfo(path).fileName()}, {"folder", QFileInfo(path).path()}, {"path", path}};
    return out;
}

// ---- files ----------------------------------------------------------------------------------------------------------

void ScriptSource::tell(const QString &problem)
{
    if (!problem.isEmpty()) emit said(problem, Tone::Danger);
}

void ScriptSource::startNew() { whenFree([this] { newScript(m_interpreter); }); }

void ScriptSource::startFrom(int which)
{
    const auto all = fleet::ScriptTemplate::of(m_interpreter.toStdString());
    if (which >= 0 && which < int(all.size())) whenFree([this, t = all[std::size_t(which)]] { newScript(q(t.interpreter), t.body); });
}

void ScriptSource::open()
{
    whenFree([this] { if (const QString path = m_askOpen({}); !path.isEmpty()) tell(openFile(path)); });
}

void ScriptSource::openRecent(const QString &path) { whenFree([this, path] { tell(openFile(path)); }); }
bool ScriptSource::save() { return m_path.isEmpty() ? saveAs() : saveTo(m_path); }

bool ScriptSource::saveAs()
{
    const auto *d = ScriptLanguages::find(m_interpreter.toStdString());
    const QString path = m_askSave(m_path.isEmpty() ? QStringLiteral("script.") + q(d->extensions[0]) : m_path);
    return !path.isEmpty() && saveTo(path);
}

bool ScriptSource::saveTo(const QString &path)
{
    QSaveFile f(path);
    const QByteArray bytes = (m_bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + body();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        tell(tr("Couldn't save %1: %2.").arg(path, f.errorString()));
        return false;
    }
    m_path = path;
    m_document->document()->setModified(false);
    dropDraft();
    m_drafts.addRecent(path);
    emit changed();
    emit recentChanged();
    return true;
}

// ---- unsaved text ---------------------------------------------------------------------------------------------------

void ScriptSource::whenFree(std::function<void()> then)
{
    if (!modified()) return then();
    m_then = std::move(then);
    emit unsavedAsked();
}

void ScriptSource::answer(int unsaved)
{
    const auto then = std::exchange(m_then, {});
    if (!then || unsaved == Cancel) return;
    if (unsaved == Discard || save()) then();
}

bool ScriptSource::mayClose()
{
    if (!modified()) { dropDraft(); return true; }
    whenFree([this] {
        if (modified()) newScript(m_interpreter);   // thrown away on purpose: no draft of it stays
        emit closeNow();
    });
    return false;
}

// Text an editor that is gone never saved, with a word about it. It counts as unsaved until it is.
void ScriptSource::recover()
{
    const auto draft = m_drafts.recover();
    if (!draft) return;
    put({draft->text, draft->interpreter, draft->path, tr("Recovered unsaved text%1. Save it, or start a new script to discard it.").arg(draft->path.isEmpty() ? QString() : tr(" (from %1)").arg(draft->path)),
         draft->crlf ? Eol::Crlf : Eol::Lf, draft->bom});
    m_document->document()->setModified(true);
    keepDraft();
}

void ScriptSource::keepDraft()
{
    if (modified()) m_drafts.save({QString::fromUtf8(ScriptText::bytes(*m_document->document(), Eol::Lf)), m_interpreter, m_path, m_eol == Eol::Crlf, m_bom});
}

void ScriptSource::dropDraft()
{
    m_draftSoon.stop();
    m_drafts.discard();
}

} // namespace updraft::fleet_ui

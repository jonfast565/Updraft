#include "updraft/packager_ui/PackagerView.h"

#include "updraft/base/Fs.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/packager/Platforms.h"
#include "updraft/packager/Recognizer.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/ui_style/Theme.h"

#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMimeData>
#include <QScrollArea>
#include <QSettings>
#include <QUrl>
#include <QVBoxLayout>

#include <filesystem>

namespace updraft::packager_ui {

using packager::Finding;
using packager::Packager;
using packager::Platforms;
using packager::Recipe;
using ui_style::Tone;

namespace {

QString qs(const std::string &s) { return QString::fromStdString(s); }
QString repoSetting(const std::string &product) { return QStringLiteral("packager/repos/") + qs(product); }   // each product has its own

QString appSetting(const QString &app) { return QStringLiteral("packager/apps/") + app; }

QLabel *plainLabel(bool muted = false)   // some of it comes out of files
{
    auto *l = new QLabel;
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    if (muted) l->setProperty("muted", true);
    return l;
}

QFrame *card(QWidget *inside)
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("card"));
    auto *l = new QVBoxLayout(f);
    l->setContentsMargins(16, 14, 16, 14);
    l->addWidget(inside);
    return f;
}

// Fields line up from one form to the next.
void alignLabels(std::initializer_list<QWidget *> forms)
{
    QList<QLabel *> labels;
    int width = 0;
    for (QWidget *w : forms) {
        auto *form = qobject_cast<QFormLayout *>(w->layout());
        for (int row = 0; form && row < form->rowCount(); ++row)
            if (auto *item = form->itemAt(row, QFormLayout::LabelRole)) if (auto *l = qobject_cast<QLabel *>(item->widget())) labels << l;
    }
    for (QLabel *l : labels) width = std::max(width, l->sizeHint().width());
    for (QLabel *l : labels) l->setMinimumWidth(width);
}

} // namespace

PackagerView::PackagerView(QWidget *parent)
    : QWidget(parent), m_job(new BackgroundJob(this)), m_pages(new QStackedWidget), m_drop(new DropArea), m_form(new RecipeForm), m_output(new OutputForm),
      m_what(plainLabel()), m_about(plainLabel(true)), m_notes(plainLabel()), m_message(plainLabel()), m_hint(plainLabel(true)), m_messageFrame(new QFrame),
      m_make(new QPushButton(QStringLiteral("Make package"))), m_cancel(new QPushButton(QStringLiteral("Cancel"))), m_other(new QPushButton(QStringLiteral("Another file"))),
      m_reveal(new QPushButton(QStringLiteral("Show"))), m_rollout(new QPushButton(QStringLiteral("Start rollout…"))), m_api(publish::Destination::kGitHubApi)
{
    setAcceptDrops(true);
    m_make->setObjectName(QStringLiteral("primary"));
    m_reveal->setAccessibleName(QStringLiteral("Show the folder"));
    m_messageFrame->setObjectName(QStringLiteral("callout"));
    auto *message = new QHBoxLayout(m_messageFrame);
    message->setContentsMargins(12, 8, 12, 8);
    message->addWidget(m_message, 1);
    message->addWidget(m_reveal);
    message->addWidget(m_rollout);
    m_messageFrame->hide();
    alignLabels({m_form, m_output});
    m_pages->addWidget(m_drop);
    m_pages->addWidget(workPage());
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_hint, 1);
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_make);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(12);
    l->addWidget(m_messageFrame);
    l->addWidget(m_pages, 1);
    l->addLayout(buttons);

    connect(m_drop, &DropArea::chosen, this, &PackagerView::open);
    connect(m_other, &QPushButton::clicked, this, &PackagerView::startOver);
    connect(m_make, &QPushButton::clicked, this, &PackagerView::make);
    connect(m_cancel, &QPushButton::clicked, this, [this] { m_job->cancel(); m_cancel->setEnabled(false); m_hint->setText(QStringLiteral("Stopping…")); });
    connect(m_reveal, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(m_madeIn.startsWith(QStringLiteral("https://")) ? QUrl(m_madeIn) : QUrl::fromLocalFile(m_madeIn)); });
    connect(m_rollout, &QPushButton::clicked, this, [this] { const Recipe r = m_form->recipe(); emit rolloutRequested(qs(r.product), qs(r.version)); });
    connect(m_form, &RecipeForm::changed, this, [this] { showNotes(); refresh(); });
    connect(m_output, &OutputForm::changed, this, &PackagerView::refresh);
    connect(m_job, &BackgroundJob::step, this, [this](const QString &s) { if (!m_job->cancelled()) m_hint->setText(s + u'…'); });
    connect(m_job, &BackgroundJob::committed, this, [this] { m_cancel->setEnabled(false); });   // half a release on GitHub helps nobody
    connect(m_job, &BackgroundJob::finished, this, &PackagerView::refresh);
    m_confirm = [this](const QString &file) {
        return QMessageBox::question(this, QStringLiteral("Replace the file?"), QStringLiteral("%1 is there already. Replace it?").arg(file)) == QMessageBox::Yes;
    };
    refresh();
}

PackagerView::~PackagerView() { delete m_job; }   // its work uses this view until it has stopped

QWidget *PackagerView::workPage()
{
    QFont big = m_what->font();
    big.setBold(true);
    big.setPointSizeF(big.pointSizeF() * 1.15);
    m_what->setFont(big);
    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addWidget(m_what);
    titles->addWidget(m_about);
    auto *head = new QHBoxLayout;
    head->addLayout(titles, 1);
    head->addWidget(m_other, 0, Qt::AlignTop);
    m_notes->setObjectName(QStringLiteral("callout"));
    m_notes->setMargin(10);
    auto *inside = new QWidget;
    auto *l = new QVBoxLayout(inside);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(12);
    l->addLayout(head);
    l->addWidget(m_notes);
    l->addWidget(card(m_form));
    l->addWidget(card(m_output));
    l->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(inside);
    return scroll;
}

void PackagerView::setSettings(QSettings *settings)
{
    m_settings = settings;
    m_output->restore(*settings);
}

void PackagerView::startOver()
{
    if (busy()) return;
    say({}, Tone::None);
    m_pages->setCurrentIndex(0);
    m_form->setFinding({});   // lets go of what was unpacked
    refresh();
    m_drop->file()->setFocus();
}

void PackagerView::open(const QString &path)
{
    if (busy()) return;
    startOver();
    m_path = path;
    m_job->start([this, path] {
        std::string why;
        const auto found = packager::Recognizer([this] { return m_job->cancelled(); }).look(path.toStdString(), &why);
        return std::function<void()>([this, path, found, why] {
            if (found)
                show(*found);
            else
                say(QStringLiteral("%1 can't be packaged: %2").arg(QFileInfo(path).fileName(), qs(why)), Tone::Danger);
            emit looked();
        });
    });
    refresh();
    m_hint->setText(QStringLiteral("Looking at %1…").arg(QFileInfo(path).fileName()));
}

void PackagerView::show(const Finding &found)
{
    m_what->setText(qs(found.what));
    QStringList about{QFileInfo(m_path).fileName()};
    if (!found.company.empty()) about << qs(found.company);
    if (const QString s = signerLine(found); !s.isEmpty()) about << s;
    m_about->setText(about.join(QStringLiteral(" · ")));
    m_form->setFinding(found);
    m_pages->setCurrentIndex(1);   // which rows count depends on what is shown
    if (m_settings && !m_form->appKey().isEmpty()) m_form->correct(m_settings->value(appSetting(m_form->appKey())).toMap());
    if (m_settings) m_output->suggestRepo(m_settings->value(repoSetting(m_form->recipe().product)).toString());
    showNotes();
    (m_form->version()->text().isEmpty() ? m_form->version() : m_form->name())->setFocus();
}

QString PackagerView::signerLine(const Finding &found)
{
    if (!found.signer) return {};
    return found.signer->name.empty() ? QStringLiteral("Signed by team %1").arg(qs(found.signer->team)) : QStringLiteral("Signed by %1 (%2)").arg(qs(found.signer->name), qs(found.signer->team));
}

// What was noticed in the file, and what whoever installs it has to have allowed.
void PackagerView::showNotes()
{
    QStringList lines;
    for (const std::string &n : m_form->finding().notes) lines << qs(n);
    const Recipe r = m_form->recipe();
    const bool vendor = r.way == Recipe::Way::Installer || r.way == Recipe::Way::Image;
    if (vendor && !r.product.empty()) lines << QStringLiteral("Machines install it only where external_installers allows “%1”.").arg(qs(r.product));
    m_notes->setText(lines.join(u'\n'));
    m_notes->setVisible(!lines.isEmpty());
    ui_style::Callout::apply(m_notes, Tone::Neutral);
}

void PackagerView::make()
{
    if (busy() || !m_make->isEnabled()) return;
    if (m_settings) m_output->remember(*m_settings);
    if (m_settings && m_output->onGitHub()) m_settings->setValue(repoSetting(m_form->recipe().product), m_output->repo());
    start(false);
}

void PackagerView::start(bool replace)
{
    say({}, Tone::None);
    const Finding found = m_form->finding();
    const Recipe recipe = m_form->recipe();
    const bool release = m_output->release();
    const std::string folder = m_output->folder().toStdString(), notes = m_output->notes().toStdString();
    const auto key = release ? keys::SigningKey::load(m_output->key()) : keys::SigningKey();   // here, where the system may ask the person
    if (release && !key.ok()) return say(qs(key.error), Tone::Danger);
    if (release) m_output->keyField()->remember();
    const bool github = m_output->onGitHub();
    if (github && !saveToken()) return;
    publish::GitHubPublisher::Config to;
    to.apiBase = m_api;
    if (github) to.token = keys::KeyRing::shared().githubToken(m_api);
    m_job->start([this, found, recipe, release, folder, key, notes, replace, github, to, repo = m_output->repo().toStdString()] {
        const auto step = [this](const std::string &s) { m_job->say(qs(s)); };
        const Packager p({step, [this] { return m_job->cancelled(); }});
        const base::ScratchDir work;
        auto m = release ? p.release(found, recipe, github ? work.path() : folder, key.key, notes) : p.build(found, recipe, folder, replace);
        if (github && m.ok()) m.error = !m_job->commit() ? "cancelled" : upload(m.folder, recipe, to, repo, notes, step);
        if (github) m.folder = to.apiBase == publish::Destination::kGitHubApi ? "https://github.com/" + repo + "/releases/tag/v" + recipe.version : std::string();
        return std::function<void()>([this, m, release] { finish(m, release); });
    });
    refresh();
    m_hint->setText(QStringLiteral("Starting…"));
}

bool PackagerView::saveToken()
{
    std::string why;
    if (m_output->token().isEmpty()) return true;
    if (keys::KeyRing::shared().saveGithubToken(m_api, m_output->token().toStdString(), &why)) { m_output->tokenSaved(); return true; }
    say(qs(why), Tone::Danger);
    return false;
}

std::string PackagerView::upload(const std::string &folder, const Recipe &recipe, const publish::GitHubPublisher::Config &to, const std::string &repo, const std::string &notes, const std::function<void(const std::string &)> &step)
{
    publish::GitHubPublisher::Upload u;
    u.tag = "v" + recipe.version;
    u.title = recipe.name + " " + recipe.version;
    u.notes = notes;
    std::error_code ec;
    for (const auto &e : std::filesystem::directory_iterator(base::Fs::path(folder), ec)) {
        const std::string file = base::Fs::utf8(e.path()), name = base::Fs::utf8(e.path().filename());
        if (name == "manifest.json") u.manifest = base::Fs::readFile(file, 16 * 1024 * 1024).value_or(std::string());
        else if (name == "manifest.json.sig") u.signature = base::Fs::readFile(file, 4096).value_or(std::string());
        else if (name != "index.json") u.files.push_back(file);   // that one is for folders
    }
    if (u.manifest.empty() || u.signature.empty() || u.files.empty()) return "The release could not be read back.";
    const std::size_t slash = repo.find('/');
    publish::GitHubPublisher gh(to);
    const auto done = gh.publishRelease({repo.substr(0, slash), repo.substr(slash + 1)}, u, step);
    return done ? std::string() : done.error().message;
}

void PackagerView::finish(const Packager::Made &m, bool release)
{
    if (m.there) {
        if (m_confirm(qs(Packager::fileName(m_form->finding(), m_form->recipe())))) start(true);
        return;
    }
    if (!m.ok()) { say(qs(m.error), Tone::Danger); return; }
    rememberCorrections();
    m_madeIn = qs(m.folder);
    const Recipe r = m_form->recipe();
    say(release ? QStringLiteral("%1 %2 for %3 is signed and %4.").arg(qs(r.name), qs(r.version), qs(Platforms::title(r.platform)), m_output->onGitHub() ? QStringLiteral("on GitHub") : QStringLiteral("in the update folder"))
                : QStringLiteral("%1 is ready.").arg(QFileInfo(qs(m.files.front())).fileName()), Tone::Success);
    m_reveal->setVisible(!m_madeIn.isEmpty());
    m_rollout->setVisible(release && m_rollouts);
    emit made(m_madeIn, release);
}

void PackagerView::rememberCorrections()
{
    if (!m_settings || m_form->appKey().isEmpty()) return;
    const QVariantMap c = m_form->corrections();
    if (c.isEmpty()) m_settings->remove(appSetting(m_form->appKey()));
    else m_settings->setValue(appSetting(m_form->appKey()), c);
}

void PackagerView::say(const QString &text, Tone tone)
{
    m_message->setText(text);
    m_reveal->hide();
    m_rollout->hide();
    m_messageFrame->setVisible(!text.isEmpty());
    ui_style::Callout::apply(m_messageFrame, tone);
}

void PackagerView::refresh()
{
    const bool working = busy(), open = m_pages->currentIndex() == 1;
    m_pages->setEnabled(!working);
    m_cancel->setVisible(working);
    m_cancel->setEnabled(working);
    m_make->setVisible(open);
    m_make->setText(m_output->release() ? QStringLiteral("Make release") : QStringLiteral("Make package"));
    if (working) { m_make->setEnabled(false); return; }
    QString missing = open ? m_form->problem() : QString();
    if (open && missing.isEmpty()) missing = m_output->problem();
    m_make->setEnabled(open && missing.isEmpty());
    m_hint->setText(missing);
}

void PackagerView::dragEnterEvent(QDragEnterEvent *e)
{
    if (busy() || DropArea::pathIn(e->mimeData()).isEmpty()) return;
    e->acceptProposedAction();
    m_drop->setInviting(true);
}

void PackagerView::dragLeaveEvent(QDragLeaveEvent *) { m_drop->setInviting(false); }

void PackagerView::dropEvent(QDropEvent *e)
{
    m_drop->setInviting(false);
    const QString path = DropArea::pathIn(e->mimeData());
    if (path.isEmpty() || busy()) return;
    e->acceptProposedAction();
    open(path);
}

} // namespace updraft::packager_ui

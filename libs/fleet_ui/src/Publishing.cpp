#include "updraft/fleet_ui/Publishing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/base/AppPaths.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QFileInfo>
#include <QPointer>
#include <QUrl>

namespace updraft::fleet_ui {

using publish::Destination;
using publish::PolicyFile;
using publish::PolicyPublisher;
using Kind = Destination::Kind;

namespace { const QString kSetting = QStringLiteral("publish/policy"); }

Publishing::Publishing(QObject *parent)
    : QObject(parent), m_copies(QString::fromStdString(base::AppPaths::userDataHome()) + QStringLiteral("/updraft-fleet/policies")), m_job(new packager_ui::BackgroundJob(this))
{
    connect(m_job, &packager_ui::BackgroundJob::finished, this, &Publishing::next);
}

void Publishing::setSettings(QSettings *settings)
{
    m_settings = settings;
    const auto o = base::Json::parse(settings->value(kSetting).toString().toStdString());
    const auto d = o ? Destination::fromJson(*o) : std::nullopt;
    m_to = d.value_or(Destination{});
    m_to.server = m_server.toStdString();
    m_chosen = d.has_value();
    emit changed();
}

void Publishing::setServer(const QString &address, bool signs)
{
    const Kind kind = m_chosen ? m_to.kind : signs ? Kind::Server : Kind::None;
    if (m_server == address && m_to.kind == kind) return;
    m_server = address;
    while (m_server.endsWith(u'/')) m_server.chop(1);
    m_to.kind = kind;
    m_to.server = m_server.toStdString();
    emit changed();
}

void Publishing::setDestination(const Destination &to)
{
    m_to = to;
    m_to.server = m_server.toStdString();
    m_chosen = true;
    if (m_settings) m_settings->setValue(kSetting, QString::fromStdString(to.toJson().dump()));
    emit changed();
}

QString Publishing::workingCopy() const
{
    if (!on()) return {};
    if (m_to.kind == Kind::Folder) return QString::fromStdString(m_to.folder + "/" + m_to.path);
    if (byServer()) return m_copies + u'/' + QUrl(m_server).authority().replace(u':', u'_') + u'_' + QString::fromStdString(m_to.path);
    QString id = QString::fromStdString(m_to.repo + "@" + m_to.branch + "/" + m_to.path);
    return m_copies + u'/' + id.replace(u'/', u'_');
}

// ---- the work ----------------------------------------------------------------------------------------------------------

std::string Publishing::token() const   // on the window's thread: the system may ask the person about it
{
    return m_to.kind == Kind::GitHub ? keys::KeyRing::shared().githubToken(m_to.api) : std::string();
}

void Publishing::alone(std::function<std::function<void()>(const std::string &)> work)
{
    run([work = std::move(work)](const PolicyPublisher &, const std::string &token) { return work(token); });
}

void Publishing::run(Work work)
{
    m_waiting.append(std::move(work));
    next();
}

void Publishing::run(std::function<std::string(const PolicyPublisher &)> work, Then then)
{
    run([work = std::move(work), then = std::move(then)](const PolicyPublisher &p, const std::string &) {
        return std::function<void()>([then, why = QString::fromStdString(work(p))] { then(why); });
    });
}

void Publishing::next()
{
    if (m_waiting.isEmpty() || m_job->running()) return;
    m_job->start([work = m_waiting.takeFirst(), to = m_to, token = token()] { return work(PolicyPublisher(to, token), token); });
}

// Taken over only if this fleet's root signed it, so nothing need be said about any other.
void Publishing::lookAtTrust()
{
    run([this](const PolicyPublisher &p, const std::string &) {
        const auto there = p.trustFiles();
        std::string why;
        const bool newer = there && !there->json.empty() && keys::KnownFleet::shared().take(there->json, there->signature, &why, there->roots) == Trust::Taken::Changed;
        return std::function<void()>([this, newer] { if (newer) emit trustSeen(); });
    });
}

void Publishing::prepare(const QString &file, Then then)
{
    const bool copy = QFileInfo(file) == QFileInfo(workingCopy()) && m_to.kind != Kind::Folder;
    lookAtTrust();
    run([file = file.toStdString(), copy](const PolicyPublisher &p) -> std::string {
        bool changed = false;
        if (copy) if (const std::string why = p.bringUpToDate(file, &changed); !why.empty()) return why;
        if (changed) return "Somebody else changed the policy. Your copy is up to date again: look at this once more.";
        std::string why;
        const auto local = PolicyFile::read(file, &why);
        return local ? p.check(*local) : why;
    }, std::move(then));
}

void Publishing::bringUpToDate(Then then)
{
    lookAtTrust();
    run([file = workingCopy().toStdString()](const PolicyPublisher &p) { bool changed = false; return p.bringUpToDate(file, &changed); }, std::move(then));
}

void Publishing::publish(const PolicyFile &policy, const Trust &trust, std::function<void(const Outcome &)> then)
{
    run([policy, trust, then = std::move(then)](const PolicyPublisher &p, const std::string &) {
        return std::function<void()>([then, out = p.publish(policy, trust)] { then(out); });
    });
}

// ---- the form ----------------------------------------------------------------------------------------------------------

PublishingPanel::PublishingPanel(Publishing *publishing, QWidget *parent)
    : QWidget(parent), m_publishing(publishing), m_form(new QFormLayout(this)), m_kind(new QComboBox), m_folder(new packager_ui::PathEdit(packager_ui::PathEdit::For::Folder, QStringLiteral("Folder to publish to"))),
      m_repo(new QLineEdit), m_branch(new QLineEdit), m_path(new QLineEdit), m_api(new QLineEdit), m_token(new QLineEdit), m_save(new QPushButton(QStringLiteral("Save and check"))), m_result(new QLabel)
{
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    for (const auto &[kind, text] : {std::pair{Kind::None, "By hand"}, std::pair{Kind::Folder, "A folder"}, std::pair{Kind::GitHub, "GitHub"}, std::pair{Kind::Server, "The fleet server"}}) m_kind->addItem(QString::fromLatin1(text), int(kind));
    m_kind->setAccessibleName(QStringLiteral("Where signed policies are published"));
    m_token->setEchoMode(QLineEdit::Password);
    m_repo->setPlaceholderText(QStringLiteral("acme/policy"));
    const std::pair<QLineEdit *, QString> names[] = {{m_repo, QStringLiteral("Repository")}, {m_branch, QStringLiteral("Branch")}, {m_path, QStringLiteral("Policy file")}, {m_api, QStringLiteral("GitHub address")}, {m_token, QStringLiteral("GitHub token")}};
    for (const auto &[edit, name] : names) edit->setAccessibleName(name);
    m_result->setWordWrap(true);
    m_result->setTextFormat(Qt::PlainText);
    m_result->setObjectName(QStringLiteral("callout"));
    m_result->setMargin(8);
    m_result->setAccessibleName(QStringLiteral("Whether publishing works"));
    m_result->hide();
    m_form->addRow(QStringLiteral("Signed policies"), ui_style::InfoBubble::beside(m_kind, QStringLiteral("publishing"), QStringLiteral("After a ring or a recall is signed, the console puts the policy here and checks that it arrived. "
        "A folder is one your web server hands out. A fleet server with an account of its own signs for you, and then you need no key. Your own key is never sent."), false));
    m_form->addRow(QStringLiteral("Folder"), m_folder);
    for (const auto &[edit, name] : names) m_form->addRow(name, edit);
    auto *line = new QHBoxLayout;
    line->addWidget(m_save);
    line->addStretch(1);
    m_form->addRow(QString(), line);
    m_form->addRow(m_result);
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] { say({}, true); showWhatMatters(); });
    connect(m_save, &QPushButton::clicked, this, &PublishingPanel::save);
    connect(m_publishing, &Publishing::changed, this, &PublishingPanel::fill);
    fill();
}

void PublishingPanel::fill()
{
    const Destination &d = m_publishing->destination();
    m_kind->setCurrentIndex(m_kind->findData(int(d.kind)));
    m_folder->setPath(QString::fromStdString(d.folder));
    m_repo->setText(QString::fromStdString(d.repo));
    m_branch->setText(QString::fromStdString(d.branch));
    m_path->setText(QString::fromStdString(d.path));
    m_api->setText(QString::fromStdString(d.api));
    showWhatMatters();
}

void PublishingPanel::showWhatMatters()
{
    const Kind kind = entered().kind;
    m_form->setRowVisible(m_folder, kind == Kind::Folder);
    m_form->setRowVisible(m_path, kind == Kind::Folder || kind == Kind::GitHub);
    for (QWidget *w : std::initializer_list<QWidget *>{m_repo, m_branch, m_api, m_token}) m_form->setRowVisible(w, kind == Kind::GitHub);
    m_token->setPlaceholderText(keys::KeyRing::shared().hasGithubToken(entered().api) ? QStringLiteral("Saved on this computer") : QStringLiteral("Needs write access to the repository"));
}

Destination PublishingPanel::entered() const
{
    Destination d;
    d.kind = Kind(m_kind->currentData().toInt());
    d.folder = m_folder->path().toStdString();
    d.repo = m_repo->text().trimmed().toStdString();
    d.branch = m_branch->text().trimmed().toStdString();
    d.path = m_path->text().trimmed().toStdString();
    d.api = m_api->text().trimmed().toStdString();
    while (d.api.ends_with('/')) d.api.pop_back();
    return d;
}

void PublishingPanel::say(const QString &text, bool ok)
{
    ui_style::Callout::apply(m_result, ok ? ui_style::Tone::Success : ui_style::Tone::Danger);
    m_result->setText(text);
    m_result->setVisible(!text.isEmpty());
}

void PublishingPanel::save()
{
    const Destination d = entered();
    if (d.kind == Kind::None) { m_publishing->setDestination(d); return say({}, true); }
    if (d.kind != Kind::Server && !d.problem().empty()) return say(QString::fromStdString(d.problem()), false);
    std::string why;
    if (const std::string token = m_token->text().trimmed().toStdString(); d.kind == Kind::GitHub && !token.empty() && !keys::KeyRing::shared().saveGithubToken(d.api, token, &why)) return say(QString::fromStdString(why), false);
    m_token->clear();
    m_publishing->setDestination(d);
    m_save->setEnabled(false);
    m_publishing->bringUpToDate([this, self = QPointer(this)](const QString &problem) {
        if (!self) return;
        m_save->setEnabled(true);
        const bool empty = problem.startsWith(QStringLiteral("Nothing is published"));
        say(problem.isEmpty() ? QStringLiteral("Saved. The published policy was read.") : empty ? QStringLiteral("Saved. No policy is there yet.") : QStringLiteral("Saved, but it can't be read: %1").arg(problem), problem.isEmpty() || empty);
    });
}

} // namespace updraft::fleet_ui

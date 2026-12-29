#include "updraft/packager_ui/PackagerDesk.h"

#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/mac_apps/SigningIdentity.h"
#include "updraft/packager/Platforms.h"
#include "updraft/packager/Recognizer.h"
#include "updraft/publish/Destination.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

#include <algorithm>

namespace updraft::packager_ui
{

using packager::Finding;
using packager::Packager;
using packager::Platforms;
using packager::Recipe;
using ui_style::BackgroundJob;
using ui_style::Tone;

QString PackagerDesk::qs(const std::string& s)
{
    return QString::fromStdString(s);
}

QString PackagerDesk::repoSetting(const std::string& product)
{
    return QStringLiteral("packager/repos/") + qs(product);
} // each product has its own

QString PackagerDesk::appSetting(const QString& app)
{
    return QStringLiteral("packager/apps/") + app;
}

PackagerDesk::PackagerDesk(QObject* parent)
    : QObject(parent),
      m_pick(PathPicker::native()),
      m_show(
          [](const QUrl& at)
          {
              QDesktopServices::openUrl(at);
          }),
      m_api(publish::Destination::kGitHubApi)
{
    connect(&m_recipe, &RecipeModel::changed, this, &PackagerDesk::changed);
    connect(&m_output, &OutputModel::changed, this, &PackagerDesk::changed);
    connect(&m_job, &BackgroundJob::step, this, &PackagerDesk::told);

    const auto onCommitted = [this]
    {
        m_stoppable = false;
        emit progressChanged();
    };

    connect(&m_job, &BackgroundJob::committed, this,
            onCommitted); // half a release on GitHub helps nobody
    connect(&m_job, &BackgroundJob::finished, this, &PackagerDesk::settle);
}

PackagerDesk::~PackagerDesk() = default;

void PackagerDesk::setSettings(QSettings* settings)
{
    m_settings = settings;
    m_output.restore(*settings);
}

void PackagerDesk::setGitHub(const std::string& api)
{
    m_api = api;
    m_output.setGitHub(api);
}

void PackagerDesk::setPick(PathPicker::Ask pick)
{
    m_pick = pick;
    m_output.setPick(std::move(pick));
}

void PackagerDesk::chooseFile()
{
    if (busy())
    {
        return;
    }

    if (const QString pick = m_pick(PathPicker::For::File, tr("File to package"), {}); !pick.isEmpty())
    {
        open(pick);
    }
}

void PackagerDesk::chooseFolder()
{
    if (busy())
    {
        return;
    }

    if (const QString pick = m_pick(PathPicker::For::Folder, tr("Folder to package"), {}); !pick.isEmpty())
    {
        open(pick);
    }
}

bool PackagerDesk::takes(const QList<QUrl>& dragged) const
{
    const auto isLocalFile = [](const QUrl& u)
    {
        return u.isLocalFile();
    };

    return !busy() && std::ranges::any_of(dragged, isLocalFile);
}

void PackagerDesk::drop(const QList<QUrl>& dragged)
{
    if (!takes(dragged))
    {
        return;
    }

    const auto isLocalFile = [](const QUrl& u)
    {
        return u.isLocalFile();
    };

    const auto first = std::ranges::find_if(dragged, isLocalFile);

    open(first->toLocalFile());

    if (dragged.size() > 1)
    {
        say(tr("Only one is taken at a time: %1").arg(QFileInfo(m_path).fileName()), Tone::Warning);
    }
}

void PackagerDesk::open(const QString& path)
{
    if (busy())
    {
        return;
    }

    startOver();
    m_path = QDir::cleanPath(path); // a dropped folder ends in a slash
    begin(Looking, tr("Looking at %1").arg(QFileInfo(m_path).fileName()));

    auto replace = [this, file = m_path.toStdString()]
    {
        std::string why;

        const auto cancelled = [this]
        {
            return m_job.cancelled();
        };

        const auto found = packager::Recognizer(cancelled).look(file, &why);
        const auto identities = mac_apps::SigningIdentity::all();

        auto showScanned = [this, found, identities, why]
        {
            m_recipe.setIdentities(identities);
            took(found, qs(why));
        };

        return std::function<void()>(std::move(showScanned));
    };

    m_job.start(std::move(replace));
}

void PackagerDesk::took(const std::optional<Finding>& found, const QString& why)
{
    if (!found)
    {
        return say(tr("%1 can't be packaged: %2").arg(QFileInfo(m_path).fileName(), why), Tone::Danger);
    }

    m_recipe.setFinding(*found);
    m_output.refresh();

    const QString app = m_recipe.appKey();
    if (m_settings && !app.isEmpty())
    {
        m_recipe.correct(m_settings->value(appSetting(app)).toMap());
    }

    if (m_settings)
    {
        m_output.suggestRepo(m_settings->value(repoSetting(m_recipe.recipe().product)).toString());
    }

    m_stage = Filling;
}

void PackagerDesk::startOver()
{
    if (busy())
    {
        return;
    }

    say({});
    putAway();
    m_path.clear();
    m_output.setNotes({}); // they were about the other one
    m_stage = Waiting;
    emit changed();
}

// What was unpacked is deleted with the last finding that holds it, and that can take a while.
void PackagerDesk::putAway()
{
    auto held = m_recipe.finding().unpacked;

    m_recipe.setFinding({});

    if (!held.empty())
    {
        auto replace = [held = std::move(held)] {};

        m_bin.start(std::move(replace));
    }
}

QString PackagerDesk::about() const
{
    const Finding& found = m_recipe.finding();
    QStringList out{ QFileInfo(m_path).fileName() };

    if (!found.company.empty())
    {
        out << qs(found.company);
    }

    if (found.signer)
    {
        out << (found.signer->name.empty()
                    ? tr("Signed by team %1").arg(qs(found.signer->team))
                    : tr("Signed by %1 (%2)").arg(qs(found.signer->name), qs(found.signer->team)));
    }

    return out.join(QStringLiteral(" · "));
}

// What was noticed in the file, and what whoever installs it has to have allowed.
QString PackagerDesk::notes() const
{
    QStringList lines;

    for (const std::string& n : m_recipe.finding().notes)
    {
        lines << qs(n);
    }

    const Recipe& recipe = m_recipe.recipe();

    if (recipe.way == Recipe::Way::MacPackage && recipe.signWith.empty())
    {
        lines << tr("Unsigned: after a download, a Mac opens it only through System Settings, Privacy & Security.");
    }

    // One made here to be handed out needs none
    if (recipe.asVendor() && (!recipe.bare() || m_output.release()) && !recipe.product.empty())
    {
        lines << tr("Machines need a grant for “%1” in the catalogue, unless their settings do without.")
                     .arg(qs(recipe.product));
    }

    return lines.join(u'\n');
}

QString PackagerDesk::verb() const
{
    if (!m_output.release() && m_recipe.recipe().bare())
    {
        return tr("Make installer");
    }

    return !m_output.release() ? tr("Make package") : !m_output.inFolder() ? tr("Make release…") : tr("Make release");
}

QString PackagerDesk::whyNot() const
{
    if (m_stage != Filling)
    {
        return tr("Choose a file first");
    }

    if (!m_recipe.problem().isEmpty())
    {
        return m_recipe.problem();
    }

    const QString agents = m_output.release() ? qs(m_recipe.recipe().agentProblem()) : QString();

    return agents.isEmpty() ? m_output.problem() : agents;
}

void PackagerDesk::say(const QString& text, Tone tone)
{
    m_message = text;
    m_tone = tone;
    m_made = {};
    emit messageChanged();
}

void PackagerDesk::ask(const Question& q)
{
    m_question = q;
    emit asked();
}

void PackagerDesk::answer(bool yes)
{
    const Question question = std::exchange(m_question, {});
    if (yes && !question.verb.isEmpty() && m_stage == Filling && whyNot().isEmpty())
    {
        start(question.replace);
    }
}

void PackagerDesk::make()
{
    if (m_stage != Filling || !whyNot().isEmpty())
    {
        return;
    }

    const Recipe& recipe = m_recipe.recipe();

    if (m_output.inFolder())
    {
        return start(false);
    }

    const QString title = tr("Publish %1 %2?").arg(qs(recipe.name), qs(recipe.version));
    const QString system = qs(Platforms::title(recipe.platform));

    if (m_output.onServer())
    {
        return ask(
        {
            title,
            tr("It goes to %1, for %2. Machines install it once a policy names this version.")
                .arg(m_output.server(), system),
            tr("Publish")
        });
    }

    ask(
    {
        title,
        tr("It goes to GitHub %1, for %2. Whoever can see the repository can download it.")
            .arg(m_output.repo(), system),
        tr("Publish")
    });
}

// Everything the work needs, taken here: the system may ask the person for the key. Nothing, and it says why, without
// one.
std::optional<Maker::Order> PackagerDesk::order(bool replace)
{
    Maker::Order order;
    order.found = m_recipe.finding();
    order.recipe = m_recipe.recipe();
    order.release = m_output.release();
    order.github = m_output.onGitHub();
    order.server = m_output.onServer();

    if (order.server)
    {
        order.at = m_output.serverPlace();
    }

    order.replace = replace;
    order.folder = m_output.folder().trimmed().toStdString();
    order.notes = m_output.notes().trimmed().toStdString();
    order.repo = m_output.repo().toStdString();

    if (!order.release)
    {
        return order;
    }

    const auto key = keys::ApprovalKey::load(m_output.key()->key());

    if (!key.ok())
    {
        say(qs(key.error), Tone::Danger);
        return std::nullopt;
    }

    order.key = key.key;

    if (!order.github)
    {
        return order;
    }

    if (const QString why = m_output.saveToken(); !why.isEmpty())
    {
        say(why, Tone::Danger);
        return std::nullopt;
    }

    order.to.apiBase = m_api;
    order.to.token = keys::KeyRing::shared().githubToken(m_api);

    if (order.to.token.empty())
    {
        say(tr("The saved GitHub token could not be read."), Tone::Danger);
        return std::nullopt;
    }

    return order;
}

void PackagerDesk::start(bool replace)
{
    say({});

    const auto currentOrder = order(replace);

    if (!currentOrder)
    {
        return emit finished();
    }

    m_unsaved = currentOrder->release ? m_output.key()->accepted() : QString();

    if (currentOrder->release)
    {
        m_output.refresh();
    }

    if (m_settings)
    {
        m_output.remember(*m_settings);
    }

    if (m_settings && currentOrder->github)
    {
        m_settings->setValue(repoSetting(currentOrder->recipe.product), m_output.repo());
    }

    begin(Making, tr("Starting"));

    auto makePackage = [this, order = *currentOrder]
    {
        const auto result = Maker(host()).run(order);

        if (result.ok())
        {
            m_job.keep(); // Stop came too late: what is there is said
        }

        auto finishMaking = [this, order, result]
        {
            finish(order, result);
        };

        return std::function<void()>(std::move(finishMaking));
    };

    m_job.start(std::move(makePackage));
}

// Called on the job's thread, and so is what it holds.
Maker::Host PackagerDesk::host()
{
    const auto part = [this](double done)
    {
        auto showProgress = [this, done]
        {
            if (m_stage == Making && m_stoppable)
            {
                m_progress = done;
                emit progressChanged();
            }
        };

        QMetaObject::invokeMethod(this, std::move(showProgress), Qt::QueuedConnection);
    };

    return
    {
        {
            [this](const std::string& s)
            {
                m_job.say(qs(s));
            },
            [this]
            {
                return m_job.cancelled();
            },
            part
        },
        [this]
        {
            return m_job.commit();
        }
    };
}

void PackagerDesk::begin(Stage stage, const QString& step)
{
    m_stage = stage;
    m_step = step;
    m_progress = -1;
    m_stoppable = true;
    emit changed();
    emit progressChanged();
}

void PackagerDesk::told(const QString& step)
{
    if (m_job.cancelled())
    {
        return;
    }

    m_step = step;
    m_progress = -1;
    emit progressChanged();
}

void PackagerDesk::stop()
{
    if (!busy() || !m_stoppable)
    {
        return;
    }

    m_job.cancel();
    m_stoppable = false;
    m_progress = -1;
    m_step = tr("Stopping");
    emit progressChanged();
}

void PackagerDesk::settle()
{
    const Stage was = m_stage;

    if (m_stage == Making)
    {
        m_stage = Filling;
    }

    if (m_stage == Looking)
    {
        m_stage = Waiting;
    }

    m_stoppable = false;
    m_progress = -1; // of the step that is over
    m_step.clear();

    if (m_job.cancelled())
    {
        say({}); // it was asked for: nothing to tell
    }

    emit changed();
    emit progressChanged();

    if (was == Making)
    {
        emit finished();
    }
    else
    {
        emit looked();
    }
}

void PackagerDesk::finish(const Maker::Order& o, const Packager::Made& m)
{
    if (m.there)
    {
        return ask(
        {
            tr("Replace the file?"),
            tr("%1 is in %2 already.")
                .arg(qs(Packager::fileName(o.found, o.recipe)), OutputModel::shown(qs(o.folder))),
            tr("Replace"), true
        });
    }

    if (!m.ok())
    {
        return say(qs(m.error), Tone::Danger);
    }

    rememberCorrections();

    const QString where = qs(m.folder);
    const QString how = o.release
                            ? tr("%1 %2 for %3 is approved and %4.")
                                  .arg(qs(o.recipe.name), qs(o.recipe.version), qs(Platforms::title(o.recipe.platform)),
                                       o.github   ? tr("on GitHub")
                                       : o.server ? tr("on the fleet server")
                                                  : tr("in the update folder"))
                            : tr("%1 is ready.").arg(QFileInfo(qs(m.files.front())).fileName());

    say(m_unsaved.isEmpty() ? how : how + u' ' + m_unsaved, m_unsaved.isEmpty() ? Tone::Success : Tone::Warning);

    m_made =
    {
        where.isEmpty() ? QUrl()
        : o.github      ? QUrl(where)
                        : QUrl::fromLocalFile(where),
        qs(o.recipe.product), qs(o.recipe.version), o.release
    };

    emit messageChanged();
    emit made(where, o.release);
}

void PackagerDesk::rememberCorrections()
{
    const QString app = m_recipe.appKey();

    if (!m_settings || app.isEmpty())
    {
        return;
    }

    const QVariantMap corrections = m_recipe.corrections();
    if (corrections.isEmpty())
    {
        m_settings->remove(appSetting(app));
    }
    else
    {
        m_settings->setValue(appSetting(app), corrections);
    }
}

} // namespace updraft::packager_ui

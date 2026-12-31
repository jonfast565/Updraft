#include "updraft/catalog_ui/CatalogStore.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/base/Crypto.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/qt_convert/QtJson.h"

namespace updraft::fleet_ui
{

using base::Json;
using publish::CatalogChanges;
using publish::CatalogEditor;
using publish::PolicyPublisher;
using keys::ApprovalKey;

QString CatalogStore::q(const std::string& s)
{
    return QString::fromStdString(s);
}

CatalogStore::CatalogStore(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_live(core->client()),
      m_pictures(new quick_style::PictureShelf(
          [this](const QString& hash)
          {
              fetch(hash);
          },
          this))
{
    m_live.setTopics({ QStringLiteral("software") });
    m_live.setInterval(60000);
    connect(&m_live, &LiveTimer::timeout, this, &CatalogStore::load);
    connect(core->sorting(), &FleetSorting::changed, this, &CatalogStore::changed); // it says who may
    connect(core->fleetTrust(), &FleetTrust::changed, this, &CatalogStore::changed);

    const auto onConnectionChanged = [this](bool ok)
    {
        if (ok && m_from.empty())
        {
            load();
        }
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, onConnectionChanged);
    connect(core->session(), &SessionController::forgotten, this, &CatalogStore::forget);
}

void CatalogStore::setPublishing(Publishing* publishing)
{
    m_publishing = publishing;

    const auto onChanged = [this]
    {
        if (place() != m_from)
        {
            load();
        }
    };

    connect(publishing, &Publishing::changed, this, onChanged);
    load();
}

std::string CatalogStore::place() const
{
    if (!m_publishing || !m_publishing->on())
    {
        return {};
    }

    const auto& to = m_publishing->destination();

    return to.toJson().dump() + (byServer() ? to.server : std::string());
}

void CatalogStore::forget()
{
    m_live.stop();
    m_editor = {};
    m_file = {};
    m_policy.reset();
    m_policyFile = {};
    m_from.clear();
    m_problem.clear();
    m_got = false;
    emit changed();
}

CatalogStore::State CatalogStore::state() const
{
    if (!m_publishing || !m_publishing->on())
    {
        return Nowhere;
    }

    if (m_got)
    {
        return Ready;
    }

    return m_problem.isEmpty() ? Loading : Failed;
}

void CatalogStore::load()
{
    if (place() != m_from)
    {
        forget();
    }

    if (!m_publishing || !m_publishing->on())
    {
        return;
    }

    m_from = place();

    if (!m_live.isActive())
    {
        m_live.start();
    }

    if (m_loading)
    {
        m_again = true;
        return;
    }

    m_loading = true;

    const auto readFiles = [self = QPointer(this), to = m_publishing->destination(),
                            from = m_from](const std::string& token) -> std::function<void()>
    {
        const PolicyPublisher there(to, token);

        return [self, from, catalog = there.catalog(), policy = there.current()]
        {
            if (!self)
            {
                return;
            }

            self->m_loading = false;

            if (from == self->m_from)
            {
                self->took(catalog, policy);
            }

            if (std::exchange(self->m_again, false) || from != self->m_from)
            {
                self->load();
            }
        };
    };

    m_publishing->alone(readFiles);
}

// What was read before stays on screen when a later look fails.
void CatalogStore::took(const base::Result<File>& catalog, const base::Result<File>& policy)
{
    auto editor = catalog ? CatalogEditor::parse(catalog->json) : base::Result<CatalogEditor>(catalog.error());

    m_problem = editor ? QString() : q(editor.error().message);

    if (editor)
    {
        m_editor = std::move(*editor);
        m_file = *catalog;
        m_got = true;
    }

    if (policy && !policy->json.empty())
    {
        m_policy = Policy::fromJson(policy->json);
        m_policyFile = *policy;
    }

    emit changed();
}

QString CatalogStore::doubt() const
{
    if (!m_got || m_file.json.empty())
    {
        return {};
    }

    const auto now = base::Time::now();

    if (const std::string why = m_core->fleetTrust()->trust().vouched(DocumentKind::Catalog, Right::kSoftware,
                                                                      m_file.json, m_file.signature, now);
        !why.empty())
    {
        return tr("Machines don't take this catalogue: %1.").arg(q(why));
    }

    return catalog().expired(now) ? tr("This catalogue expired, so machines install nothing from it.") : QString();
}

QString CatalogStore::versionOf(const std::string& package) const
{
    if (!m_policy)
    {
        return {};
    }

    const auto of = [](const auto& channels)
    {
        const auto it = channels.find("stable");

        return it == channels.end() ? channels.begin() : it;
    };

    if (const auto it = m_policy->products.find(package);
        it != m_policy->products.end() && !it->second.channels.empty())
    {
        return q(of(it->second.channels)->second.version.toString());
    }

    if (const auto it = m_policy->packages.find(package);
        it != m_policy->packages.end() && !it->second.channels.empty())
    {
        return q(of(it->second.channels)->second);
    }

    return {};
}

QString CatalogStore::approvedVersionOf(const std::string& package) const
{
    const auto now = base::Time::now();
    const bool good = m_policy && !m_policy->expired(now) &&
                      m_core->fleetTrust()
                          ->trust()
                          .vouched(DocumentKind::Policy, Right::kPolicy, m_policyFile.json, m_policyFile.signature, now)
                          .empty();

    return good ? versionOf(package) : QString();
}

QString CatalogStore::whyNot() const
{
    if (state() == Nowhere)
    {
        return tr("Choose where approved files go in Settings, Publishing.");
    }

    if (state() != Ready)
    {
        return tr("The catalogue is not loaded.");
    }

    if (m_busy)
    {
        return tr("Another change is being saved.");
    }

    return byServer() ? m_core->sorting()->whyNotApprove()
           : m_core->session()->session() && !m_core->session()->gate()->may("operator")
               ? m_core->session()->gate()->why("operator")
               : QString();
}

void CatalogStore::fetch(const QString& hash)
{
    if (!m_publishing || !m_publishing->on())
    {
        return m_pictures->put(hash, {});
    }

    const auto fetchPicture = [self = QPointer(this), hash,
                               to = m_publishing->destination()](const std::string& token) -> std::function<void()>
    {
        const auto png = PolicyPublisher(to, token).icon(hash.toStdString());

        return [self, hash,
                bytes = png && SoftwareIcon::is(*png, hash.toStdString(), false) ? QByteArray::fromStdString(*png)
                                                                                 : QByteArray()]
        {
            if (self)
            {
                self->m_pictures->put(hash, bytes);
            }
        };
    };

    m_publishing->alone(fetchPicture);
}

void CatalogStore::submit(Edit edit, Done done)
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return done(why);
    }

    if (const QString why = doubt(); !why.isEmpty())
    {
        return done(tr("%1 Approve it again first.").arg(why));
    }

    if (!asksForKey(edit))
    {
        return begin(std::move(edit), {}, std::move(done));
    }

    const ApprovalQuestion question = edit.question;

    auto then = [self = QPointer(this), edit = std::move(edit), done = std::move(done)](const keys::KeyRef& key)
    {
        if (self)
        {
            self->begin(edit, key, done);
        }
    };

    m_core->sender()->askKey(question, std::move(then));
}

void CatalogStore::approveAgain(Done done)
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return done(why);
    }

    CatalogChanges changes;

    changes.add(Json().set("do", "resign"));

    if (byServer())
    {
        m_busy = true;
        emit changed();
        return askServer(changes, std::move(done));
    }

    auto then = [self = QPointer(this), changes, done = std::move(done)](const keys::KeyRef& key)
    {
        if (self)
        {
            self->begin({ changes, std::nullopt, {}, std::nullopt, {} }, key, done);
        }
    };

    m_core->sender()->askKey(
    {
        tr("Approve the catalogue again"), tr("Everything in it: %1 packages.").arg(catalog().packages.size()),
        tr("Review it before you approve."), tr("Approve")
    },
                             std::move(then));
}

void CatalogStore::finish(const QString& why, const Done& done)
{
    m_busy = false;
    emit changed();
    load();
    done(why);
}

std::string CatalogStore::approve(Grant g, const std::string& key, Json* change) const
{
    const auto now = base::Time::now();

    if (const std::string bad =
            m_core->fleetTrust()->trust().approvalProblem(Right::kGrant, ApprovalKey::publicKeyOf(key), now);
        !bad.empty())
    {
        return "machines would refuse a grant approved with this key: " + bad;
    }

    g.number = m_editor.nextNumber(g.package, now);
    g.issued = std::chrono::floor<std::chrono::seconds>(now);

    const std::string text = g.dump();
    *change =
        Json().set("do", "grant").set("text", text).set("signatures", Signatures::file(DocumentKind::Grant, text, key));

    return {};
}

void CatalogStore::begin(Edit edit, const keys::KeyRef& ref, Done done)
{
    if (m_busy)
    {
        return done(tr("Another change is being saved."));
    }

    m_busy = true;
    emit changed();

    const auto key = ref.none() ? ApprovalKey() : ApprovalKey::load(ref);

    if (!ref.none() && !key.ok())
    {
        return finish(q(key.error), done);
    }

    CatalogChanges changes;

    if (edit.grant)
    {
        Json change;

        if (const std::string why = approve(*edit.grant, key.key, &change); !why.empty())
        {
            return finish(q(why), done);
        }

        changes.add(std::move(change));
    }

    const Json rest = edit.changes.toJson();
    for (const Json& c : rest.array())
    {
        changes.add(c);
    }

    if (!edit.icon)
    {
        return make(std::move(changes), key.key, std::move(done));
    }

    // the picture first: a catalogue never names one that is not there
    const std::string mine = byServer() ? m_core->client()->token() : std::string();

    const auto publishPicture = [self = QPointer(this), to = m_publishing->destination(), mine, icon = *edit.icon,
                                 of = edit.pictured, changes, key = key.key,
                                 done](const std::string& token) -> std::function<void()>
    {
        const auto put = PolicyPublisher(to, mine.empty() ? token : mine).publishIcon(icon.png, icon.plain);

        return [self, put, of, changes, key, done]() mutable
        {
            if (!self)
            {
                return;
            }

            if (!put)
            {
                return self->finish(q(put.error().message), done);
            }

            changes.add(Json()
                            .set("do", "describe")
                            .set("package", of)
                            .set("fields", Json().set("icon", put->png).set("icon_plain", put->plain)));
            self->make(std::move(changes), key, done);
        };
    };

    m_publishing->alone(publishPicture);
}

// Tried here first, whoever approves it: the reason then comes at once.
void CatalogStore::make(CatalogChanges changes, const std::string& key, Done done)
{
    CatalogEditor next = m_editor;

    if (const std::string why = changes.apply(&next, m_core->fleetTrust()->trust(), base::Time::now()); !why.empty())
    {
        return finish(q(why), done);
    }

    if (byServer())
    {
        return askServer(changes, std::move(done));
    }

    publish(std::move(next), key, std::move(done));
}

// `base` is what it was made for: when somebody else was first, the server refuses.
void CatalogStore::askServer(const CatalogChanges& changes, Done done)
{
    const Json body = Json()
                          .set("base", m_file.json.empty() ? std::string() : base::Crypto::sha256Hex(m_file.json))
                          .set("changes", changes.toJson());

    auto onAnswer = [self = QPointer(this), done = std::move(done)](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        if (status == 0)
        {
            return self->finish(tr("The fleet server didn't answer. Check the result before you retry."), done);
        }

        self->finish(status == 200 ? QString() : ServerReason::text(status, answer.value(u"message").toString()), done);
    };

    m_core->client()->request("POST", QStringLiteral("/admin/catalog"), QByteArray::fromStdString(body.dump()),
                              std::move(onAnswer));
}

void CatalogStore::publish(CatalogEditor editor, const std::string& key, Done done)
{
    const Trust& trust = m_core->fleetTrust()->trust();
    std::string why = trust.approvalProblem(Right::kSoftware, ApprovalKey::publicKeyOf(key), base::Time::now());

    if (!why.empty())
    {
        return finish(tr("Machines would refuse a catalogue approved with this key: %1.").arg(q(why)), done);
    }

    const auto made = editor.finish(key, &why);

    if (!made)
    {
        return finish(q(why), done);
    }

    auto publishMade = [self = QPointer(this), to = m_publishing->destination(), trust, before = m_file, made = *made,
                        done = std::move(done)](const std::string& token) -> std::function<void()>
    {
        const PolicyPublisher there(to, token);
        const auto now = there.catalog();
        const std::string why = !now ? now.error().message
                                : now->json != before.json
                                    ? "Someone else changed the catalogue. Review it again."
                                    : there.publishCatalog({ made.json, made.signature }, trust).why;

        return [self, why, done]
        {
            if (self)
            {
                self->finish(q(why), done);
            }
        };
    };

    m_publishing->alone(std::move(publishMade));
}

} // namespace updraft::fleet_ui

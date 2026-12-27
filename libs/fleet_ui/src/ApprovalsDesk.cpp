#include "updraft/fleet_ui/ApprovalsDesk.h"

#include "updraft/base/Text.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

#include <algorithm>
#include <memory>

namespace updraft::fleet_ui
{

using base::Json;
using base::Time;
using certs::Issuer;
using certs::Renewal;
using certs::TrustEditor;
using keys::KnownFleet;
using ui_style::Tone;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

ApprovalsDesk::ApprovalsDesk(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{}

// ---- looking ---------------------------------------------------------------------------------------------------------------

void ApprovalsDesk::load(Then then)
{
    const QPointer<ApprovalsDesk> self(this);
    m_client->request("GET", QStringLiteral("/admin/signer"), {},
                      [self](int status, const QJsonObject& body)
                      {
                          if (!self || status != 200)
                          {
                              return;
                          }

                          self->m_approver = body.value(u"signer").toObject();
                          emit self->changed();
                      });
    m_client->request("GET", QStringLiteral("/admin/automation"), {},
                      [self](int status, const QJsonObject& body)
                      {
                          if (!self || status != 200)
                          {
                              return;
                          }

                          self->m_automation = body.value(u"automation").toObject();
                          emit self->changed();
                      });
    m_client->request("GET", QStringLiteral("/admin/requests"), {},
                      [self, then](int status, const QJsonObject& body)
                      {
                          if (!self)
                          {
                              return;
                          }

                          std::string why;
                          self->m_round = status == 200 ? Round::parse(QtJson::fromQt(body), &why) : std::nullopt;
                          self->m_file = self->m_round && !self->m_round->json.empty()
                                             ? TrustFile::parse(self->m_round->json, &why)
                                             : std::nullopt;
                          self->m_problem = self->m_round ? q(why)
                                            : status == 200
                                                ? QStringLiteral("The server's answer can't be used: %1.").arg(q(why))
                                                : ServerReason::text(status, body.value(u"message").toString());
                          emit self->changed();

                          if (then)
                          {
                              then(self->m_round.has_value());
                          }
                      });
}

void ApprovalsDesk::forget()
{
    m_round.reset();
    m_file.reset();
    m_approver = m_automation = {};
    m_problem.clear();
    emit changed();
}

QList<Renewal::State> ApprovalsDesk::states() const
{
    if (!m_round)
    {
        return {};
    }

    const auto all = Renewal::states(m_round->requests, m_file.value_or(TrustFile()));
    return { all.begin(), all.end() };
}

int ApprovalsDesk::ready() const
{
    const auto all = states();
    return int(std::count(all.begin(), all.end(), Renewal::State::Ready));
}

// ---- changing the trust file -------------------------------------------------------------------------------------------------

Issuer::Validity ApprovalsDesk::validity(Account::Kind kind, bool shorter)
{
    const auto from = std::chrono::floor<std::chrono::seconds>(Time::now()) -
                      std::chrono::minutes(5); // a machine's clock may be a little behind
    return { from, from + (shorter ? Account::kShort : Account::lasts(kind)) };
}

std::string ApprovalsDesk::rootProblem(const std::string& rootSecret)
{
    std::string why;
    const auto root = KnownFleet::shared().root();

    if (!root)
    {
        return "Choose the root certificate in Settings first.";
    }

    return Issuer::with(*root, rootSecret, &why) ? std::string() : "That is not the key of " + root->name() + ".";
}

void ApprovalsDesk::fail(const QString& why, const Then& then)
{
    emit said(why, Tone::Danger);

    if (then)
    {
        then(false);
    }
}

// What waits is read again first: the list on the screen may be old.
void ApprovalsDesk::change(const std::string& rootSecret, Edit edit, const QString& done, Then then)
{
    load(
        [this, self = QPointer(this), rootSecret, edit = std::move(edit), done, then = std::move(then)](bool ok)
        {
            if (!self)
            {
                return;
            }

            if (!ok)
            {
                return fail(m_problem, then);
            }

            make(rootSecret, edit, done, then);
        });
}

void ApprovalsDesk::make(const std::string& rootSecret, const Edit& edit, const QString& done, Then then)
{
    const auto because = [&](const std::string& why)
    {
        fail(QStringLiteral("Nothing was changed. %1").arg(ServerReason::text(400, q(why))), then);
    };

    KnownFleet& fleet = KnownFleet::shared();
    const auto root = fleet.root();

    if (!root)
    {
        return because("choose the root certificate in Settings first");
    }

    std::string why;
    auto issuer = Issuer::with(*root, rootSecret, &why);
    auto editor = issuer ? m_round->edit(std::move(*issuer), fleet.trust(), &why) : std::nullopt;

    if (!editor)
    {
        return because(why);
    }

    if (why = edit(*editor, *m_round); !why.empty())
    {
        return because(why);
    }

    const auto next = editor->finish(Time::now(), &why);

    if (!next)
    {
        return because(why);
    }

    send("POST", QStringLiteral("/admin/trust"), m_round->answer(*next, m_round->roots), done,
         [this, self = QPointer(this), next = *next, roots = m_round->roots, then](bool ok)
         {
             if (!self)
             {
                 return;
             }

             std::string refused;
             if (ok && KnownFleet::shared().take(next.json, next.signature, &refused, roots) == Trust::Taken::Changed)
             {
                 emit trustTaken();
             }

             load(ok ? then : Then());

             if (!ok && then)
             {
                 then(false);
             }
         });
}

void ApprovalsDesk::renewAll(const std::string& rootSecret, Then then)
{
    const auto said = std::make_shared<Round::Done>();
    change(
        rootSecret,
        [said](TrustEditor& editor, const Round& round) -> std::string
        {
            *said = round.renewAll(&editor, validity());

            if (!said->renewed.empty())
            {
                return {};
            }

            return said->refused.empty() ? "every request needs a review first" : base::Text::join(said->refused, "; ");
        },
        {},
        [this, self = QPointer(this), said, then = std::move(then)](bool ok)
        {
            if (!self)
            {
                return;
            }

            if (ok)
            {
                QString text = QStringLiteral("Renewed: %1.").arg(q(base::Text::join(said->renewed, ", ")));

                if (!said->refused.empty())
                {
                    text += QStringLiteral(" Not renewed: %1.").arg(q(base::Text::join(said->refused, "; ")));
                }

                if (m_round && m_round->leftOut > 0)
                {
                    text +=
                        QStringLiteral(
                            " %1 releases were too many to look at: approve them again before the old certificates end.")
                            .arg(m_round->leftOut);
                }

                emit this->said(text, said->refused.empty() ? Tone::Success : Tone::Warning);
            }

            if (then)
            {
                then(ok);
            }
        });
}

// ---- asking the server --------------------------------------------------------------------------------------------------------

void ApprovalsDesk::send(const QByteArray& method, const QString& path, const Json& body, const QString& done,
                         Then then)
{
    m_client->request(method, path, QByteArray::fromStdString(body.dump()),
                      [this, self = QPointer(this), done, then = std::move(then)](int status, const QJsonObject& answer)
                      {
                          if (!self)
                          {
                              return;
                          }

                          if (status != 200)
                          {
                              emit said(ServerReason::text(status, answer.value(u"message").toString()), Tone::Danger);
                          }
                          else if (!done.isEmpty())
                          {
                              emit said(done, Tone::Success);
                          }

                          if (then)
                          {
                              then(status == 200);
                          }
                          else
                          {
                              load();
                          }
                      });
}

void ApprovalsDesk::withdraw(const std::string& fingerprint)
{
    send("DELETE", QStringLiteral("/admin/requests/%1").arg(q(fingerprint)), Json(Json::Object{}),
         QStringLiteral("The request is gone."), {});
}

void ApprovalsDesk::replaceServer(const std::string& newId)
{
    send("POST", QStringLiteral("/admin/signer"), Json().set("replace", newId),
         QStringLiteral("The server has a new key. Grant it in place of the old account, which is revoked by that."),
         {});
}

void ApprovalsDesk::replaceAutomation(const std::string& newId)
{
    send("POST", QStringLiteral("/admin/automation/replace"), Json().set("replace", newId),
         QStringLiteral("Automation has a new key. Grant it in place of the old account, which is revoked by that."),
         {});
}

void ApprovalsDesk::stopAutomation()
{
    send("POST", QStringLiteral("/admin/automation/stop"), Json(Json::Object{}),
         QStringLiteral("Automation is stopped."), {});
}

void ApprovalsDesk::resumeAutomation()
{
    send("POST", QStringLiteral("/admin/automation/resume"), Json(Json::Object{}), QStringLiteral("Automation is on."),
         {});
}

void ApprovalsDesk::publishAnswer(const QByteArray& answer)
{
    const auto o = Json::parse(answer.toStdString());

    if (!o || !(*o)["file"].isString())
    {
        return fail(QStringLiteral("That is not the answer from the computer with the root."), {});
    }

    send("POST", QStringLiteral("/admin/trust"), *o, QStringLiteral("Published."),
         [this, self = QPointer(this), o = *o](bool ok)
         {
             if (!self)
             {
                 return;
             }

             std::string why;
             if (ok && KnownFleet::shared().take(o["file"].asString(), o["signature"].asString(), &why,
                                                 o["roots"].asString()) == Trust::Taken::Changed)
             {
                 emit trustTaken();
             }

             load();
         });
}

} // namespace updraft::fleet_ui

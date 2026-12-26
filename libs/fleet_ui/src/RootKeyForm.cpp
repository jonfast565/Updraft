#include "updraft/fleet_ui/RootKeyForm.h"

#include "updraft/base/Secret.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/ApprovalKey.h"

#include <QFileDialog>

namespace updraft::fleet_ui {

using keys::KeyRing;

namespace {
const QString kKind = QStringLiteral("root-key");

std::string rootKeyId()
{
    const auto root = keys::KnownFleet::shared().root();
    return root ? root->key() : std::string();
}
}

RootKeyForm::RootKeyForm(QObject *parent) : QObject(parent), m_pick([this] { return QFileDialog::getOpenFileName(nullptr, tr("Root key file"), m_file); }) {}

void RootKeyForm::ask(const ApproverChange &what, Answer answer)
{
    if (m_answer) return;                                               // one at a time: nothing is approved for the other
    m_what = what;
    m_answer = std::move(answer);
    m_file.clear();
    m_problem.clear();
    m_keep = false;
    emit changed();
    emit asked();
}

bool RootKeyForm::saved() const { return KeyRing::shared().hasRootKey(rootKeyId()); }
bool RootKeyForm::mayKeep() const { return !saved() && KeyRing::shared().lasting(); }
QStringList RootKeyForm::recent() const { return Recent::files(kKind); }

void RootKeyForm::choose()
{
    if (const QString f = m_pick(); !f.isEmpty()) use(f);
}

void RootKeyForm::use(const QString &file)
{
    m_file = file;
    Recent::add(kKind, file);
    say({});
}

void RootKeyForm::forget()
{
    std::string why;
    KeyRing::shared().removeRootKey(&why);
    say(QString::fromStdString(why));
}

std::string RootKeyForm::load(std::string *why) const
{
    if (saved()) {
        const auto l = KeyRing::shared().rootKey(rootKeyId());
        *why = l.error;
        return l.ok() ? l.key : std::string();
    }
    const auto l = keys::ApprovalKey::load(keys::KeyRef::file(m_file.toStdString()));
    *why = l.error;
    return l.ok() ? l.key : std::string();
}

void RootKeyForm::approve()
{
    if (!m_answer || !whyNot().isEmpty()) return;
    std::string why, key = load(&why);
    if (why.empty()) why = ApprovalsDesk::rootProblem(key);
    if (why.empty() && mayKeep() && m_keep) KeyRing::shared().saveRootKey(key, &why);
    if (why.empty()) {
        std::exchange(m_answer, {})(key);
        emit finished();
    }
    base::Secret::wipe(key);
    say(QString::fromStdString(why));
}

void RootKeyForm::close()
{
    m_answer = {};
    m_file.clear();
    say({});
}

void RootKeyForm::say(const QString &problem)
{
    m_problem = problem;
    emit changed();
}

} // namespace updraft::fleet_ui

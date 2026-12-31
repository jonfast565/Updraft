#include "updraft/people_ui/RootKeyForm.h"

#include "updraft/base/Secret.h"
#include "updraft/fleet_forms/Recent.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KnownFleet.h"

#include <QFileDialog>

namespace updraft::fleet_ui
{

using keys::KeyRing;

namespace
{

const QString kKind = QStringLiteral("root-key");

}

std::string RootKeyForm::rootKeyId()
{
    const auto root = keys::KnownFleet::shared().root();

    return root ? root->key() : std::string();
}

RootKeyForm::RootKeyForm(QObject* parent)
    : QObject(parent),
      m_pick(
          [this]
          {
              return QFileDialog::getOpenFileName(nullptr, tr("Main key file"), m_file);
          })
{}

void RootKeyForm::ask(const ApproverChange& what, Answer answer)
{
    if (m_answer)
    {
        return; // one at a time: nothing is approved for the other
    }

    m_what = what;

    if (KeyRing::shared().holds(m_what.readOut))
    {
        m_what.readOut.clear(); // it was made on this computer: nobody has to read it out
    }

    m_print.clear();
    m_answer = std::move(answer);
    m_file.clear();
    m_problem.clear();
    m_keep = false;
    emit changed();
    emit asked();
}

bool RootKeyForm::saved() const
{
    return KeyRing::shared().hasRootKey(rootKeyId());
}

bool RootKeyForm::mayKeep() const
{
    return !saved() && KeyRing::shared().lasting();
}

QStringList RootKeyForm::recent() const
{
    return Recent::files(kKind);
}

QString RootKeyForm::whyNot() const
{
    if (!fits())
    {
        return printProblem().isEmpty() ? tr("Type the fingerprint first.") : tr("Something above is not right.");
    }

    return saved() || !m_file.isEmpty() ? QString() : tr("Choose the main key.");
}

// Too short is no mistake while somebody types.
QString RootKeyForm::printProblem() const
{
    const auto currentSays = says();

    if (!asksPrint() || currentSays == certs::ReadOut::Says::Nothing || currentSays == certs::ReadOut::Says::TooShort)
    {
        return {};
    }

    return QString::fromStdString(certs::ReadOut::problem(currentSays));
}

QString RootKeyForm::wholePrint() const
{
    return asksPrint() && fits() ? ApproverChange::fingerprint(m_what.readOut) : QString();
}

void RootKeyForm::choose()
{
    if (const QString pick = m_pick(); !pick.isEmpty())
    {
        use(pick);
    }
}

void RootKeyForm::use(const QString& file)
{
    m_file = file;
    Recent::add(kKind, file);
    say({});
}

void RootKeyForm::forget()
{
    std::string why;

    KeyRing::shared().removeRootKey(&why);
    emit ringChanged();
    say(QString::fromStdString(why));
}

std::string RootKeyForm::load(std::string* why) const
{
    if (saved())
    {
        const auto rootKey = KeyRing::shared().rootKey(rootKeyId());
        *why = rootKey.error;

        return rootKey.ok() ? rootKey.key : std::string();
    }

    const auto key = keys::ApprovalKey::load(keys::KeyRef::file(m_file.toStdString()));
    *why = key.error;

    return key.ok() ? key.key : std::string();
}

void RootKeyForm::approve()
{
    if (!m_answer || !whyNot().isEmpty())
    {
        return;
    }

    std::string why;
    std::string key = load(&why);

    if (why.empty())
    {
        why = ApprovalsDesk::rootProblem(key);
    }

    if (why.empty() && mayKeep() && m_keep)
    {
        KeyRing::shared().saveRootKey(key, true, &why); // it came from a file, which stays
    }

    if (why.empty())
    {
        std::exchange(m_answer, {})(key);
        emit finished();
        emit ringChanged();
    }

    base::Secret::wipe(key);
    say(QString::fromStdString(why));
}

void RootKeyForm::close()
{
    m_answer = {};
    m_print.clear();
    m_file.clear();
    say({});
}

void RootKeyForm::say(const QString& problem)
{
    m_problem = problem;
    emit changed();
}

} // namespace updraft::fleet_ui

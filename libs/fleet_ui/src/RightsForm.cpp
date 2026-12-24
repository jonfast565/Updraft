#include "updraft/fleet_ui/RightsForm.h"

#include "updraft/fleet_ui/FleetTrust.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/model/SignerLabel.h"

#include <algorithm>

namespace updraft::fleet_ui {

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
bool has(const std::vector<std::string> &list, const std::string &one) { return std::find(list.begin(), list.end(), one) != list.end(); }
}

RightsForm::RightsForm(QObject *parent) : QObject(parent), m_rows({"text", "ticked"}) {}

void RightsForm::begin(const certs::Renewal &request, const TrustFile &file)
{
    m_request = request;
    m_file = file;
    m_account = {};
    m_kind = Account::Kind::Person;
    m_may = SignerChange::usual(m_kind);
    open();
}

void RightsForm::begin(const Account &account)
{
    m_request.reset();
    m_file = {};
    m_account = account;
    m_kind = account.kind;
    m_may = account.may;
    open();
}

void RightsForm::open()
{
    m_label.clear();
    m_place = 0;
    m_compared = false;
    show();
    emit asked();
}

void RightsForm::show()
{
    static const std::string kCommand = "command:";
    QList<QVariantMap> rows;
    for (const std::string &r : SignerChange::possible(m_kind))
        rows << QVariantMap{{"key", q(r)}, {"text", q(r.starts_with(kCommand) ? r.substr(kCommand.size()) : r)}, {"ticked", has(m_may, r)}};
    m_rows.put(rows);
    emit changed();
}

QString RightsForm::title() const { return granting() ? tr("Grant %1").arg(account()) : tr("Rights of %1").arg(account()); }

QStringList RightsForm::places() const
{
    QStringList out{tr("A new account")};
    for (const Account &a : m_file.accounts) out << tr("In place of %1, which is revoked").arg(q(a.name()));
    return out;
}

void RightsForm::setPlace(int at)
{
    m_place = at;
    emit changed();
}

// One that takes another's place gets that one's rights, kind and name.
QString RightsForm::takes() const
{
    const Account *a = replaced();
    return a ? tr("It gets the rights of %1: %2.").arg(q(a->name()), a->may.empty() ? tr("nothing") : FleetTrust::mayText(*a)) : QString();
}

void RightsForm::setService(bool on)
{
    if (on == service()) return;
    m_kind = on ? Account::Kind::Service : Account::Kind::Person;
    m_may = SignerChange::usual(m_kind);
    show();
}

QString RightsForm::labelProblem() const
{
    const std::string label = m_label.trimmed().toStdString();
    if (!granting() || replaced() || label.empty()) return {};
    if (!SignerLabel::valid(label)) return tr("One line of up to %1 characters that all show.").arg(int(SignerLabel::kMaxLength));
    const std::string folded = SignerLabel::folded(label);
    const auto same = std::find_if(m_file.accounts.begin(), m_file.accounts.end(), [&](const Account &a) { return SignerLabel::folded(a.name()) == folded; });
    return same == m_file.accounts.end() ? QString() : tr("It looks the same as the name of another account.");
}

QString RightsForm::rightsProblem() const
{
    if (replaced()) return {};
    const std::string why = service() ? Right::serviceProblem(may()) : Right::personProblem(may());
    return why.empty() ? QString() : ServerReason::text(400, q(why));
}

QString RightsForm::whyNot() const
{
    if (granting() && !m_compared) return tr("Compare the fingerprint first.");
    if (granting() && !replaced() && m_may.empty()) return tr("Tick what it may do.");
    if (!granting() && may() == [a = m_account.may]() mutable { std::sort(a.begin(), a.end()); return a; }()) return tr("Nothing is different.");
    return labelProblem().isEmpty() && rightsProblem().isEmpty() ? QString() : tr("Something above is not right.");
}

// A right this version does not know has no box, and stays as it is.
void RightsForm::toggle(const QString &right)
{
    const std::string r = right.toStdString();
    const auto it = std::find(m_may.begin(), m_may.end(), r);
    if (it != m_may.end()) m_may.erase(it);
    else m_may.push_back(r);
    show();
}

std::vector<std::string> RightsForm::may() const
{
    auto out = m_may;
    std::sort(out.begin(), out.end());
    return out;
}

void RightsForm::submit()
{
    if (!whyNot().isEmpty()) return;
    const Account *old = replaced();
    const SignerChange change = granting() ? SignerChange::grant(*m_request, old ? old->id : std::string(), {m_kind, m_label.trimmed().toStdString(), may(), {}}) : SignerChange::rights(m_account, may());
    emit finished();
    emit wanted(change);
}

void RightsForm::close()
{
    m_compared = false;
    emit changed();
}

} // namespace updraft::fleet_ui

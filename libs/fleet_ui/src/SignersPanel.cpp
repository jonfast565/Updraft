#include "updraft/fleet_ui/SignersPanel.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/SigningMode.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/TrustPanel.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLocale>
#include <QMenu>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using base::Time;
using base::TimePoint;
using certs::Renewal;
using certs::RenewalRound;
using certs::TrustEditor;
using fleet::SigningMode;
using ui_style::InfoBubble;
using ui_style::Tone;
using P = DialogParts;

namespace {
enum Col { Name, May, Machines, Until, State, ColCount };
enum WaitingCol { For, Key, What, WaitingCols };
constexpr int kId = Qt::UserRole;

QString q(const std::string &s) { return QString::fromStdString(s); }

QString day(TimePoint t) { return QLocale().toString(QtTime::fromStd(t).toLocalTime().date(), QLocale::ShortFormat); }

QString waitsAs(Renewal::State s)
{
    static const std::map<Renewal::State, QString> kSay{{Renewal::State::Ready, QStringLiteral("Renewal, proven")}, {Renewal::State::Granted, QStringLiteral("Granted")}, {Renewal::State::NewAccount, QStringLiteral("New account")},
                                                        {Renewal::State::NoProof, QStringLiteral("Not proven")}, {Renewal::State::Rival, QStringLiteral("Another key waits under this name")}};
    return kSay.at(s);
}
}

SignersPanel::SignersPanel(SigningDesk *desk, QWidget *parent)
    : QWidget(parent), m_desk(desk), m_waiting(table(QStringLiteral("Waiting requests"), {"Account", "Key", "Request"}, What)),
      m_people(table(QStringLiteral("People"), {"Person", "May", "Machines", "Until", "State"}, May)), m_services(table(QStringLiteral("Services"), {"Service", "May", "Machines", "Until", "State"}, May)),
      m_waitingTitle(P::text(QStringLiteral("Waiting"))), m_server(P::text({}, true)), m_result(P::callout()), m_renew(P::button(QStringLiteral("Renew all…"), true)),
      m_grant(P::button(QStringLiteral("Grant…"))), m_remove(P::button(QStringLiteral("Turn down"))), m_rights(P::button(QStringLiteral("Rights…"))), m_drop(P::button(QStringLiteral("End old certificate…"))),
      m_revoke(P::button(QStringLiteral("Revoke…"))), m_replaceServer(P::button(QStringLiteral("Replace this server's key…"))), m_more(P::button(QStringLiteral("Root elsewhere"))), m_mode(new QComboBox)
{
    askRoot = [this](const RootKeyDialog::Text &text) { RootKeyDialog d(text, window()); return d.exec() == QDialog::Accepted ? d.secret() : std::string(); };
    askText = [this](const QString &title, const QString &label, const QString &suggestion) { return QInputDialog::getText(window(), title, label, QLineEdit::Normal, suggestion).trimmed(); };
    askFile = [this](bool save) {
        const QString filter = QStringLiteral("Updraft (*.json)");
        return save ? QFileDialog::getSaveFileName(window(), QStringLiteral("Save requests"), QStringLiteral("requests.json"), filter) : QFileDialog::getOpenFileName(window(), QStringLiteral("Open answer"), {}, filter);
    };
    m_mode->setAccessibleName(QStringLiteral("How much needs a person"));
    m_result->setAccessibleName(QStringLiteral("What happened"));
    m_server->setAccessibleName(QStringLiteral("This server's account"));
    auto *menu = new QMenu(m_more);
    connect(menu->addAction(QStringLiteral("Save requests for the root's computer…")), &QAction::triggered, this, &SignersPanel::saveRound);
    connect(menu->addAction(QStringLiteral("Open its answer…")), &QAction::triggered, this, &SignersPanel::openAnswer);
    m_more->setMenu(menu);
    m_more->setToolTip(QStringLiteral("For a root key on another computer"));

    auto *top = new QHBoxLayout;
    top->addWidget(P::text(QStringLiteral("Everyday work")));
    top->addWidget(m_mode);
    top->addWidget(new InfoBubble(QStringLiteral("how much needs a person"), QStringLiteral("The server signs: rollouts, recalls and settings need only a sign-in with a second factor. Scripts, terminals and new software need a person's key. "
        "Two people: what runs code needs two keys, and terminals and remote desktop are off, because one person could do all of it there. People only: the server signs nothing.")));
    top->addStretch(1);
    top->addWidget(m_more);
    top->addWidget(m_renew);
    auto *asked = new QHBoxLayout;
    asked->addWidget(m_grant);
    asked->addWidget(m_remove);
    asked->addStretch(1);
    auto *actions = new QHBoxLayout;
    for (QPushButton *b : {m_rights, m_drop, m_revoke}) actions->addWidget(b);
    actions->addStretch(1);
    actions->addWidget(m_replaceServer);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 8, 0, 0);
    l->setSpacing(8);
    l->addLayout(top);
    l->addWidget(m_result);
    l->addWidget(m_waitingTitle);
    l->addWidget(m_waiting);
    l->addLayout(asked);
    l->addWidget(P::text(QStringLiteral("People")));
    l->addWidget(m_people, 3);
    l->addWidget(P::text(QStringLiteral("Services")));
    l->addWidget(m_services, 2);
    l->addLayout(actions);
    l->addWidget(m_server);

    connect(m_desk, &SigningDesk::changed, this, &SignersPanel::show);
    connect(m_desk, &SigningDesk::said, this, &SignersPanel::say);
    connect(m_renew, &QPushButton::clicked, this, &SignersPanel::renewAll);
    connect(m_grant, &QPushButton::clicked, this, &SignersPanel::askGrant);
    connect(m_remove, &QPushButton::clicked, this, [this] { if (const auto r = request()) m_desk->withdraw(r->fingerprint()); });
    connect(m_rights, &QPushButton::clicked, this, &SignersPanel::askRights);
    connect(m_drop, &QPushButton::clicked, this, &SignersPanel::askDrop);
    connect(m_revoke, &QPushButton::clicked, this, &SignersPanel::askRevoke);
    connect(m_replaceServer, &QPushButton::clicked, this, &SignersPanel::askReplaceServer);
    connect(m_mode, &QComboBox::activated, this, &SignersPanel::askMode);
    for (Row *t : {m_waiting, m_people, m_services}) connect(t, &QTableWidget::itemSelectionChanged, this, [this, t] { selectionChanged(t); });
    show();
}

SignersPanel::Row *SignersPanel::table(const QString &name, const QStringList &columns, int stretch)
{
    auto *t = new QTableWidget(0, int(columns.size()));
    t->setAccessibleName(name);
    t->setHorizontalHeaderLabels(columns);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->setMinimumHeight(84);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    return t;
}

void SignersPanel::say(const QString &text, Tone tone) { P::say(m_result, text, tone); }

// ---- showing -------------------------------------------------------------------------------------------------------------------

QString SignersPanel::stateOf(const Account &a, TimePoint now)
{
    const auto left = a.until() - now;
    if (left <= left.zero()) return QStringLiteral("Ended");
    if (left <= AccountCertificate::kRenewBefore) return QStringLiteral("Ends in %1 days").arg(std::chrono::ceil<std::chrono::days>(left).count());
    return a.certificates.size() > 1 ? QStringLiteral("Old and new both count") : QString();
}

void SignersPanel::show()
{
    fillWaiting();
    fill(m_people, Account::Kind::Person);
    fill(m_services, Account::Kind::Service);
    fillMode();
    showServer();
    const int ready = m_desk->ready();
    m_renew->setText(ready ? QStringLiteral("Renew all (%1)…").arg(ready) : QStringLiteral("Renew all…"));
    m_renew->setEnabled(ready > 0);
    m_more->setEnabled(m_desk->round().has_value());
    if (!m_desk->problem().isEmpty()) say(m_desk->problem(), Tone::Danger);
    selectionChanged(nullptr);
}

void SignersPanel::fill(Row *t, Account::Kind kind)
{
    const QString kept = t->selectedItems().isEmpty() ? QString() : t->item(t->selectedItems().first()->row(), Name)->data(kId).toString();
    const QSignalBlocker quiet(t);
    t->setRowCount(0);
    if (!m_desk->file()) return;
    const TimePoint now = Time::now();
    for (const Account &a : m_desk->file()->accounts) {
        if (a.kind != kind) continue;
        const int r = t->rowCount();
        t->insertRow(r);
        const QString cells[ColCount] = {q(a.name()), a.may.empty() ? QStringLiteral("Nothing") : TrustPanel::mayText(a), a.allMachines ? QStringLiteral("All") : QString::number(a.machines.size()), day(a.until()), stateOf(a, now)};
        for (int c = 0; c < ColCount; ++c) t->setItem(r, c, new QTableWidgetItem(cells[c]));
        t->item(r, Name)->setData(kId, q(a.id));
        QStringList keys;
        for (const AccountCertificate &c : a.certificates) keys << QStringLiteral("%1, until %2").arg(q(c.fingerprint()), day(c.until));
        t->item(r, Name)->setToolTip(q(a.id) + u'\n' + keys.join(u'\n'));
        t->item(r, May)->setToolTip(q(base::Text::join(a.may, ", ")));
        if (q(a.id) == kept) t->selectRow(r);
    }
}

void SignersPanel::fillWaiting()
{
    const auto states = m_desk->states();
    const bool any = !states.isEmpty();
    for (QWidget *w : std::initializer_list<QWidget *>{m_waitingTitle, m_waiting, m_grant, m_remove}) w->setVisible(any);
    const QSignalBlocker quiet(m_waiting);
    m_waiting->setRowCount(int(states.size()));
    for (int r = 0; r < states.size(); ++r) {
        const Renewal &one = m_desk->round()->requests[std::size_t(r)];
        const QString fingerprint = q(one.fingerprint());
        m_waiting->setItem(r, For, new QTableWidgetItem(q(one.account())));
        m_waiting->setItem(r, Key, new QTableWidgetItem(q(KeyFingerprint::shortForm(one.fingerprint()))));
        m_waiting->setItem(r, What, new QTableWidgetItem(waitsAs(states[r])));
        m_waiting->item(r, For)->setData(kId, fingerprint);
        m_waiting->item(r, Key)->setToolTip(fingerprint);
    }
    // As high as its rows, up to about five of them: the accounts below need the room.
    int height = m_waiting->horizontalHeader()->sizeHint().height() + 2 * m_waiting->frameWidth() + 2;
    for (int r = 0; r < std::min(5, m_waiting->rowCount()); ++r) height += m_waiting->rowHeight(r);
    m_waiting->setFixedHeight(height);
}

// The mode is what the rights come to. When none fits, they were changed one by one.
void SignersPanel::fillMode()
{
    const std::pair<SigningMode::Kind, QString> modes[] = {{SigningMode::Kind::Central, QStringLiteral("The server signs")}, {SigningMode::Kind::TwoPeople, QStringLiteral("The server signs, two people for code")},
                                                           {SigningMode::Kind::People, QStringLiteral("People only")}};
    const QSignalBlocker quiet(m_mode);
    m_mode->clear();
    int now = -1;
    for (const auto &[kind, text] : modes) {
        m_mode->addItem(text, int(kind));
        if (!m_desk->file() || now >= 0) continue;
        const auto c = SigningMode::change(kind, *m_desk->file());
        if (c.may.empty() && c.cosign == m_desk->file()->cosign) now = m_mode->count() - 1;
    }
    m_mode->setPlaceholderText(QStringLiteral("Set one by one"));
    m_mode->setCurrentIndex(now);
    m_mode->setEnabled(m_desk->file().has_value());
}

void SignersPanel::showServer()
{
    const QJsonObject &s = m_desk->signer();
    m_replaceServer->setVisible(!s.isEmpty());
    const QString problem = s.value(u"problem").toString();
    m_server->setText(s.isEmpty() ? QStringLiteral("This server has no account and signs nothing.")
                      : problem.isEmpty() ? QStringLiteral("This server signs as %1.").arg(s.value(u"account").toString())
                                          : QStringLiteral("This server (%1) signs nothing: %2.").arg(s.value(u"account").toString(), problem));
    m_server->setToolTip(s.value(u"fingerprint").toString());
}

// One account at a time, whichever of the two lists it is in.
void SignersPanel::selectionChanged(Row *from)
{
    if (from == m_people || from == m_services) {
        Row *other = from == m_people ? m_services : m_people;
        const QSignalBlocker quiet(other);
        if (!from->selectedItems().isEmpty()) other->clearSelection();
    }
    const auto a = selected();
    m_rights->setEnabled(a.has_value());
    m_revoke->setEnabled(a.has_value());
    m_drop->setEnabled(a && a->certificates.size() > 1);
    const bool waits = !m_waiting->selectedItems().isEmpty();
    m_grant->setEnabled(waits);
    m_remove->setEnabled(waits);
}

std::optional<Account> SignersPanel::selected() const
{
    for (const Row *t : {m_people, m_services}) {
        const auto items = t->selectedItems();
        if (items.isEmpty() || !m_desk->file()) continue;
        const Account *a = m_desk->file()->find(t->item(items.first()->row(), Name)->data(kId).toString().toStdString());
        if (a) return *a;
    }
    return std::nullopt;
}

std::optional<Renewal> SignersPanel::request() const
{
    const auto items = m_waiting->selectedItems();
    if (items.isEmpty() || !m_desk->round()) return std::nullopt;
    const std::string fingerprint = m_waiting->item(items.first()->row(), For)->data(kId).toString().toStdString();
    for (const Renewal &r : m_desk->round()->requests) if (r.fingerprint() == fingerprint) return r;
    return std::nullopt;
}

// ---- changing ------------------------------------------------------------------------------------------------------------------

void SignersPanel::change(const RootKeyDialog::Text &text, SigningDesk::Edit edit, const QString &done)
{
    if (const std::string root = askRoot(text); !root.empty()) m_desk->change(root, std::move(edit), done);
}

void SignersPanel::renewAll()
{
    QStringList who;
    const auto states = m_desk->states();
    for (int i = 0; i < states.size(); ++i) if (states[i] == Renewal::State::Ready) who << q(m_desk->round()->requests[std::size_t(i)].account());
    const std::string root = askRoot({QStringLiteral("Renew certificates"), QStringLiteral("90 more days for: %1.").arg(who.join(QStringLiteral(", "))), {}, QStringLiteral("Renew")});
    if (!root.empty()) m_desk->renewAll(root);
}

// The request itself goes along, found again by its fingerprint: only the key a person compared gets in.
void SignersPanel::grant(const Renewal &request, const AccountRightsDialog &as)
{
    const std::string fingerprint = request.fingerprint(), instead = as.inPlaceOf();
    const TrustEditor::Entry who{as.kind(), as.label(), as.may(), {}};
    const QString id = q(request.account());
    const RootKeyDialog::Text text = instead.empty()
        ? RootKeyDialog::Text{QStringLiteral("Grant %1").arg(id), QStringLiteral("%1 may sign: %2.").arg(id, q(base::Text::join(who.may, ", "))), {}, QStringLiteral("Grant")}
        : RootKeyDialog::Text{QStringLiteral("Replace %1").arg(q(instead)), QStringLiteral("%1 gets the rights of %2.").arg(id, q(instead)),
                              QStringLiteral("What %1 signed counts no longer: the policy and releases have to be signed again.").arg(q(instead)), QStringLiteral("Replace")};
    change(text, [fingerprint, instead, who](TrustEditor &e, const RenewalRound &round) -> std::string {
        const auto it = std::find_if(round.requests.begin(), round.requests.end(), [&](const Renewal &r) { return r.fingerprint() == fingerprint; });
        if (it == round.requests.end()) return "that request is no longer there";
        if (instead.empty()) return e.add(it->request(), who, SigningDesk::validity());
        e.forgetReleasesOf(instead, round.releases);
        return e.replace(instead, it->request(), SigningDesk::validity());
    }, instead.empty() ? QStringLiteral("%1 may sign now.").arg(id) : QStringLiteral("%1 is revoked, and %2 is in its place.").arg(q(instead), id));
}

void SignersPanel::askGrant()
{
    const auto r = request();
    if (!r) return;
    const TrustFile file = m_desk->file().value_or(TrustFile());
    if (!file.find(r->account())) {
        AccountRightsDialog d(*r, file, window());
        if (d.exec() == QDialog::Accepted) grant(*r, d);
        return;
    }
    // The next certificate of an account that is there. Without a proof, or with a rival, it takes a person who compared.
    const bool proven = r->provenBy(file) != nullptr;
    change({QStringLiteral("Renew %1").arg(q(r->account())), QStringLiteral("90 more days for %1, key %2").arg(q(r->account()), q(r->fingerprint())),
            proven ? QString() : QStringLiteral("This request does not prove that it comes from %1. Compare the fingerprint with them, by phone for example.").arg(q(r->account())), QStringLiteral("Renew")},
           [fingerprint = r->fingerprint()](TrustEditor &e, const RenewalRound &round) -> std::string {
               const auto it = std::find_if(round.requests.begin(), round.requests.end(), [&](const Renewal &one) { return one.fingerprint() == fingerprint; });
               if (it == round.requests.end()) return "that request is no longer there";
               e.keepReleasesOf(it->account(), round.releases);
               return it->provenBy(e.file()) ? e.renew(*it, SigningDesk::validity()) : e.renew(it->request(), SigningDesk::validity());
           }, QStringLiteral("%1 has a new certificate.").arg(q(r->account())));
}

void SignersPanel::askRights()
{
    const auto a = selected();
    if (!a) return;
    AccountRightsDialog d(*a, window());
    if (d.exec() != QDialog::Accepted) return;
    const auto may = d.may();
    change({QStringLiteral("Change rights"), QStringLiteral("%1 may sign: %2.").arg(q(a->name()), may.empty() ? QStringLiteral("nothing") : q(base::Text::join(may, ", "))), {}, QStringLiteral("Change")},
           [id = a->id, may](TrustEditor &e, const RenewalRound &) { return e.allow(id, may); }, QStringLiteral("The rights of %1 are changed.").arg(q(a->name())));
}

void SignersPanel::askDrop()
{
    const auto a = selected();
    if (!a || a->certificates.size() < 2) return;
    change({QStringLiteral("End old certificate"), QStringLiteral("Of %1, only the newer certificate counts from now on.").arg(q(a->name())), QStringLiteral("A policy signed with the old one ends too. Has %1 switched to the new one?").arg(q(a->name())),
            QStringLiteral("End it")},
           [id = a->id, fingerprint = a->certificates.front().fingerprint()](TrustEditor &e, const RenewalRound &round) { e.keepReleasesOf(id, round.releases); return e.drop(id, fingerprint); },
           QStringLiteral("The old certificate of %1 has ended.").arg(q(a->name())));
}

void SignersPanel::askRevoke()
{
    const auto a = selected();
    if (!a) return;
    change({QStringLiteral("Revoke %1").arg(q(a->name())), QStringLiteral("%1 may sign nothing any more, and the name is never used again.").arg(q(a->name())),
            QStringLiteral("What %1 signed counts no longer: the policy and releases have to be signed again.").arg(q(a->name())), QStringLiteral("Revoke")},
           [id = a->id](TrustEditor &e, const RenewalRound &round) { e.forgetReleasesOf(id, round.releases); return e.revoke(id); }, QStringLiteral("%1 is revoked.").arg(q(a->name())));
}

void SignersPanel::askMode()
{
    const auto kind = SigningMode::Kind(m_mode->currentData().toInt());
    const QString warning = kind == SigningMode::Kind::TwoPeople ? QStringLiteral("Terminals and remote desktop are taken away from everybody.")
                            : kind == SigningMode::Kind::People  ? QStringLiteral("The policy the server signed ends with this: a person has to sign it again.") : QString();
    const QString name = m_mode->currentText();
    fillMode();   // until it is so
    change({QStringLiteral("How much needs a person"), name + u'.', warning, QStringLiteral("Change")},
           [kind](TrustEditor &e, const RenewalRound &) -> std::string {
               const auto c = SigningMode::change(kind, e.file());
               for (const auto &[id, may] : c.may) if (const std::string why = e.allow(id, may); !why.empty()) return why;
               return e.twoPeople(c.cosign);
           }, name + u'.');
}

void SignersPanel::askReplaceServer()
{
    const QString now = m_desk->signer().value(u"account").toString();
    const QString id = askText(QStringLiteral("Replace this server's key"), QStringLiteral("For a key that was stolen. Name of the new account"), now + QStringLiteral("-2"));
    if (!id.isEmpty()) m_desk->replaceServer(id.toStdString());
}

// ---- a root on another computer ----------------------------------------------------------------------------------------------------

void SignersPanel::saveRound()
{
    const QString file = m_desk->round() ? askFile(true) : QString();
    if (file.isEmpty()) return;
    std::string why;
    const bool ok = base::Fs::writeFileAtomic(file.toStdString(), m_desk->round()->toJson().dump() + "\n", base::Fs::Access::KeepOrShared, &why);
    say(ok ? QStringLiteral("Saved. On the computer with the root: updraftctl cert renew --round FILE --out ANSWER") : P::reason(400, q(why)), ok ? Tone::Success : Tone::Danger);
}

void SignersPanel::openAnswer()
{
    const QString file = askFile(false);
    if (file.isEmpty()) return;
    std::string why;
    const auto text = base::Fs::readFile(file.toStdString(), RenewalRound::kMaxBytes, &why);
    if (!text) return say(P::reason(400, q(why)), Tone::Danger);
    m_desk->publishAnswer(QByteArray::fromStdString(*text));
}

} // namespace updraft::fleet_ui

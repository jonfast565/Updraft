#include "updraft/fleet_ui/TrustPanel.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Signers.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using certs::Certificate;
using keys::KeyRing;
using keys::KnownFleet;

namespace {
enum Col { Name, Kind, May, Until, ColCount };
}

TrustPanel::TrustPanel(QtFleetClient *client, QWidget *parent)
    : QWidget(parent), m_client(client), m_table(new QTableWidget(0, ColCount)), m_choose(new QPushButton(QStringLiteral("Choose root certificate…"))), m_status(new QLabel), m_note(new QLabel)
{
    chooseFile = [this] { return QFileDialog::getOpenFileName(this, QStringLiteral("Root certificate"), {}, QStringLiteral("Certificates (*.pem *.crt *.cer)")); };
    confirm = [this](const QString &title, const QString &question, const QString &yes) {
        QMessageBox box(QMessageBox::Warning, title, question, QMessageBox::Cancel, window());
        const auto *agree = box.addButton(yes, QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        return box.clickedButton() == agree;
    };
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setAccessibleName(QStringLiteral("The fleet this computer works for"));
    m_table->setAccessibleName(QStringLiteral("Accounts that may sign"));
    m_table->setHorizontalHeaderLabels({"Account", "Kind", "May", "Until"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(May, QHeaderView::Stretch);
    m_note->setWordWrap(true);
    m_note->setTextFormat(Qt::PlainText);
    m_note->setObjectName(QStringLiteral("callout"));
    m_note->setMargin(8);
    m_note->setAccessibleName(QStringLiteral("What is wrong with the trust file"));
    auto *row = new QHBoxLayout;
    row->addWidget(m_choose);
    row->addWidget(new ui_style::InfoBubble(QStringLiteral("the root certificate"), QStringLiteral("The file every machine is set up with. It signs the list of accounts, and that list says who may do what. "
        "Get it from whoever set the fleet up, not from the server.")));
    row->addStretch(1);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_status);
    l->addWidget(m_table);
    l->addLayout(row);
    l->addWidget(m_note);
    connect(m_choose, &QPushButton::clicked, this, &TrustPanel::choose);
    connect(client, &QtFleetClient::commandsChanged, this, &TrustPanel::ask);
    m_trust = KnownFleet::shared().trust();
    say(QString::fromStdString(KnownFleet::shared().problem()));
    show();
}

void TrustPanel::say(const QString &problem)
{
    ui_style::Callout::apply(m_note, ui_style::Tone::Danger);
    m_note->setText(problem);
    m_note->setVisible(!problem.isEmpty());
}

QString TrustPanel::mayText(const Account &a)
{
    static const std::string kCommand = "command:";
    const auto &table = fleet::Rights::table();
    const bool every = std::all_of(table.begin(), table.end(), [&](const fleet::Rights::Entry &e) { return !e.person || a.allows(fleet::Rights::of(e.action)); });
    std::vector<std::string> plain, commands;
    for (const std::string &right : a.may) right.starts_with(kCommand) ? commands.push_back(right.substr(kCommand.size())) : plain.push_back(right);
    if (every) commands = {"every command"};
    plain.insert(plain.end(), commands.begin(), commands.end());
    return QString::fromStdString(base::Text::join(plain, ", "));
}

// As high as its rows, up to about six of them.
void TrustPanel::fitTable()
{
    m_table->resizeRowsToContents();
    int height = m_table->horizontalHeader()->sizeHint().height() + 2 * m_table->frameWidth() + 2;
    for (int r = 0; r < m_table->rowCount(); ++r) height += m_table->rowHeight(r);
    m_table->setFixedHeight(std::min(height, 220));
}

void TrustPanel::show()
{
    const auto root = KnownFleet::shared().root();
    const TrustFile *f = m_trust.file() ? &*m_trust.file() : nullptr;
    m_status->setText(!root ? QStringLiteral("No root certificate yet, so nothing can be signed.")
                      : !f  ? QStringLiteral("%1. The server has no trust file yet.").arg(QString::fromStdString(root->name()))
                            : QStringLiteral("%1, trust file %2").arg(QString::fromStdString(root->name())).arg(f->serial));
    m_status->setToolTip(root ? QString::fromStdString(KeyFingerprint::of(root->key())) : QString());
    m_table->setVisible(f);
    m_table->setRowCount(f ? int(f->accounts.size()) : 0);
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const Account &a = f->accounts[std::size_t(r)];
        base::TimePoint until{};
        for (const AccountCertificate &c : a.certificates) until = std::max(until, c.until);
        const QString texts[] = {QString::fromStdString(a.name()), QString::fromLatin1(a.kind == Account::Kind::Person ? "Person" : "Service"), mayText(a),
                                 QLocale().toString(QtTime::fromStd(until).toLocalTime().date(), QLocale::ShortFormat)};
        for (int c = 0; c < ColCount; ++c) m_table->setItem(r, c, new QTableWidgetItem(texts[c]));
        m_table->item(r, May)->setToolTip(QString::fromStdString(base::Text::join(a.may, ", ")));
    }
    fitTable();
}

void TrustPanel::refresh()
{
    const Trust now = KnownFleet::shared().trust();
    const bool same = now.root() == m_trust.root() && now.json() == m_trust.json();
    m_trust = now;
    if (same) return;
    show();
    switchToNewKey();
    emit changed();
}

void TrustPanel::ask()
{
    if (!KnownFleet::shared().root()) return;
    const std::string seen = !m_seen.empty() ? m_seen : m_trust.file() ? Trust::seenAs(m_trust.json(), m_trust.signature(), {}) : std::string();
    m_client->poll(QStringLiteral("/admin/trust?seen=%1").arg(QString::fromStdString(seen)), [this](int status, const QJsonObject &body) {
        const QJsonObject t = body.value(u"trust").toObject();
        if (status != 200 || t.isEmpty()) return;
        std::string why;
        const std::string file = t.value(u"file").toString().toStdString(), sig = t.value(u"signature").toString().toStdString(), roots = t.value(u"roots").toString().toStdString();
        const auto taken = KnownFleet::shared().take(file, sig, &why, roots);
        m_seen = Trust::seenAs(file, sig, roots);
        say(taken == Trust::Taken::Refused ? QStringLiteral("The server's trust file is refused: %1.").arg(QString::fromStdString(why)) : QString());
        refresh();
    });
}

void TrustPanel::choose()
{
    const QString file = chooseFile();
    if (file.isEmpty()) return;
    std::string why;
    const auto pem = base::Fs::readFile(file.toStdString(), Certificate::kMaxPem, &why);
    const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;
    if (!root) return say(QString::fromStdString(why));
    KnownFleet &fleet = KnownFleet::shared();
    const auto before = fleet.root();
    if (before && before->der() != root->der()
        && !confirm(QStringLiteral("Change the fleet?"), QStringLiteral("Accounts of the fleet “%1” count no longer on this computer.").arg(QString::fromStdString(before->name())), QStringLiteral("Change"))) return;
    if (!fleet.setRoot(*root, &why)) return say(QString::fromStdString(why));
    say({});
    m_seen.clear();
    refresh();
    show();
    ask();
}

void TrustPanel::switchToNewKey()
{
    std::string why;
    if (KnownFleet::shared().switchToNewKey(KeyRing::shared(), &why)) emit keySwitched();
    else if (!why.empty()) say(QString::fromStdString(why));
}

} // namespace updraft::fleet_ui

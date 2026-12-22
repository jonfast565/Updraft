#include "updraft/fleet_ui/SecondSignature.h"
#include "updraft/fleet_ui/JobsView.h"
#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/publish/SigningKey.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/qt_convert/QtTime.h"

#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using fleet::CommandAction;
using fleet::CommandReview;
using ui_style::Tone;

// ---- words ----------------------------------------------------------------------------------------------------------

QString SignerText::of(const QJsonObject &result, const fleet::CommandKeys &keys)
{
    fleet::SignedBy by{true, {}};
    for (const QJsonValue &v : result.value(u"signers").toArray()) {
        const std::string fp = v.toString().toStdString();
        if (fleet::KeyFingerprint::valid(fp)) by.signers.push_back(keys.signer(fp));
    }
    return by.signers.empty() ? QString() : QString::fromStdString(by.describe());
}

QString SignerText::refusal(const QString &code)
{
    static const QHash<QString, QString> words{
        {"unknown-key", "signed by a key the machine does not list"}, {"bad-signature", "a signature is not genuine"},
        {"key-not-allowed", "that key may not sign this action"}, {"cosign-missing", "second signature missing"}, {"serial-ahead", "serial too far ahead"},
        {"clear-text", "takes only encrypted scripts"}, {"sealed-off", "encrypted scripts are off there"}, {"sealed-key", "the machine can't open it"}};
    return words.value(code, code);
}

QString SignerText::describe(const fleet::Command &c)
{
    QStringList names;
    if (c.action == CommandAction::Packages) for (const auto &p : c.packages.packages) names << QString::fromStdString(p.name);
    if (c.action == CommandAction::Vm) for (const auto &v : c.vms.vms) names << QString::fromStdString(fleet::Vms::opName(v.op) + " " + v.name);
    if (c.action == CommandAction::Collect) for (const auto &n : c.collect.names) names << QString::fromStdString(n);
    if (c.action == CommandAction::Macro) names << QString::fromStdString(c.macro.name);
    if (c.action == CommandAction::Job) names << QString::fromStdString(fleet::JobControl::opName(c.job.op) + " " + c.job.command);
    QStringList hosts;
    for (const auto &p : c.netboot.profiles) hosts << QString::fromStdString(p.hostname);
    return RolloutsPage::describe({{"action", QString::fromStdString(fleet::CommandCodec::actionName(c.action))}, {"product", QString::fromStdString(c.product)},
                                   {"version", QString::fromStdString(c.version)}, {"file", QString::fromStdString(c.fetch.name)},
                                   {"hosts", hosts.join(QStringLiteral(", "))}, {"subject", names.join(QStringLiteral(", "))}});
}

QString SignerText::note(const fleet::CommandKeys &keys)
{
    if (keys.empty()) return QStringLiteral("No keys file: the console cannot say who signed a command, and cannot approve one as the second person.");
    QStringList people, both;
    for (const fleet::CommandKey &k : keys.keys()) people << QString::fromStdString(k.signerName());
    for (const CommandAction a : keys.cosigned()) both << QString::fromStdString(fleet::CommandCodec::actionName(a));
    const QString text = QStringLiteral("%1 key(s): %2.").arg(people.size()).arg(people.join(QStringLiteral(", ")));
    return both.isEmpty() ? text : text + QStringLiteral(" Two signatures needed for: %1.").arg(both.join(QStringLiteral(", ")));
}

// ---- the keys file --------------------------------------------------------------------------------------------------

KeysFileEdit::KeysFileEdit(QWidget *parent) : QWidget(parent), m_file(new QLineEdit), m_status(new QLabel)
{
    m_file->setPlaceholderText(QStringLiteral("JSON file with command_keys and require_cosign, as in the agents' config"));
    m_file->setAccessibleName(QStringLiteral("Operators' keys file"));
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setAccessibleName(QStringLiteral("What the keys file holds"));
    auto *browse = new QPushButton(QStringLiteral("Choose…"));
    browse->setAccessibleName(QStringLiteral("Choose the operators' keys file"));
    auto *row = new QHBoxLayout;
    row->addWidget(m_file, 1);
    row->addWidget(browse);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(row);
    l->addWidget(m_status);
    connect(m_file, &QLineEdit::editingFinished, this, &KeysFileEdit::load);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Operators' keys"), {}, QStringLiteral("Keys (*.json)"));
        if (!f.isEmpty()) setFile(f);
    });
    m_status->setText(SignerText::note(m_keys));
}

void KeysFileEdit::setFile(const QString &file)
{
    m_file->setText(file);
    load();
}

void KeysFileEdit::load()
{
    const QString file = m_file->text().trimmed();
    std::string why;
    auto keys = file.isEmpty() ? fleet::CommandKeys{} : fleet::CommandKeys::load(file.toStdString(), &why);
    m_keys = keys.value_or(fleet::CommandKeys{});
    m_status->setText(keys ? SignerText::note(m_keys) : QStringLiteral("Not used: %1.").arg(QString::fromStdString(why)));
    emit changed(file);
}

// ---- the list -------------------------------------------------------------------------------------------------------

namespace { enum Col { Action, Target, First, Until, ColCount }; }

PendingPanel::PendingPanel(QWidget *parent)
    : QFrame(parent), m_title(new QLabel), m_note(new QLabel), m_table(new QTableWidget(0, ColCount)), m_review(new QPushButton(QStringLiteral("Review…")))
{
    setObjectName(QStringLiteral("card"));
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_title->setAccessibleName(QStringLiteral("Commands waiting for a second signature"));
    m_note->setProperty("muted", true);
    m_note->setWordWrap(true);
    m_note->setTextFormat(Qt::PlainText);
    m_note->setAccessibleName(QStringLiteral("About the waiting commands"));
    m_table->setHorizontalHeaderLabels({"Action", "Targets", "Signed first by", "Valid until"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(Target, QHeaderView::Stretch);
    m_table->setMaximumHeight(140);
    m_table->setAccessibleName(QStringLiteral("Waiting for a second signature"));
    m_review->setAccessibleName(QStringLiteral("Review the selected command"));
    auto *head = new QHBoxLayout;
    head->addWidget(m_title, 1);
    head->addWidget(m_review);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(12, 10, 12, 10);
    l->addLayout(head);
    l->addWidget(m_table);
    l->addWidget(m_note);
    const auto update = [this] { m_review->setEnabled(!selected().isEmpty()); };
    connect(m_table, &QTableWidget::itemSelectionChanged, this, update);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this] { m_review->click(); });
    connect(m_review, &QPushButton::clicked, this, [this] { if (!selected().isEmpty()) emit reviewRequested(selected()); });
    update();
    hide();
}

QString PendingPanel::selected() const
{
    const auto sel = m_table->selectedItems();
    return sel.isEmpty() ? QString() : m_table->item(sel.first()->row(), Action)->data(Qt::UserRole).toString();
}

void PendingPanel::setWaiting(const std::vector<CommandReview> &waiting, int unreadable, bool haveKeys)
{
    const QString keep = selected();
    m_table->setRowCount(0);
    for (const CommandReview &r : waiting) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_table->setItem(row, col, it); return it; };
        const QString id = QString::fromStdString(r.command().id);
        set(Action, SignerText::describe(r.command()))->setData(Qt::UserRole, id);
        set(Target, QString::fromStdString(CommandReview::targetsText(r.command())));
        set(First, QString::fromStdString(r.firstText()))->setData(Qt::UserRole, r.first() != CommandReview::First::Verified);
        set(Until, QLocale().toString(QtTime::fromStd(r.command().expires).toLocalTime(), QLocale::ShortFormat));
        if (id == keep) m_table->selectRow(row);
    }
    if (selected().isEmpty() && !waiting.empty()) m_table->selectRow(0);
    colourRows();
    m_title->setText(QStringLiteral("Waiting for a second signature (%1)").arg(waiting.size() + std::size_t(unreadable)));
    QStringList notes{QStringLiteral("No machine gets these until another person has signed them.")};
    if (!haveKeys) notes << QStringLiteral("Choose the operators' keys file in Settings to check who signed first.");
    if (unreadable > 0) notes << QStringLiteral("%1 more cannot be read by this version.").arg(unreadable);
    m_note->setText(notes.join(QLatin1Char(' ')));
    setVisible(!waiting.empty() || unreadable > 0);
    m_review->setEnabled(!selected().isEmpty());
}

// A first signature that could not be checked stands out.
void PendingPanel::colourRows()
{
    for (int r = 0; r < m_table->rowCount(); ++r)
        if (auto *it = m_table->item(r, First); it->data(Qt::UserRole).toBool()) it->setForeground(ui_style::toneColor(Tone::Danger, palette()));
}

void PendingPanel::changeEvent(QEvent *e)
{
    QFrame::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) colourRows();
}

// ---- the decision ---------------------------------------------------------------------------------------------------

ReviewDialog::ReviewDialog(const CommandReview &review, const std::vector<std::string> &older, const QString &keyFile, QWidget *parent)
    : QDialog(parent), m_review(review), m_first(new QLabel), m_problem(new QLabel), m_firstFrame(new QFrame), m_facts(new QTableWidget(0, 2)), m_texts(new QTabWidget),
      m_key(new QLineEdit(keyFile)), m_approve(new QPushButton(QStringLiteral("Approve and sign"))), m_decline(new QPushButton(QStringLiteral("Decline")))
{
    setWindowTitle(QStringLiteral("Review before signing"));
    auto *what = new QLabel(SignerText::describe(review.command()));
    QFont f = what->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.2);
    what->setFont(f);
    what->setTextFormat(Qt::PlainText);
    what->setWordWrap(true);
    const QString problem = QString::fromStdString(review.problem(base::Time::now()));
    m_first->setTextFormat(Qt::PlainText);
    m_first->setWordWrap(true);
    m_first->setAccessibleName(QStringLiteral("Who signed first"));
    m_first->setText(problem.isEmpty() ? QStringLiteral("Signed first by %1. The signature is genuine.").arg(QString::fromStdString(review.firstText()))
                                       : QStringLiteral("Signed first by %1. %2").arg(QString::fromStdString(review.firstText()), problem));
    auto *fl = new QHBoxLayout(m_firstFrame);
    fl->setContentsMargins(12, 8, 12, 8);
    fl->addWidget(m_first);
    m_firstFrame->setObjectName(QStringLiteral("callout"));
    ui_style::Callout::apply(m_firstFrame, problem.isEmpty() ? Tone::Success : Tone::Danger);
    fillFacts();
    fillTexts();
    m_key->setPlaceholderText(QStringLiteral("Your signing key file (base64 Ed25519 secret key)"));
    m_key->setAccessibleName(QStringLiteral("Your signing key file"));
    auto *browse = new QPushButton(QStringLiteral("Choose…"));
    browse->setAccessibleName(QStringLiteral("Choose your signing key file"));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Signing key"));
        if (!file.isEmpty()) m_key->setText(file);
    });
    m_problem->setWordWrap(true);
    m_problem->setTextFormat(Qt::PlainText);
    m_problem->setAccessibleName(QStringLiteral("Why it was not signed"));
    m_problem->hide();
    auto *note = new QLabel(QStringLiteral("You sign the same bytes the first person signed."));
    if (!older.empty())
        note->setText(note->text() + QStringLiteral(" Approve the oldest first: some of the same machines refuse the %1 older command(s) once this one has run.").arg(older.size()));
    note->setWordWrap(true);
    note->setProperty("muted", true);
    note->setAccessibleName(QStringLiteral("About this review"));
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_key, 1);
    keyRow->addWidget(browse);
    auto *cancel = new QPushButton(QStringLiteral("Not now"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_decline);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(m_approve);
    m_approve->setProperty("primary", true);
    cancel->setDefault(true);   // Return never signs by accident
    m_approve->setAutoDefault(false);
    m_decline->setAutoDefault(false);
    browse->setAutoDefault(false);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_decline, &QPushButton::clicked, this, [this] { m_decision = Decision::Decline; accept(); });
    connect(m_approve, &QPushButton::clicked, this, &ReviewDialog::approve);
    const auto update = [this, problem] { m_approve->setEnabled(problem.isEmpty() && !ReviewDialog::keyFile().isEmpty()); };
    connect(m_key, &QLineEdit::textChanged, this, update);
    update();
    auto *l = new QVBoxLayout(this);
    l->addWidget(what);
    l->addWidget(m_firstFrame);
    l->addWidget(m_facts, 2);
    l->addWidget(m_texts, 3);
    l->addWidget(note);
    l->addLayout(keyRow);
    l->addWidget(m_problem);
    l->addLayout(buttons);
    setStyleSheet(ui_style::styleSheet(palette()));
    resize(720, m_texts->count() > 0 ? 720 : 520);
}

void ReviewDialog::fillFacts()
{
    m_facts->setHorizontalHeaderLabels({"Field", "Value"});
    m_facts->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_facts->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_facts->verticalHeader()->hide();
    m_facts->setShowGrid(false);
    m_facts->setWordWrap(true);
    m_facts->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_facts->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_facts->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_facts->setAccessibleName(QStringLiteral("What the command says"));
    for (const CommandReview::Fact &fact : m_review.facts()) {
        const int row = m_facts->rowCount();
        m_facts->insertRow(row);
        m_facts->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(fact.name)));
        m_facts->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(fact.value)));
    }
}

void ReviewDialog::fillTexts()
{
    m_texts->setAccessibleName(QStringLiteral("The command's texts in full"));
    for (const CommandReview::Fact &text : m_review.texts()) {
        const bool script = text.name == "script.body";
        auto *pane = new ScriptPane;
        const QString name = script ? QStringLiteral("Script") : QString::fromStdString(text.name);
        pane->setAccessibleName(name);
        pane->setScript(script ? QString::fromStdString(m_review.command().script.interpreter) : QString(), QString::fromStdString(text.value));
        m_texts->addTab(pane, name);
    }
    m_texts->setVisible(m_texts->count() > 0);
}

void ReviewDialog::approve()
{
    const auto key = publish::SigningKey::load(keyFile().toStdString());
    const CommandReview::Approval a = key.ok() ? m_review.approve(key.key, base::Time::now()) : CommandReview::Approval{{}, key.error};
    m_problem->setText(QString::fromStdString(a.error));
    m_problem->setStyleSheet(QStringLiteral("color: %1;").arg(ui_style::toneColor(Tone::Danger, palette()).name()));
    m_problem->setVisible(!a.error.empty());
    if (a.body.empty()) return;
    m_approval = QByteArray::fromStdString(a.body);
    m_decision = Decision::Approve;
    accept();
}

// ---- the server -----------------------------------------------------------------------------------------------------

PendingWatcher::PendingWatcher(QtFleetClient *client, PendingPanel *panel, QObject *parent) : QObject(parent), m_client(client), m_panel(panel)
{
    connect(client, &QtFleetClient::commandsChanged, this, &PendingWatcher::refresh);
    connect(panel, &PendingPanel::reviewRequested, this, &PendingWatcher::review);
    m_prompt = [this](const CommandReview &r, const std::vector<std::string> &older, const QString &keyFile) {
        ReviewDialog dlg(r, older, keyFile, m_panel->window());
        dlg.exec();
        return Outcome{dlg.decision(), dlg.approval(), dlg.keyFile()};
    };
}

void PendingWatcher::setKeys(const fleet::CommandKeys &keys)
{
    m_keys = keys;
    show();
}

void PendingWatcher::refresh()
{
    m_client->poll(QStringLiteral("/admin/pending"), [this](int status, const QJsonObject &body) {
        if (status != 200 && status != 404) return;   // 404: a server from before second signatures, where nothing waits
        m_answer = status == 200 ? QtJson::fromQt(body) : base::Json();
        show();
    });
}

void PendingWatcher::show()
{
    int unreadable = 0;
    m_waiting = CommandReview::openAll(m_answer, m_keys, &unreadable);
    m_panel->setWaiting(m_waiting, unreadable, !m_keys.empty());
}

qint64 PendingWatcher::highestSerial() const
{
    qint64 best = 0;
    for (const CommandReview &r : m_waiting) best = std::max<qint64>(best, r.command().serial);
    return best;
}

void PendingWatcher::review(const QString &id)
{
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(), [&](const CommandReview &r) { return r.command().id == id.toStdString(); });
    if (it == m_waiting.end()) return;
    const CommandReview chosen = *it;   // a poll during the dialog replaces the list, not what is being signed
    const Outcome o = m_prompt(chosen, chosen.overtakes(m_waiting), m_keyFile);
    if (o.decision == ReviewDialog::Decision::None) return;
    if (!o.keyFile.isEmpty()) m_keyFile = o.keyFile;
    const bool approve = o.decision == ReviewDialog::Decision::Approve;
    post(QStringLiteral("/admin/pending/%1/%2").arg(id, approve ? QStringLiteral("cosign") : QStringLiteral("decline")), approve ? o.approval : QByteArray("{}"),
         approve ? QStringLiteral("Signed by two people. Machines pick it up at their next report.") : QStringLiteral("Declined. No machine will run it."));
}

void PendingWatcher::post(const QString &path, const QByteArray &body, const QString &done)
{
    m_client->request("POST", path, body, [this, done](int status, const QJsonObject &answer) {
        m_client->refresh();
        if (status == 200) { emit notice(done, Tone::Success); return; }
        const QString why = answer.value(u"message").toString();
        emit notice(status == 0 ? QStringLiteral("Can't reach the fleet server.") : QStringLiteral("The server refused it: %1").arg(why), Tone::Danger);
    });
}

} // namespace updraft::fleet_ui

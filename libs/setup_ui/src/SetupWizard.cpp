#include "updraft/setup_ui/SetupWizard.h"
#include "updraft/base/Progress.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QRadioButton>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QLineEdit>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include "updraft/io/QtHttpClient.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"
#include <QAbstractButton>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QToolButton>
#include <QUrl>
#include <QEvent>
#include <QFontDatabase>
#include <QVBoxLayout>
#include <QWizardPage>
#include <memory>

namespace updraft::setup_ui {

using setup::ActivationClient;
using setup::ActivationOutcome;

bool installTranslations(const QString &language)
{
#ifdef UPDRAFT_HAVE_TRANSLATIONS
    static std::unique_ptr<QTranslator> current;
    if (current) { QCoreApplication::removeTranslator(current.get()); current.reset(); }
    QString lang = (language.isEmpty() ? QLocale::system().name() : language).toLower().replace(u'-', u'_');
    for (;;) {
        auto t = std::make_unique<QTranslator>();
        if (t->load(QStringLiteral(":/updraft/i18n/setup_ui_%1.qm").arg(lang))) {
            QCoreApplication::installTranslator(t.get());
            current = std::move(t);
            return true;
        }
        const int cut = lang.lastIndexOf(u'_');
        if (cut < 0) return false;
        lang.truncate(cut);
    }
#else
    Q_UNUSED(language);
    return false;
#endif
}

using namespace updraft::setup;
using namespace updraft::uds;

namespace {

// The session speaks UTF-8 std strings; the widgets want QString.
class Str {
public:
    static QString q(const std::string &v) { return QString::fromStdString(v); }
    static QString text(const SetupSession &s, const std::string &scriptText) { return q(s.text(scriptText)); }
    static QString text(const SetupSession &s, const QString &scriptText) { return q(s.text(scriptText.toStdString())); }
};

using ui_style::Glyph;

// Art for the left side of the first and last pages (ModernStyle shows it there).
// The publisher's branding from the script (WizardIcon / WizardImage / WizardColor), each falling back to neutral art.
QColor accentOf(const SetupSession &s)
{
    const QColor c(QString::fromStdString(s.program().wizardColor));
    return c.isValid() ? c : QColor();
}
QPixmap payloadImage(const SetupSession &s, const QString &rel)
{
    const QString path = Str::q(s.payloadFile(rel.toStdString()));
    return path.isEmpty() ? QPixmap() : QPixmap(path);
}

// Art for the left side of the first and last pages (ModernStyle shows it there): the publisher's WizardImage, or a
// neutral gradient (in their WizardColor when given). `tone` 1/2 marks success / failure on the finish page.
QPixmap watermark(const SetupSession &s, int tone)
{
    const QSize size(184, 460);
    const QPixmap custom = payloadImage(s, QString::fromStdString(s.program().wizardImage));
    if (!custom.isNull()) return ui_style::coverImage(custom, size, tone, 2.0);
    return ui_style::wizardWatermark(size, tone, 2.0, accentOf(s));
}

QLabel *mutedLabel(const QString &text = {})
{
    auto *l = new QLabel(text);
    l->setProperty("muted", true);
    l->setWordWrap(true);
    return l;
}

// One activity-log line in a log view: failures and rollbacks in the danger colour, warnings in the warning colour.
void appendLogLine(QPlainTextEdit *view, const QString &line)
{
    using ui_style::Tone;
    const QString body = line.mid(line.indexOf(u' ') + 1);   // after the timestamp
    Tone t = Tone::None;
    if (body.startsWith(u"Error") || body.startsWith(u"Rolled back") || body.startsWith(u"Could not be undone") || body.startsWith(u"Rollback warning")) t = Tone::Danger;
    else if (body.startsWith(u"Warning") || body.startsWith(u"Cancelled")) t = Tone::Warning;
    else if (body.startsWith(u"Installation completed") || body.startsWith(u"Removal completed")) t = Tone::Success;
    if (t == Tone::None) { view->appendPlainText(line); return; }
    view->appendHtml(QStringLiteral("<span style=\"color:%1\">%2</span>").arg(ui_style::toneColor(t, view->palette()).name(), line.toHtmlEscaped()));
}

QString humanBytes(qint64 b)
{
    return b < 0 ? QStringLiteral("unknown") : QtText::bytesIec(double(b));
}

class WelcomePage : public QWizardPage {
public:
    WelcomePage(SetupSession &s, bool uninstall, int mode) : m_s(s), m_uninstall(uninstall)
    {
        const bool modify = mode == SetupWizard::Modify, repair = mode == SetupWizard::Repair;
        setTitle(uninstall ? QObject::tr("Uninstall %1").arg(Str::q(s.program().name))
                 : modify  ? QObject::tr("Change %1").arg(Str::q(s.program().name))
                 : repair  ? QObject::tr("Repair %1").arg(Str::q(s.program().name))
                           : QObject::tr("Welcome to %1 setup").arg(Str::q(s.program().name)));
        auto *l = new QVBoxLayout(this);
        setPixmap(QWizard::WatermarkPixmap, watermark(s, 0));
        auto *t = new QLabel(uninstall ? QObject::tr("This removes %1 from your computer.").arg(Str::q(s.program().name))
                             : modify  ? QObject::tr("Add or remove components of %1 %2, installed in %3.").arg(Str::q(s.program().name), Str::q(s.program().version), QDir::toNativeSeparators(Str::q(s.installDir())))
                             : repair  ? QObject::tr("This installs %1 %2 again in %3, with the components and settings it was installed with, to replace missing or damaged files.")
                                             .arg(Str::q(s.program().name), Str::q(s.program().version), QDir::toNativeSeparators(Str::q(s.installDir())))
                                       : QObject::tr("This wizard installs %1 %2.").arg(Str::q(s.program().name), Str::q(s.program().version)));
        t->setWordWrap(true);
        l->setSpacing(10);
        l->addWidget(t);
        l->addWidget(mutedLabel(uninstall ? QObject::tr("Close %1 if it is running, then click Next to continue.").arg(Str::q(s.program().name))
                                          : QObject::tr("It is recommended that you close other programs before continuing. Click Next to continue.")));
        // `Requires`: what this computer lacks, before the user answers anything
        m_requirements = new QLabel;
        m_requirements->setObjectName(QStringLiteral("requirements"));
        m_requirements->setWordWrap(true);
        m_requirements->setTextFormat(Qt::RichText);
        m_requirements->hide();
        l->addWidget(m_requirements);
        l->addStretch(1);
    }

    void initializePage() override
    {
        if (m_uninstall || m_s.program().requirements.empty()) return;
        m_blocked = false;
        const QString danger = ui_style::css(ui_style::toneColor(ui_style::Tone::Danger, palette()));
        QStringList missing, installs;
        for (const RequirementStatus &st : m_s.requirements()) {
            if (st.met) continue;
            if (st.willInstall) installs << QString::fromStdString(st.what).toHtmlEscaped();
            else { missing << QString::fromStdString(st.message).toHtmlEscaped(); m_blocked = true; }
        }
        QString html;
        if (!missing.isEmpty())
            html += QStringLiteral("<p style=\"color:%1\"><b>%2</b></p><ul style=\"color:%1\"><li>%3</li></ul>")
                        .arg(danger, QObject::tr("This computer does not meet the requirements:").toHtmlEscaped(), missing.join(QStringLiteral("</li><li>")));
        if (!installs.isEmpty())
            html += QStringLiteral("<p>%1</p>").arg(QObject::tr("Setup will also install: %1.").arg(installs.join(QStringLiteral(", "))).toHtmlEscaped());
        m_requirements->setText(html);
        m_requirements->setVisible(!html.isEmpty());
        emit completeChanged();
    }
    bool isComplete() const override { return !m_blocked && QWizardPage::isComplete(); }

private:
    SetupSession &m_s;
    bool m_uninstall;
    bool m_blocked = false;
    QLabel *m_requirements = nullptr;
};

class LicensePage : public QWizardPage {
public:
    explicit LicensePage(SetupSession &s)
    {
        setTitle(QObject::tr("License agreement"));
        setSubTitle(QObject::tr("Please review the license terms before installing %1.").arg(Str::q(s.program().name)));
        auto *l = new QVBoxLayout(this);
        auto *text = new QPlainTextEdit(Str::q(s.licenseText()));
        text->setObjectName(QStringLiteral("log"));
        text->setReadOnly(true);
        l->addWidget(text);
        auto *accept = new QCheckBox(QObject::tr("I accept the terms of the license"));
        l->addWidget(accept);
        registerField(QStringLiteral("licenseAccepted*"), accept);
    }
};

// A script field in the Qt types the page builds its widgets from.
struct UiField {
    explicit UiField(const FieldIR &f)
        : ir(&f), kind(QString::fromStdString(f.kind)), var(QString::fromStdString(f.var)), label(QString::fromStdString(f.label)),
          def(QString::fromStdString(f.def)), showIf(QString::fromStdString(f.showIf))
    {
        for (const std::string &o : f.options) options << QString::fromStdString(o);
    }
    const FieldIR *ir;
    QString kind, var, label, def, showIf;
    QStringList options;
};

// A `Page custom` from the script: one row per Field. Answers go to the session when the user presses Next.
class ScriptPage : public QWizardPage {
public:
    ScriptPage(SetupSession &s, const PageIR &page) : m_s(s), m_page(page)
    {
        setTitle(Str::text(s, QString::fromStdString(page.title)));
        for (const FieldIR &f : m_page.fields) m_fields.emplace_back(f);
        auto *form = new QFormLayout(this);
        m_form = form;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);   // macOS keeps fields at their hint width otherwise
        for (const UiField &f : m_fields) {
            Row r;
            r.f = &f;
            if (f.kind == u"check") {
                r.check = new QCheckBox(Str::text(s, f.label));
                r.check->setObjectName("field:" + f.var);
                r.check->setChecked(validateDefault(f) == u"1");
                form->addRow(r.check);
            } else if (f.kind == u"combo") {
                r.combo = new QComboBox;
                r.combo->setObjectName("field:" + f.var);
                r.combo->addItems(f.options);
                r.combo->setCurrentText(f.def);
                form->addRow(Str::text(s, f.label), r.combo);
            } else if (f.kind == u"radio") {
                auto *box = new QVBoxLayout;
                r.group = new QButtonGroup(this);
                for (const QString &o : f.options) {
                    auto *b = new QRadioButton(o);
                    b->setObjectName("field:" + f.var + ":" + o);
                    b->setChecked(o == f.def);
                    r.group->addButton(b);
                    box->addWidget(b);
                }
                form->addRow(Str::text(s, f.label), box);
            } else {
                r.edit = new QLineEdit(f.def);   // a default with $VARS is shown expanded in initializePage()
                r.edit->setObjectName("field:" + f.var);
                const int index = int(m_rows.size());
                QObject::connect(r.edit, &QLineEdit::textEdited, this, [this, index] { m_rows[index].edited = true; });
                if (f.kind == u"dir") {
                    auto *row = new QHBoxLayout;
                    auto *browse = new QPushButton(ui_style::icon(Glyph::Folder), QObject::tr("Browse..."));
                    row->addWidget(r.edit);
                    row->addWidget(browse);
                    QObject::connect(browse, &QPushButton::clicked, this, [e = r.edit, this, index] {
                        const QString d = QFileDialog::getExistingDirectory(this, QObject::tr("Choose folder"), e->text());
                        if (!d.isEmpty()) { e->setText(d); m_rows[index].edited = true; }
                    });
                    form->addRow(Str::text(s, f.label), row);
                } else {
                    form->addRow(Str::text(s, f.label), r.edit);
                }
            }
            r.formRow = form->rowCount() - 1;
            m_rows << r;
        }
        // `/if CHECK`: rows shown only while that checkbox is ticked
        for (const Row &r : m_rows)
            if (r.check) QObject::connect(r.check, &QCheckBox::toggled, this, [this] { updateVisibility(); });
        updateVisibility();
        m_error = new QLabel;
        m_error->setWordWrap(true);
        m_error->setStyleSheet(QStringLiteral("color: %1").arg(ui_style::css(ui_style::toneColor(ui_style::Tone::Danger, palette()))));
        form->addRow(m_error);
        if (s.activation().enabled() && QString::fromStdString(s.activation().page).compare(QString::fromStdString(page.id), Qt::CaseInsensitive) == 0) {
            // the license key is checked with the publisher's server when the user moves on
            m_activationStatus = mutedLabel();
            m_activationStatus->setObjectName(QStringLiteral("activation:status"));
            m_activationStatus->hide();
            m_retry = new QPushButton(ui_style::icon(Glyph::Refresh), QObject::tr("Retry"));
            m_retry->setObjectName(QStringLiteral("activation:retry"));
            m_retry->hide();
            QObject::connect(m_retry, &QPushButton::clicked, this, [this] { if (wizard()) wizard()->next(); });
            form->addRow(m_activationStatus);
            form->addRow(m_retry);
            m_http = std::make_unique<io::QtHttpClient>(&m_nam);
            m_client = std::make_unique<ActivationClient>(*m_http);
        }
    }

    bool isComplete() const override { return !m_checking && QWizardPage::isComplete(); }

    // Show defaults like "$INSTDIR/data" as the real path, using the folder chosen so far. Refreshed each time the
    // page is shown (the folder may have changed), but never over what the user typed or picked.
    void initializePage() override
    {
        for (Row &r : m_rows)
            if (r.edit && !r.edited && r.f->def.contains(u'$')) r.edit->setText(Str::q(m_s.expand(r.f->def.toStdString())));
    }

    bool validatePage() override
    {
        QMap<QString, QString> answers;
        for (const Row &r : m_rows) {
            if (!applies(r)) { answers.insert(r.f->var, r.f->def); continue; }   // not shown: the script's default
            QString raw;
            if (r.check) raw = r.check->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
            else if (r.combo) raw = r.combo->currentText();
            else if (r.group) { for (auto *b : r.group->buttons()) if (b->isChecked()) raw = b->text(); }
            else if (!r.edited && r.f->def.contains(u'$')) raw = r.f->def;   // untouched default: the script's own text, expanded at install time
            else raw = r.edit->text().trimmed();
            std::string norm, why;
            if (!validateField(*r.f->ir, raw.toStdString(), &norm, &why)) {
                m_error->setText(QStringLiteral("%1 %2").arg(Str::text(m_s, r.f->label), QString::fromStdString(why)));
                return false;
            }
            answers.insert(r.f->var, QString::fromStdString(norm));
        }
        for (auto it = answers.cbegin(); it != answers.cend(); ++it) m_s.setAnswer(it.key().toStdString(), it.value().toStdString());
        std::string why;
        if (!m_s.checkPage(m_page, &why)) { m_error->setText(Str::q(why)); return false; }
        m_error->clear();
        if (m_client && m_s.activationPending()) { startActivation(); return false; }   // moves on by itself once approved
        return true;
    }

private:
    void startActivation()
    {
        m_checking = true;
        emit completeChanged();
        m_retry->hide();
        m_activationStatus->setText(QObject::tr("Checking your license…"));
        m_activationStatus->show();
        auto *w = qobject_cast<SetupWizard *>(wizard());
        const QString masked = Str::q(ActivationClient::maskKey(m_s.activationKey()));
        if (w) emit w->detailLine(QStringLiteral("Activation: checking license %1 with %2").arg(masked, QUrl(QString::fromStdString(m_s.activation().url)).host()));
        if (w) w->button(QWizard::BackButton)->setEnabled(false);   // the answer belongs to this page
        m_client->start(m_s.activationRequest(), [this, w](const ActivationOutcome &o) {
            m_checking = false;
            emit completeChanged();
            if (w) w->button(QWizard::BackButton)->setEnabled(true);
            std::string stdWhy;
            const bool go = m_s.acceptActivation(o, &stdWhy);
            const QString why = Str::q(stdWhy);
            if (w) emit w->detailLine(go ? (o.status == ActivationOutcome::Approved ? QStringLiteral("Activation: approved")
                                                                                    : QStringLiteral("Activation: server unreachable; continuing without activation"))
                                         : QStringLiteral("Activation: %1").arg(why));
            if (go) {
                m_activationStatus->setText(o.status == ActivationOutcome::Approved
                                                ? (o.message.empty() ? QObject::tr("License activated.") : QString::fromStdString(o.message))
                                                : QObject::tr("The activation server could not be reached; setup continues without activation."));
                if (wizard() && wizard()->currentPage() == this) wizard()->next();
                return;
            }
            m_activationStatus->hide();
            m_error->setText(why);
            m_retry->setVisible(o.status == ActivationOutcome::Unreachable);   // a rejected key needs a different key, not a retry
        });
    }

public:

private:
    struct Row {
        const UiField *f = nullptr;
        QLineEdit *edit = nullptr;
        QCheckBox *check = nullptr;
        QComboBox *combo = nullptr;
        QButtonGroup *group = nullptr;
        bool edited = false;   // the user typed in it or picked a folder
        int formRow = -1;
    };
    bool applies(const Row &r) const
    {
        if (r.f->showIf.isEmpty()) return true;
        for (const Row &c : m_rows)
            if (c.check && c.f->var == r.f->showIf) return c.check->isChecked() && applies(c);
        return true;
    }
    void updateVisibility()
    {
        for (const Row &r : m_rows)
            if (r.formRow >= 0) m_form->setRowVisible(r.formRow, applies(r));
    }
    static QString validateDefault(const UiField &f)
    {
        std::string n;
        return validateField(*f.ir, f.ir->def, &n, nullptr) ? QString::fromStdString(n) : QStringLiteral("0");
    }
    SetupSession &m_s;
    const PageIR m_page;
    std::vector<UiField> m_fields;   // built once, before the rows point into it
    QList<Row> m_rows;
    QFormLayout *m_form = nullptr;
    QLabel *m_error;
    // the answer arrives on this thread; m_client goes first and abandons a request still running
    QNetworkAccessManager m_nam;
    std::unique_ptr<io::HttpClient> m_http;
    std::unique_ptr<ActivationClient> m_client;
    QLabel *m_activationStatus = nullptr;
    QPushButton *m_retry = nullptr;
    bool m_checking = false;
};

class DirectoryPage : public QWizardPage {
public:
    explicit DirectoryPage(SetupSession &s) : m_s(s)
    {
        setTitle(QObject::tr("Installation folder"));
        setSubTitle(QObject::tr("Choose the folder to install %1 in.").arg(Str::q(s.program().name)));
        auto *l = new QVBoxLayout(this);
        l->setSpacing(10);
        auto *row = new QHBoxLayout;
        m_edit = new QLineEdit;
        auto *browse = new QPushButton(ui_style::icon(Glyph::Folder), QObject::tr("Browse..."));
        row->addWidget(m_edit);
        row->addWidget(browse);
        l->addLayout(row);
        m_free = mutedLabel();
        l->addWidget(m_free);
        l->addStretch(1);
        registerField(QStringLiteral("installDir*"), m_edit);
        QObject::connect(browse, &QPushButton::clicked, this, [this] {
            const QString d = QFileDialog::getExistingDirectory(this, QObject::tr("Choose folder"), m_edit->text());
            if (!d.isEmpty()) m_edit->setText(d);
        });
        QObject::connect(m_edit, &QLineEdit::textChanged, this, [this] { refresh(); });
    }
    void initializePage() override { m_edit->setText(Str::q(m_s.installDir())); refresh(); }
    bool validatePage() override { m_s.setInstallDir(m_edit->text().trimmed().toStdString()); return !m_edit->text().trimmed().isEmpty(); }

private:
    void refresh()
    {
        const qint64 need = m_s.listing().payloadBytes, free = base::Fs::freeBytes(m_edit->text().toStdString());
        m_free->setText(QObject::tr("Required: %1 — free: %2").arg(humanBytes(need), humanBytes(free)));
        // not enough room: say so in the danger colour (the muted style otherwise)
        m_free->setStyleSheet(free >= 0 && free < need ? QStringLiteral("color: %1").arg(ui_style::css(ui_style::toneColor(ui_style::Tone::Danger, palette()))) : QString());
    }
    SetupSession &m_s;
    QLineEdit *m_edit;
    QLabel *m_free;
};

class ComponentsPage : public QWizardPage {
public:
    ComponentsPage(SetupSession &s, bool modify) : m_s(s)
    {
        setTitle(QObject::tr("Choose components"));
        setSubTitle(modify ? QObject::tr("Check what %1 should have; unchecked components are removed.").arg(Str::q(s.program().name))
                           : QObject::tr("Choose which parts of %1 to install.").arg(Str::q(s.program().name)));
        const QStringList installed = updraft::QtText::fromStd(s.installedSections());
        auto *l = new QVBoxLayout(this);
        l->setSpacing(10);
        // real check boxes: they draw in every style and theme (an item view's check marks do not with our style sheet)
        for (const SectionIR &sec : s.program().sections) {
            const QString key = QString::fromStdString(sec.id.empty() ? sec.name : sec.id);
            auto *box = new QCheckBox(Str::text(s, QString::fromStdString(sec.name)));
            box->setObjectName(QStringLiteral("section-") + key);
            box->setProperty("section", key);
            const bool on = modify ? (sec.required || installed.contains(key, Qt::CaseInsensitive)) : (sec.required || !sec.optional);
            box->setChecked(on);
            if (sec.required) {
                box->setEnabled(false);
                box->setToolTip(QObject::tr("Always installed"));
            } else if (modify && on) {
                box->setToolTip(QObject::tr("Installed"));
            }
            l->addWidget(box);
            m_boxes << box;
        }
        l->addStretch(1);
    }
    bool validatePage() override
    {
        QStringList ids;
        for (QCheckBox *b : std::as_const(m_boxes))
            if (b->isChecked()) ids << b->property("section").toString();
        m_s.setSections(updraft::QtText::toStd(ids));
        return true;
    }
private:
    SetupSession &m_s;
    QList<QCheckBox *> m_boxes;
};

// Overall bar (steps plus the bytes inside the current step), a bar for the current step when it copies files,
// what it is doing, and elapsed time / time left (ticking even while one long step runs).
class InstallPage : public QWizardPage {
public:
    InstallPage(SetupWizard *w, int mode, const QString &name) : m_w(w)
    {
        const bool uninstall = mode == SetupWizard::Uninstall;
        setTitle(uninstall ? QObject::tr("Removing") : mode == SetupWizard::Modify ? QObject::tr("Changing") : mode == SetupWizard::Repair ? QObject::tr("Repairing") : QObject::tr("Installing"));
        setSubTitle(uninstall ? QObject::tr("Please wait while %1 is removed.").arg(name)
                    : mode == SetupWizard::Modify ? QObject::tr("Please wait while %1 is changed.").arg(name)
                    : mode == SetupWizard::Repair ? QObject::tr("Please wait while %1 is repaired.").arg(name)
                                                  : QObject::tr("Please wait while %1 is installed.").arg(name));
        setCommitPage(true);
        auto *l = new QVBoxLayout(this);
        m_status = new QLabel;
        m_status->setObjectName("progress:status");
        m_bar = new QProgressBar;
        m_bar->setObjectName("progress:overall");
        m_bar->setRange(0, 1000);
        m_bar->setFormat(QStringLiteral("%p%"));
        m_time = new QLabel;
        m_time->setObjectName("progress:time");
        m_step = new QLabel;
        m_step->setObjectName("progress:step");
        m_stepBar = new QProgressBar;
        m_stepBar->setObjectName("progress:stepBar");
        m_stepBar->setRange(0, 1000);
        m_stepBar->setMaximumHeight(12);
        m_stepBar->setTextVisible(false);
        m_stepBar->hide();
        m_log = new QPlainTextEdit;
        m_log->setObjectName(QStringLiteral("log"));
        m_log->setReadOnly(true);
        m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_bar->setTextVisible(false);   // the percentage is in the time line
        m_stepBar->setMaximumHeight(4);
        m_time->setProperty("muted", true);
        m_step->setProperty("muted", true);
        QFont strong = m_status->font();
        strong.setWeight(QFont::DemiBold);
        m_status->setFont(strong);
        // status, bars and times on a card; the log below it
        auto *card = new QFrame;
        card->setObjectName(QStringLiteral("card"));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        cl->setSpacing(8);
        cl->addWidget(m_status);
        cl->addWidget(m_bar);
        cl->addWidget(m_time);
        cl->addSpacing(4);
        cl->addWidget(m_step);
        cl->addWidget(m_stepBar);
        l->setSpacing(10);
        l->addWidget(card);
        l->addWidget(m_log, 1);
        // log tools (created after the other widgets: tests find the page's first label and bars by name/order)
        auto *tools = new QHBoxLayout;
        tools->setSpacing(4);
        auto *copy = new QToolButton;
        copy->setObjectName(QStringLiteral("flat"));
        copy->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        copy->setIcon(ui_style::icon(Glyph::Details));
        copy->setText(QObject::tr("Copy log"));
        auto *save = new QToolButton;
        save->setObjectName(QStringLiteral("flat"));
        save->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        save->setIcon(ui_style::icon(Glyph::Update));
        save->setText(QObject::tr("Save log…"));
        tools->addWidget(copy);
        tools->addWidget(save);
        if (!w->logFile().isEmpty()) {
            auto *open = new QToolButton;
            open->setObjectName(QStringLiteral("flat"));
            open->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            open->setIcon(ui_style::icon(Glyph::Folder));
            open->setText(QObject::tr("Open log folder"));
            tools->addWidget(open);
            QObject::connect(open, &QToolButton::clicked, this, [w] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(w->logFile()).absolutePath())); });
        }
        tools->addStretch(1);
        l->addLayout(tools);
        QObject::connect(copy, &QToolButton::clicked, this, [w] { QGuiApplication::clipboard()->setText(w->logLines().join(u'\n')); });
        QObject::connect(save, &QToolButton::clicked, this, [w] { w->saveLogInteractive(); });
        m_tick.setInterval(1000);
        QObject::connect(&m_tick, &QTimer::timeout, this, [this] { m_time->setText(timeLine()); });
        // the activity log: every step, DetailPrint lines and the outcome, timestamped (the same lines as --log)
        QObject::connect(w, &SetupWizard::logLineAdded, this, [this](const QString &line) { appendLogLine(m_log, line); });
        QObject::connect(w, &SetupWizard::progressChanged, this, [this](int v, int max, const QString &t) {
            m_p.op(v, max, t.toStdString());
            m_stepBar->hide();
            refresh();
        });
        QObject::connect(w, &SetupWizard::stepProgressChanged, this, [this](qint64 done, qint64 total, const QString &item) {
            m_p.step(done, total, item.toStdString());
            m_stepBar->setValue(total > 0 ? int(1000.0 * double(done) / double(total)) : 0);
            m_stepBar->setVisible(total > 0);
            refresh();
        });
        QObject::connect(w, &SetupWizard::runFinished, this, [this](bool ok) {
            m_tick.stop();
            if (ok) { m_clock.update(1.0); m_bar->setValue(1000); }
            m_time->setText(timeLine());
            m_done = true;
            emit completeChanged();
            m_w->next();   // success or not: the Finish page says what happened (and shows the log's end on failure)
        });
    }
    void initializePage() override
    {
        m_done = false;
        m_p = {};
        m_clock.restart();
        m_bar->setValue(0);
        m_time->setText(timeLine());
        m_tick.start();
        m_w->startRun();
    }
    bool isComplete() const override { return m_done; }
private:
    void refresh()
    {
        m_bar->setValue(int(1000 * m_clock.update(m_p.fraction())));
        m_status->setText(QString::fromStdString(m_p.detail()));
        QString step = QObject::tr("Step %1 of %2").arg(m_p.index() + 1).arg(m_p.count());
        if (!m_p.item().empty()) step += QStringLiteral(" · ") + QString::fromStdString(m_p.item());
        if (m_stepBar->isVisible()) step += QStringLiteral(" · %1%").arg(m_stepBar->value() / 10);
        m_step->setText(step);
        m_time->setText(timeLine());
    }
    // the percentage is spelled out because some styles (macOS) draw no text on bars
    QString timeLine() const { return QStringLiteral("%1% · %2").arg(int(m_clock.fraction() * 100)).arg(QString::fromStdString(m_clock.timeText())); }
    SetupWizard *m_w;
    QProgressBar *m_bar, *m_stepBar;
    QLabel *m_status, *m_time, *m_step;
    QPlainTextEdit *m_log;
    QTimer m_tick;
    base::ProgressClock m_clock;
    uds::OpProgress m_p;
    bool m_done = false;
};

class FinishPage : public QWizardPage {
public:
    FinishPage(SetupWizard *w, const SetupSession &s) : m_w(w), m_s(s)
    {
        setTitle(QObject::tr("Finished"));
        auto *l = new QVBoxLayout(this);
        m_text = new QLabel;
        m_text->setWordWrap(true);
        l->addWidget(m_text);
        // on failure: the end of the activity log, and a way to keep it
        m_tail = new QPlainTextEdit;
        m_tail->setObjectName(QStringLiteral("log"));
        m_tail->setReadOnly(true);
        m_tail->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_tail->hide();
        m_save = new QToolButton;
        m_save->setObjectName(QStringLiteral("flat"));
        m_save->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_save->setIcon(ui_style::icon(Glyph::Update));
        m_save->setText(QObject::tr("Save log…"));
        m_save->hide();
        QObject::connect(m_save, &QToolButton::clicked, this, [w] { w->saveLogInteractive(); });
        // Windows only lets the user pick the default app: after `RegisterFileAssoc ... /default`, a way there
        m_defaultApps = new QPushButton(QObject::tr("Choose default app…"));
        m_defaultApps->setObjectName(QStringLiteral("defaultApps"));
        m_defaultApps->hide();
        QObject::connect(m_defaultApps, &QPushButton::clicked, this, [this] {
            for (const std::string &s : m_w->result().followUps)
                if (const QString f = QString::fromStdString(s); f.startsWith(u"default-apps ") && m_w->openUrl) m_w->openUrl(QUrl(f.section(u' ', 1)));
        });
        l->addWidget(m_tail, 1);
        l->addWidget(m_save, 0, Qt::AlignLeft);
        l->addWidget(m_defaultApps, 0, Qt::AlignLeft);
        l->addStretch(1);
        setFinalPage(true);
        setPixmap(QWizard::WatermarkPixmap, watermark(s, 0));
    }
    void initializePage() override
    {
        const RunResult &r = m_w->result();
        setPixmap(QWizard::WatermarkPixmap, watermark(m_s, r.ok ? 1 : 2));   // a check, or an alert when it failed or was cancelled
        QString t = r.ok ? QObject::tr("The operation completed successfully.")
                         : (r.cancelled ? QObject::tr("The operation was cancelled and changes were rolled back.")
                                        : QObject::tr("The operation failed: %1\n%2").arg(QString::fromStdString(r.error), r.rolledBack ? QObject::tr("All changes were rolled back.") : QObject::tr("Some changes may remain.")));
        if (r.rebootRequired) t += QStringLiteral("\n\n") + QObject::tr("Restart your computer to finish removing files that were in use.");
        if (!r.warnings.empty()) t += QStringLiteral("\n\n") + QString::fromStdString(base::Text::join(r.warnings, "\n"));
        m_tail->clear();
        if (!r.ok) {
            const QStringList lines = m_w->logLines();
            for (const QString &line : lines.mid(std::max<qsizetype>(0, lines.size() - 20))) appendLogLine(m_tail, line);
        }
        m_tail->setVisible(!r.ok);
        m_save->setVisible(!r.ok);
        bool offer = false;
        for (const std::string &f : r.followUps) offer |= f.starts_with("default-apps ");
        m_defaultApps->setVisible(r.ok && offer);
        if (r.ok && offer) t += QStringLiteral("\n\n") + QObject::tr("To open its files with %1 by default, choose it in Settings.").arg(Str::text(m_s, QString::fromStdString(m_s.program().name)));
        m_text->setText(t);
    }
private:
    SetupWizard *m_w;
    const SetupSession &m_s;
    QLabel *m_text;
    QPlainTextEdit *m_tail;
    QToolButton *m_save;
    QPushButton *m_defaultApps;
};

} // namespace

// Runs the interpreter off the GUI thread. Message boxes are marshalled back to the GUI thread.
class SetupWizard::Worker : public QObject, public Host {
public:
    Worker(SetupWizard *w, SetupSession &s, Mode m) : m_w(w), m_s(s), m_mode(m) {}
    void detail(const std::string &line) override { emit m_w->detailLine(QString::fromStdString(line)); }
    void progress(int i, int n, const std::string &step) override
    {
        const QString d = QString::fromStdString(step);
        emit m_w->progressChanged(i, n, d);
        if (const std::string l = LoggingHost::stepLine(i, n, step); !l.empty()) emit m_w->detailLine(Str::q(l));
    }
    void stepProgress(std::int64_t done, std::int64_t total, const std::string &item) override { emit m_w->stepProgressChanged(done, total, QString::fromStdString(item)); }
    bool cancelled() override { return m_w->cancelRequested(); }
    std::string messageBox(const std::string &kind, const std::string &message, const std::string &sdDefault) override
    {
        if (m_s.options().silent) return sdDefault;
        const QString type = QString::fromStdString(kind), text = QString::fromStdString(message), sd = QString::fromStdString(sdDefault);
        QString answer = sd;
        QMetaObject::invokeMethod(m_w, [&] {
            QMessageBox box(m_w);
            box.setText(text);
            box.setIcon(type.contains(u"ICON", Qt::CaseInsensitive) ? QMessageBox::Warning : QMessageBox::Question);
            const auto yes = box.addButton(QMessageBox::Yes), no = box.addButton(QMessageBox::No);
            box.exec();
            answer = box.clickedButton() == yes ? QStringLiteral("IDYES") : (box.clickedButton() == no ? QStringLiteral("IDNO") : sd);
        }, Qt::BlockingQueuedConnection);
        return answer.toStdString();
    }
    void run()
    {
        const RunResult r = m_mode == Uninstall ? m_s.uninstall(this) : m_s.install(this);
        for (const std::string &line : LoggingHost::resultLines(r, m_mode == Uninstall)) emit m_w->detailLine(Str::q(line));
        QMetaObject::invokeMethod(m_w, [this, r] {
            m_w->m_result = r;
            m_w->m_finished = true;
            emit m_w->runFinished(r.ok);
        }, Qt::QueuedConnection);
    }
private:
    SetupWizard *m_w;
    SetupSession &m_s;
    Mode m_mode;
};

SetupWizard::SetupWizard(SetupSession &session, Mode mode, QWidget *parent) : QWizard(parent), m_session(session), m_mode(mode)
{
    // Qt's own button texts come from qtbase catalogs that are not shipped; own them so they follow the wizard's language.
    setButtonText(QWizard::NextButton, QCoreApplication::translate("QObject", "Next >"));
    setButtonText(QWizard::BackButton, QCoreApplication::translate("QObject", "< Back"));
    setButtonText(QWizard::CancelButton, QCoreApplication::translate("QObject", "Cancel"));
    setButtonText(QWizard::FinishButton, QCoreApplication::translate("QObject", "Finish"));
    setWindowTitle(mode == Uninstall ? QCoreApplication::translate("QObject", "%1 Uninstall").arg(Str::q(session.program().name))
                                     : QCoreApplication::translate("QObject", "%1 Setup").arg(Str::q(session.program().name)));
    setWizardStyle(QWizard::ModernStyle);
    // neutral art: the wizard installs other publishers' software, so it carries no Updraft branding
    // the publisher's WizardIcon for the window and the header logo, else a package tile (in their colour if given)
    const QPixmap icon = payloadImage(session, QString::fromStdString(session.program().wizardIcon));
    if (!icon.isNull()) {
        setWindowIcon(QIcon(icon));
        QPixmap logo = icon.scaled(QSize(88, 88), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        logo.setDevicePixelRatio(2.0);
        setPixmap(QWizard::LogoPixmap, logo);
    } else {
        const QColor accent = accentOf(session);
        QIcon i;
        for (int px : {16, 32, 64, 128}) i.addPixmap(ui_style::installerMark(px, 1.0, accent));
        setWindowIcon(i);
        setPixmap(QWizard::LogoPixmap, ui_style::installerMark(44, 2.0, accent));
    }
    resize(720, 500);
    applyStyle();
    // Qt hides Cancel (and the default button) for the macOS style when the wizard is created, and switching the style
    // keeps that: an installer must always be cancellable, also while it runs.
    setOption(QWizard::NoCancelButton, false);
    setOption(QWizard::NoDefaultButton, false);
    setButtonText(QWizard::CommitButton, mode == Uninstall ? QCoreApplication::translate("QObject", "Remove")
                                         : mode == Modify  ? QCoreApplication::translate("QObject", "Change")
                                         : mode == Repair  ? QCoreApplication::translate("QObject", "Repair")
                                                           : QCoreApplication::translate("QObject", "Install"));
    setOption(QWizard::NoBackButtonOnStartPage);
    setOption(QWizard::NoCancelButtonOnLastPage);
    buildPages(mode);
    // the activity log, timestamped as lines arrive (also what Copy / Save hand out)
    connect(this, &SetupWizard::detailLine, this, [this](const QString &line) {
        const QString stamped = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss ")) + Str::q(m_session.redact(line.toStdString()));
        m_logLines << stamped;
        emit logLineAdded(stamped);
    });
    openUrl = [](const QUrl &u) { QDesktopServices::openUrl(u); };
    pickSavePath = [this] {
        return QFileDialog::getSaveFileName(this, QObject::tr("Save log"), QDir::home().filePath(QStringLiteral("%1-setup.log").arg(Str::q(m_session.program().product))),
                                            QObject::tr("Log files (*.log *.txt)"));
    };
}

QString SetupWizard::logFile() const { return QString::fromStdString(m_session.options().logFile); }

bool SetupWizard::saveLog(const QString &path) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;
    f.write((m_logLines.join(u'\n') + u'\n').toUtf8());
    return f.error() == QFileDevice::NoError;
}

void SetupWizard::saveLogInteractive()
{
    const QString path = pickSavePath ? pickSavePath() : QString();
    if (!path.isEmpty() && !saveLog(path)) QMessageBox::warning(this, windowTitle(), QObject::tr("Could not write %1.").arg(path));
}

void SetupWizard::applyStyle()
{
    if (m_styling) return;
    m_styling = true;
    // the button that moves forward is the accent one (named before the style sheet is set, so it is matched)
    for (auto which : {QWizard::NextButton, QWizard::CommitButton, QWizard::FinishButton})
        if (QAbstractButton *b = button(which)) b->setObjectName(QStringLiteral("primary"));
    setStyleSheet(ui_style::styleSheet(palette(), accentOf(m_session)));
    m_styling = false;
}

void SetupWizard::changeEvent(QEvent *e)
{
    QWizard::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) applyStyle();
}

SetupWizard::~SetupWizard()
{
    m_cancel = true;
    if (m_thread) { m_thread->quit(); m_thread->wait(); }
}

void SetupWizard::buildPages(Mode mode)
{
    QStringList order;
    for (const PageIR &p : m_session.program().pages) order << QString::fromStdString(p.type);
    if (order.isEmpty()) order = mode == Install ? QStringList{"welcome", "directory", "components", "instfiles", "finish"} : QStringList{"welcome", "instfiles", "finish"};
    if (mode == Uninstall) order.removeAll("license"), order.removeAll("directory"), order.removeAll("components");
    // Modify: only the component choice (the folder, license and answers were settled when it was installed);
    // Repair: straight to the run
    if (mode == Modify) order = {"welcome", "components", "instfiles", "finish"};
    if (mode == Repair) order = {"welcome", "instfiles", "finish"};
    if (!order.contains("instfiles")) order << "instfiles";
    if (!order.contains("finish")) order << "finish";
    QList<PageIR> customPages;
    for (const PageIR &p : m_session.program().pages) if (p.type == "custom") customPages << p;
    int nextCustom = 0;
    for (const QString &t : order) {
        if (t == u"custom") {
            if (mode == Install && nextCustom < customPages.size()) {
                auto *sp = new ScriptPage(m_session, customPages[nextCustom++]);
                addPage(sp);
            }
            continue;
        }
        if (t == u"welcome") addPage(new WelcomePage(m_session, mode == Uninstall, mode));
        else if (t == u"license") addPage(new LicensePage(m_session));
        else if (t == u"directory") addPage(new DirectoryPage(m_session));
        else if (t == u"components") addPage(new ComponentsPage(m_session, mode == Modify));
        else if (t == u"instfiles") m_installPage = addPage(new InstallPage(this, mode, QString::fromStdString(m_session.program().name)));
        else if (t == u"finish") addPage(new FinishPage(this, m_session));
    }
    connect(this, &QWizard::rejected, this, [this] { m_cancel = true; });
}

void SetupWizard::startRun()
{
    if (m_thread) return;
    m_cancel = false;
    m_thread = new QThread(this);
    auto *w = new Worker(this, m_session, m_mode);
    w->moveToThread(m_thread);
    connect(m_thread, &QThread::started, w, &Worker::run);
    connect(m_thread, &QThread::finished, w, &QObject::deleteLater);
    m_thread->start();
}

} // namespace updraft::setup_ui

#include "updraft/packager_ui/RecipeForm.h"

#include "updraft/base/Process.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/Platforms.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QHBoxLayout>
#include <QUrl>

#include <map>

namespace updraft::packager_ui {

using packager::Finding;
using packager::Platforms;
using packager::Recipe;
using ui_style::InfoBubble;
using Way = Recipe::Way;

namespace {
QString qs(const std::string &s) { return QString::fromStdString(s); }
}

RecipeForm::RecipeForm(QWidget *parent)
    : QWidget(parent), m_form(new QFormLayout(this)), m_name(new QLineEdit), m_product(new QLineEdit), m_version(new QLineEdit), m_arguments(new QLineEdit), m_folder(new QLineEdit),
      m_guessed(new QLabel(QStringLiteral("From its name"))), m_last(new QLabel), m_undo(new QPushButton(QStringLiteral("Use the suggestion"))), m_lastRow(new QWidget), m_system(new QComboBox), m_way(new QComboBox), m_start(new QComboBox),
      m_attended(new QCheckBox(QStringLiteral("Someone clicks through it"))), m_offer(new QCheckBox)
{
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_guessed->setProperty("muted", true);
    m_last->setWordWrap(true);
    m_last->setTextFormat(Qt::PlainText);
    auto *last = new QHBoxLayout(m_lastRow);
    last->setContentsMargins(0, 0, 0, 0);
    last->addWidget(m_last, 1);
    last->addWidget(m_undo);
    m_form->addRow(m_lastRow);
    m_form->setRowVisible(m_lastRow, false);
    connect(m_undo, &QPushButton::clicked, this, [this] { setFinding(Finding(m_found)); });
    auto *version = new QWidget;
    auto *versionLine = new QHBoxLayout(version);
    versionLine->setContentsMargins(0, 0, 0, 0);
    versionLine->addWidget(m_version, 1);
    versionLine->addWidget(m_guessed);
    m_version->setAccessibleName(QStringLiteral("Version"));
    version->setFocusProxy(m_version);

    row(QStringLiteral("Name"), m_name);
    row(QStringLiteral("ID"), m_product, QStringLiteral("the ID"), QStringLiteral("What machines know the product by. Keep it the same for every version."));
    row(QStringLiteral("Version"), version);
    row(QStringLiteral("System"), m_system);
    row(QStringLiteral("Treat as"), m_way);
    row(QStringLiteral("Install in"), m_folder);
    row(QStringLiteral("Then run"), m_start, QStringLiteral("what runs"), QStringLiteral("Runs once the files are in place, as the agent. If it ends with an error, the files are removed again."));
    row(QStringLiteral("Arguments"), m_arguments, QStringLiteral("arguments"), QStringLiteral("Replaces the usual ones for this kind of installer. Put quotation marks around an argument with spaces."));
    row(QString(), m_attended, QStringLiteral("attended installers"), QStringLiteral("The agent fetches and checks it, then waits until the person at the machine starts it. For installers that can't run on their own."));
    row(QString(), m_offer);

    for (QLineEdit *e : {m_name, m_version, m_arguments, m_folder}) connect(e, &QLineEdit::textChanged, this, [this] { if (!m_filling) emit changed(); });
    connect(m_name, &QLineEdit::textEdited, this, [this](const QString &t) { if (!m_ownProduct) m_product->setText(qs(packager::FileName::productId(t.toStdString()))); });
    connect(m_product, &QLineEdit::textEdited, this, [this] { m_ownProduct = true; });
    connect(m_product, &QLineEdit::textChanged, this, [this] { if (!m_filling) emit changed(); });
    connect(m_version, &QLineEdit::textEdited, this, [this] { m_guessed->hide(); });
    connect(m_system, &QComboBox::currentIndexChanged, this, [this] { if (!m_filling) fillWays(); });
    connect(m_way, &QComboBox::currentIndexChanged, this, [this] { if (!m_filling) showWhatMatters(); });
    connect(m_start, &QComboBox::currentIndexChanged, this, [this] { if (!m_filling) showWhatMatters(); });
    for (QCheckBox *c : {m_attended, m_offer}) connect(c, &QCheckBox::toggled, this, [this] { if (!m_filling) emit changed(); });
}

// A row is found again by its widget, so that it can be hidden with its label.
void RecipeForm::row(const QString &label, QWidget *w, const QString &about, const QString &explanation)
{
    if (w->accessibleName().isEmpty() && !label.isEmpty()) w->setAccessibleName(label);
    if (explanation.isEmpty()) { m_form->addRow(label, w); return; }
    auto *both = new QWidget;
    auto *l = InfoBubble::beside(w, about, explanation, !qobject_cast<QCheckBox *>(w));
    l->setContentsMargins(0, 0, 0, 0);
    both->setLayout(l);
    m_form->addRow(label, both);
}

void RecipeForm::showRow(QWidget *w, bool on)
{
    QWidget *field = m_form->indexOf(w) >= 0 ? w : w->parentWidget();
    m_form->setRowVisible(field, on);
}

void RecipeForm::setFinding(const Finding &found)
{
    m_filling = true;
    m_found = found;
    m_suggested = Recipe::suggest(found);
    m_ownProduct = false;
    m_name->setText(qs(m_suggested.name));
    m_product->setText(qs(m_suggested.product));
    m_version->setText(qs(m_suggested.version));
    m_guessed->setVisible(found.guessed && !m_suggested.version.empty());
    m_folder->clear();
    m_attended->setChecked(m_suggested.attended);
    m_offer->setChecked(m_suggested.offer);
    m_form->setRowVisible(m_lastRow, false);
    m_arguments->setText(suggestedArguments());
    m_system->clear();
    for (const std::string &id : found.platforms) m_system->addItem(qs(Platforms::title(id)), qs(id));
    m_start->clear();
    m_start->addItem(QStringLiteral("Nothing"), QString());
    for (const std::string &s : found.starters) m_start->addItem(qs(s), qs(s));
    if (found.starters.empty() && !m_suggested.start.empty()) m_start->addItem(qs(m_suggested.start), qs(m_suggested.start));
    m_start->setCurrentIndex(std::max(0, m_start->findData(qs(m_suggested.start))));
    m_filling = false;
    fillWays();
}

QString RecipeForm::suggestedArguments() const
{
    QStringList arguments;
    for (const std::string &a : m_suggested.arguments) arguments << qs(a);
    return arguments.join(u' ');
}

QString RecipeForm::appKey() const
{
    if (m_suggested.product.empty()) return {};
    const QByteArray company = QUrl::toPercentEncoding(qs(m_found.company));   // "setup" alone could be anyone's
    return qs(m_suggested.product) + u'~' + QString::fromLatin1(company);
}

QVariantMap RecipeForm::corrections() const
{
    QVariantMap out;
    const auto keep = [&out](const char *what, const QString &now, const QString &suggested) { if (now != suggested) out[QLatin1String(what)] = now; };
    keep("name", m_name->text().trimmed(), qs(m_suggested.name));
    keep("product", m_product->text().trimmed(), qs(m_suggested.product));
    if (m_arguments->isVisibleTo(this)) keep("arguments", m_arguments->text().trimmed(), suggestedArguments());
    if (m_attended->isVisibleTo(this) && m_attended->isChecked() != m_suggested.attended) out[QStringLiteral("attended")] = m_attended->isChecked();
    return out;
}

void RecipeForm::correct(const QVariantMap &last)
{
    QStringList what;
    m_filling = true;
    const auto fill = [&](const char *key, QLineEdit *e, const QString &title) {
        const QString v = last.value(QLatin1String(key)).toString();
        if (!last.contains(QLatin1String(key)) || !e->isEnabled() || !e->isVisibleTo(this) || v == e->text()) return;
        e->setText(v);
        what << title;
    };
    fill("name", m_name, QStringLiteral("name"));
    fill("product", m_product, QStringLiteral("ID"));
    fill("arguments", m_arguments, QStringLiteral("arguments"));
    if (what.contains(QStringLiteral("ID"))) m_ownProduct = true;
    const bool attended = last.value(QStringLiteral("attended")).toBool();
    if (last.contains(QStringLiteral("attended")) && m_attended->isVisibleTo(this) && attended != m_attended->isChecked()) {
        m_attended->setChecked(attended);
        what << QStringLiteral("who clicks");
    }
    m_filling = false;
    m_last->setText(QStringLiteral("As last time: %1.").arg(what.join(QStringLiteral(", "))));
    m_form->setRowVisible(m_lastRow, !what.isEmpty());
    emit changed();
}

void RecipeForm::fillWays()
{
    static const std::map<Way, const char *> names = {{Way::Installer, "Installer to run"}, {Way::Image, "Application"}, {Way::Package, "Files to copy"}, {Way::AsIs, "Finished package"}};
    m_filling = true;
    m_way->clear();
    for (const Way w : Recipe::ways(m_found, m_system->currentData().toString().toStdString())) m_way->addItem(QString::fromLatin1(names.at(w)), int(w));
    m_filling = false;
    showWhatMatters();
}

void RecipeForm::showWhatMatters()
{
    const Recipe r = recipe();
    const bool package = r.way == Way::Package, installer = r.way == Way::Installer, folder = m_found.in(Finding::Kind::Folder);
    const bool takesArguments = installer && !m_found.in(Finding::Kind::DiskImage) && !m_found.in(Finding::Kind::OldArchive);
    const QString offered = package ? qs(Recipe::offeredIn(m_found, r.platform)) : QString();
    showRow(m_way, m_way->count() > 1);
    showRow(m_folder, package);
    showRow(m_start, package && folder && m_start->count() > 1);
    showRow(m_arguments, takesArguments || (package && !r.start.empty()));
    showRow(m_attended, takesArguments && !Platforms::old(r.platform));
    showRow(m_offer, !offered.isEmpty());
    m_offer->setText(QStringLiteral("Add to the %1").arg(offered));
    m_name->setEnabled(r.way != Way::AsIs);
    m_product->setEnabled(r.way != Way::AsIs);
    m_version->setEnabled(r.way != Way::AsIs);   // these are inside it
    m_folder->setPlaceholderText(qs(r.usualFolder(m_found)));
    emit changed();
}

Recipe RecipeForm::recipe() const
{
    Recipe r;
    r.platform = m_system->currentData().toString().toStdString();
    r.way = Way(m_way->currentData().toInt());
    r.name = m_name->text().trimmed().toStdString();
    r.product = m_product->text().trimmed().toStdString();
    r.version = m_version->text().trimmed().toStdString();
    const bool package = r.way == Way::Package;
    if (package) r.folder = m_folder->text().trimmed().toStdString();
    if (package) r.start = m_start->currentData().toString().toStdString();
    r.attended = r.way == Way::Installer && !Platforms::old(r.platform) && m_attended->isChecked();
    r.offer = m_offer->isChecked();
    if (r.way == Way::Installer || !r.start.empty()) r.arguments = base::Process::splitCommand(m_arguments->text().toStdString());
    return r;
}

QString RecipeForm::problem() const
{
    using Field = Recipe::Field;
    static const std::map<Field, const char *> names = {{Field::Product, "ID"}, {Field::Name, "Name"}, {Field::Version, "Version"}, {Field::Platform, "System"},
                                                        {Field::Arguments, "Arguments"}, {Field::Folder, "Install in"}, {Field::Start, "Then run"}};
    const auto p = recipe().problem(m_found);
    return p ? QStringLiteral("%1: %2").arg(QString::fromLatin1(names.at(p->field)), qs(p->text)) : QString();
}

} // namespace updraft::packager_ui

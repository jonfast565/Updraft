#include "updraft/fleet_ui/Choices.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QSignalBlocker>
#include <QToolButton>

namespace updraft::fleet_ui {

// ---- what was chosen before -----------------------------------------------------------------------------------------

QSettings *Recent::s_settings = nullptr;

QStringList Recent::list(const QString &kind) { return s_settings ? s_settings->value("recent/" + kind).toStringList().mid(0, kKept) : QStringList(); }

void Recent::add(const QString &kind, const QString &value)
{
    if (!s_settings || value.isEmpty()) return;
    QStringList values = list(kind);
    values.removeAll(value);
    values.prepend(value);
    s_settings->setValue("recent/" + kind, values.mid(0, kKept));
}

// ---- files ----------------------------------------------------------------------------------------------------------

QStringList FileField::recent(const QString &kind)
{
    QStringList out;
    for (const QString &f : Recent::list(kind)) if (QFileInfo(f).isFile()) out << f;
    return out;
}

void FileField::pick(QLineEdit *edit, const QString &kind, const QString &name, const QString &filter)
{
    const QString from = edit->text().isEmpty() ? QString() : QFileInfo(edit->text()).absolutePath();
    const QString f = QFileDialog::getOpenFileName(edit->window(), name, from, filter);
    if (f.isEmpty()) return;
    Recent::add(kind, f);
    edit->setText(f);
    emit edit->editingFinished();
}

void FileField::fillMenu(QMenu *menu, QLineEdit *edit, const QString &kind, const QString &name, const QString &filter)
{
    menu->clear();
    for (const QString &f : recent(kind))
        QObject::connect(menu->addAction(QFileInfo(f).fileName() + QStringLiteral("  (") + QDir::toNativeSeparators(QFileInfo(f).absolutePath()) + u')'), &QAction::triggered, edit,
                         [edit, kind, f] { Recent::add(kind, f); edit->setText(f); emit edit->editingFinished(); });
    if (!menu->isEmpty()) menu->addSeparator();
    QObject::connect(menu->addAction(QStringLiteral("Browse…")), &QAction::triggered, edit, [=] { pick(edit, kind, name, filter); });
    if (edit->text().isEmpty()) return;
    QObject::connect(menu->addAction(QStringLiteral("Clear")), &QAction::triggered, edit, [edit] { edit->clear(); emit edit->editingFinished(); });
}

QHBoxLayout *FileField::row(QLineEdit *edit, const QString &kind, const QString &name, const QString &filter)
{
    edit->setReadOnly(true);
    edit->setAccessibleName(name);
    if (edit->placeholderText().isEmpty()) edit->setPlaceholderText(QStringLiteral("None chosen"));
    QObject::connect(edit, &QLineEdit::textChanged, edit, [edit](const QString &t) { edit->setToolTip(QDir::toNativeSeparators(t)); });
    auto *button = new QPushButton(QStringLiteral("Choose…"));
    button->setAccessibleName(QStringLiteral("Choose: %1").arg(name));
    button->setAutoDefault(false);
    QObject::connect(button, &QPushButton::clicked, edit, [=] {
        if (recent(kind).isEmpty() && edit->text().isEmpty()) return pick(edit, kind, name, filter);
        auto *menu = new QMenu(button);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        fillMenu(menu, edit, kind, name, filter);
        menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    });
    auto *l = new QHBoxLayout;
    l->addWidget(edit, 1);
    l->addWidget(button);
    return l;
}

packager_ui::KeyField *FileField::signingKey(QLineEdit *edit, const QString &name, keys::Role role)
{
    auto *chooser = new QWidget;
    auto *l = row(edit, QStringLiteral("signing-key"), name);
    l->setContentsMargins(0, 0, 0, 0);
    chooser->setLayout(l);
    return new packager_ui::KeyField(role, edit, chooser);
}

// ---- known values ---------------------------------------------------------------------------------------------------

QLineEdit *KnownValues::edit(QComboBox *box, const QString &name, const QString &hint)
{
    box->setEditable(true);
    box->setInsertPolicy(QComboBox::NoInsert);
    box->setAccessibleName(name);
    box->lineEdit()->setAccessibleName(name);
    box->lineEdit()->setPlaceholderText(hint);
    box->setCurrentIndex(-1);
    return box->lineEdit();
}

void KnownValues::offer(QComboBox *box, const QStringList &values)
{
    const QString now = box->currentText();
    const QSignalBlocker quiet(box);
    const QSignalBlocker quietEdit(box->lineEdit());
    box->clear();
    box->addItems(values);
    box->setCurrentIndex(box->findText(now, Qt::MatchFixedString | Qt::MatchCaseSensitive));
    box->setEditText(now);
}

// ---- a list to tick -------------------------------------------------------------------------------------------------

PickList::PickList(const QString &name, QWidget *parent) : QWidget(parent), m_list(new QListWidget), m_add(new QLineEdit), m_button(new QPushButton(QStringLiteral("Add")))
{
    m_list->setAccessibleName(name);
    m_list->setMaximumHeight(110);
    m_list->hide();
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    m_add->setAccessibleName(QStringLiteral("Another: %1").arg(name));
    m_button->setAccessibleName(QStringLiteral("Add to %1").arg(name));
    m_button->setAutoDefault(false);
    m_button->setEnabled(false);
    auto *row = new QHBoxLayout;
    row->addWidget(m_add, 1);
    row->addWidget(m_button);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_list);
    l->addLayout(row);
    setFocusProxy(m_add);
    connect(m_add, &QLineEdit::textChanged, this, [this](const QString &t) { m_button->setEnabled(!t.trimmed().isEmpty()); emit changed(); });
    connect(m_add, &QLineEdit::returnPressed, this, &PickList::addTyped);
    connect(m_button, &QPushButton::clicked, this, &PickList::addTyped);
    connect(m_list, &QListWidget::itemChanged, this, &PickList::changed);
}

void PickList::tick(const QString &name, bool on)
{
    const auto same = m_list->findItems(name, Qt::MatchFixedString | Qt::MatchCaseSensitive);
    QListWidgetItem *it = same.isEmpty() ? new QListWidgetItem(name, m_list) : same.first();
    it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    m_list->show();
}

void PickList::offer(const QStringList &known)
{
    const QStringList kept = chosen();
    {
        const QSignalBlocker quiet(m_list);
        m_list->clear();
        for (const QString &n : kept) tick(n, true);
        for (const QString &n : known) if (!kept.contains(n)) tick(n, false);
        m_list->setVisible(m_list->count() > 0);
    }
    if (kept != chosen()) emit changed();
}

// What is ticked, and what stands in the field: a name typed and not added yet is meant too.
QStringList PickList::chosen() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked) out << m_list->item(i)->text();
    out << m_add->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    out.removeDuplicates();
    return out;
}

void PickList::setText(const QString &names)
{
    {
        const QSignalBlocker quiet(m_list), quietAdd(m_add);
        m_add->clear();
        m_button->setEnabled(false);
        for (int i = m_list->count() - 1; i >= 0; --i) m_list->item(i)->setCheckState(Qt::Unchecked);
        for (const QString &n : names.split(QLatin1Char(' '), Qt::SkipEmptyParts)) tick(n, true);
    }
    emit changed();
}

void PickList::addTyped()
{
    const QStringList typed = m_add->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    {
        const QSignalBlocker quiet(m_list), quietAdd(m_add);
        for (const QString &n : typed) tick(n, true);
        m_add->clear();
    }
    m_button->setEnabled(false);
    emit changed();
}

// ---- checks ---------------------------------------------------------------------------------------------------------

namespace {
struct Kind { const char *id, *label, *hint; };
constexpr Kind kKinds[] = {{"exit-code", "Exit code is", "0"}, {"output-contains", "Output contains", "ready"},
                           {"file-exists", "File exists", "/usr/sbin/nginx"}, {"program", "Program succeeds", "/bin/systemctl is-active nginx"}};
}

QList<ChecksEdit::Kind> ChecksEdit::kinds()
{
    QList<Kind> out;
    for (const auto &k : kKinds) out << Kind{QString::fromLatin1(k.id), QString::fromLatin1(k.label), QString::fromLatin1(k.hint)};
    return out;
}

// Only a program is a command line; any other value is one word however many it has, and nobody has to quote it.
QString ChecksEdit::written(const QString &kind, const QString &value)
{
    const bool plain = kind == u"program" || value.contains(u'"') || !value.contains(u' ');
    return plain ? value : u'"' + value + u'"';
}

QString ChecksEdit::shown(const QString &kind, const QString &value)
{
    const bool quoted = kind != u"program" && value.size() > 2 && value.startsWith(u'"') && value.endsWith(u'"') && value.count(u'"') == 2;
    return quoted ? value.mid(1, value.size() - 2) : value;
}

ChecksEdit::ChecksEdit(QWidget *parent) : QWidget(parent), m_layout(new QVBoxLayout(this)), m_add(new QPushButton(QStringLiteral("Add check")))
{
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(4);
    m_add->setAccessibleName(QStringLiteral("Add a check"));
    m_add->setAutoDefault(false);
    m_layout->addWidget(m_add, 0, Qt::AlignLeft);
    connect(m_add, &QPushButton::clicked, this, [this] {
        addRow(QStringLiteral("check-%1").arg(m_rows.size() + 1), QString::fromLatin1(kKinds[0].id), QStringLiteral("0"));
        m_rows.last().kind->setFocus();
        emit changed();
    });
}

void ChecksEdit::addRow(const QString &name, const QString &kind, const QString &value)
{
    const int n = int(m_rows.size()) + 1;
    Row r{new QWidget, new QLineEdit(name), new QComboBox, new QLineEdit(value)};
    r.name->setAccessibleName(QStringLiteral("Name of check %1").arg(n));
    r.name->setMaximumWidth(110);
    r.kind->setAccessibleName(QStringLiteral("Kind of check %1").arg(n));
    for (const auto &k : kKinds) r.kind->addItem(QString::fromLatin1(k.label), QString::fromLatin1(k.id));
    if (r.kind->findData(kind) < 0) r.kind->addItem(kind, kind);   // as written: the check says what is wrong with it
    r.kind->setCurrentIndex(r.kind->findData(kind));
    r.value->setAccessibleName(QStringLiteral("Value of check %1").arg(n));
    const auto hint = [r] { const int i = r.kind->currentIndex(); r.value->setPlaceholderText(i >= 0 && i < int(std::size(kKinds)) ? QString::fromLatin1(kKinds[i].hint) : QString()); };
    hint();
    auto *drop = new QToolButton;
    drop->setText(QStringLiteral("✕"));
    drop->setAutoRaise(true);
    drop->setAccessibleName(QStringLiteral("Remove check %1").arg(n));
    auto *l = new QHBoxLayout(r.box);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(r.name);
    l->addWidget(r.kind);
    l->addWidget(r.value, 1);
    l->addWidget(drop);
    m_layout->insertWidget(int(m_rows.size()), r.box);
    m_rows << r;
    connect(r.name, &QLineEdit::textChanged, this, &ChecksEdit::changed);
    connect(r.value, &QLineEdit::textChanged, this, &ChecksEdit::changed);
    connect(r.kind, &QComboBox::currentIndexChanged, this, [this, hint] { hint(); emit changed(); });
    connect(drop, &QToolButton::clicked, this, [this, box = r.box] { removeRow(box); emit changed(); });
}

void ChecksEdit::removeRow(QWidget *box)
{
    m_rows.removeIf([box](const Row &r) { return r.box == box; });
    m_layout->removeWidget(box);
    box->hide();
    box->deleteLater();
}

void ChecksEdit::setPlainText(const QString &lines)
{
    while (!m_rows.isEmpty()) removeRow(m_rows.first().box);
    for (const QString &line : lines.split(u'\n')) {
        const QString t = line.trimmed();
        if (t.isEmpty()) continue;
        const QString rest = t.section(u' ', 1, -1, QString::SectionSkipEmpty);
        const QString kind = rest.section(u' ', 0, 0, QString::SectionSkipEmpty);
        addRow(t.section(u' ', 0, 0, QString::SectionSkipEmpty), kind.isEmpty() ? QString::fromLatin1(kKinds[0].id) : kind, shown(kind, rest.mid(rest.indexOf(kind) + kind.size()).trimmed()));
    }
    emit changed();
}

QString ChecksEdit::toPlainText() const
{
    QStringList lines;
    for (const Row &r : m_rows)
        lines << QStringLiteral("%1 %2 %3").arg(r.name->text().trimmed(), r.kind->currentData().toString(), written(r.kind->currentData().toString(), r.value->text().trimmed()));
    return lines.join(u'\n');
}

} // namespace updraft::fleet_ui

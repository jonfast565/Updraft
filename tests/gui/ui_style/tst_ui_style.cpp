// The shared pieces every window is built from, and a picture of all of them.
#include "updraft/ui_style/Banner.h"
#include "updraft/ui_style/EmptyState.h"
#include "updraft/ui_style/FormDialog.h"
#include "updraft/ui_style/Metrics.h"
#include "updraft/ui_style/Parts.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QProgressBar>
#include <QRadioButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include "Look.h"
#include "Test.h"

using namespace updraft;
using namespace updraft::ui_style;
using updraft::test::Look;

namespace {
class Pieces {
public:
    static FieldCheck::Check notEmpty(QLineEdit *e) { return [e] { return e->text().isEmpty() ? QStringLiteral("Give a name.") : QString(); }; }

    static QTableView *table(QObject *owner)
    {
        auto *m = new QStandardItemModel(0, 3, owner);
        m->setHorizontalHeaderLabels({"Name", "Status", "Software"});
        for (const auto &[name, state] : {std::pair{"Build Mac", "Succeeded"}, {"Front desk", "Failed"}, {"Lab host", "Paused"}})
            m->appendRow({new QStandardItem(name), new QStandardItem(state), new QStandardItem("acme-app 2.1.0")});
        auto *t = new QTableView;
        Tables::prepare(t, "Machines");
        t->setModel(m);
        t->setItemDelegateForColumn(1, new StatusBadgeDelegate(t));
        t->setColumnWidth(1, 130);
        t->selectRow(1);
        return t;
    }

    static QWidget *controls()
    {
        auto *card = new Card("Card");
        auto *row = new QHBoxLayout;
        row->addWidget(new QPushButton("Send…"));
        auto *off = new QPushButton("Unavailable");
        auto *why = new Reason;
        why->hold(off, "Needs the operator role.");
        row->addWidget(off);
        row->addWidget(why, 1);
        row->addWidget(Buttons::primary(new QPushButton("Install now")));
        card->body()->addLayout(row);
        auto *form = new QFormLayout;
        auto *name = new QLineEdit;
        name->setAccessibleName("Name");
        auto *check = new FieldCheck(name, notEmpty(name));
        check->touch();
        form->addRow("Name", check);
        auto *box = new QComboBox;
        box->setAccessibleName("Channel");
        box->addItems({"stable", "beta"});
        form->addRow("Channel", box);
        auto *spin = new QSpinBox;
        spin->setAccessibleName("CPUs");
        form->addRow("CPUs", spin);
        form->addRow({}, new QCheckBox("Start it"));
        form->addRow({}, new QRadioButton("Every machine"));
        card->body()->addLayout(form);
        auto *bar = new QProgressBar;
        bar->setValue(60);
        card->body()->addWidget(bar);
        card->body()->addWidget(Labels::muted("Installing · 0:41 left"));
        return card;
    }
};
}

class TstUiStyle {
public:
    void goodNewsFadesAndProblemsStay()
    {
        Banner b;
        b.move(300, 300);   // not under the pointer, which would hold it
        b.setFadeAfter(40);
        b.say("Sent.", Tone::Success);
        UPDRAFT_COMPARE(b.text(), QString("Sent."));
        UPDRAFT_TRY(b.count() == 0, 3000);
        REQUIRE(b.isHidden());
        b.say("Not sent.", Tone::Danger);
        updraft::test::Wait::wait(120);
        UPDRAFT_COMPARE(b.text(), QString("Not sent."));
    }

    void messagesWithOtherKeysAreStackedAndEachCanBeDismissed()
    {
        Banner b;
        int acted = 0;
        b.say({"Offline.", Tone::Warning, "connection", "Sign in…", [&] { ++acted; }});
        b.say("Not sent.", Tone::Danger);
        b.say("Still not sent.", Tone::Danger);   // the same key: replaced
        UPDRAFT_COMPARE(b.count(), 2);
        UPDRAFT_COMPARE(b.text(), QString("Still not sent."));
        for (auto *p : b.findChildren<QPushButton *>()) if (p->text() == "Sign in…") p->click();
        UPDRAFT_COMPARE(acted, 1);
        UPDRAFT_COMPARE(Look::unnamed(&b), QString());
        b.clear("connection");
        UPDRAFT_COMPARE(b.count(), 1);
        for (auto *x : b.findChildren<QToolButton *>()) if (x->parentWidget()->isVisibleTo(&b)) x->click();
        UPDRAFT_COMPARE(b.count(), 0);
    }

    void aFormWaitsAndSaysWhatForButDoesNotScoldBeforeAnythingIsTyped()
    {
        FormDialog d("New account", "Add");
        auto *name = new QLineEdit;
        FieldCheck *c = d.addField("Name", name, Pieces::notEmpty(name));
        REQUIRE(!d.acceptButton()->isEnabled());
        REQUIRE(!c->showsProblem());
        UPDRAFT_COMPARE(d.acceptButton()->accessibleDescription(), QString("Name: Give a name."));
        name->setText("vera");
        REQUIRE(d.acceptButton()->isEnabled());
        name->clear();
        REQUIRE(c->showsProblem());
        REQUIRE(!d.acceptButton()->isEnabled());
        name->setText("vera");
        d.checks()->setBlocked("The server is offline.");
        REQUIRE(!d.acceptButton()->isEnabled());
        UPDRAFT_COMPARE(Look::unnamed(&d), QString());
    }

    void aHiddenFieldDoesNotHoldTheFormBack()
    {
        FormDialog d("Send", "Next");
        auto *name = new QLineEdit;
        FieldCheck *c = d.addField("Name", name, Pieces::notEmpty(name));
        c->hide();
        d.checks()->update();
        REQUIRE(d.acceptButton()->isEnabled());
    }

    void whatIsLostForGoodAsksWithCancelAsTheDefault()
    {
        QString defaultText;
        const auto answer = [&](const char *button) {
            QTimer::singleShot(0, [&defaultText, button] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                REQUIRE(box);
                defaultText = box->defaultButton()->text();
                for (auto *b : box->buttons()) if (b->text().remove(u'&') == button) return b->click();
                box->reject();
            });
            return Confirm::lossy(nullptr, "Forget Front desk?", "Its tags are deleted.", "Forget");
        };
        REQUIRE(answer("Forget"));
        REQUIRE(defaultText.remove(u'&') == "Cancel");
        REQUIRE(!answer("Cancel"));
    }

    void aWideReachIsTyped()
    {
        CountField f;
        REQUIRE(f.matches());      // nothing asked
        f.ask(40);
        REQUIRE(!f.matches());
        f.edit()->setText("40");
        REQUIRE(f.matches());
        f.ask(41);                 // the target changed
        REQUIRE(!f.matches());
    }

    void aListSaysWhyItIsEmpty()
    {
        ListStates s(new QTableView, new EmptyState(Glyph::Computer, "No machines yet", "Install an agent."));
        UPDRAFT_COMPARE(int(s.state()), int(ListStates::State::Loading));
        QSignalSpy clear(&s, &ListStates::clearFilters), again(&s, &ListStates::tryAgain);
        s.setState(ListStates::State::NoMatch);
        s.currentWidget()->findChild<QPushButton *>()->click();
        s.setState(ListStates::State::Failed, "The server did not answer.");
        s.currentWidget()->findChild<QPushButton *>()->click();
        UPDRAFT_COMPARE(clear.count(), 1);
        UPDRAFT_COMPARE(again.count(), 1);
        s.setState(ListStates::State::List);
        REQUIRE(qobject_cast<QTableView *>(s.currentWidget()));
    }

    void theStyleSheetLeavesNativeControlsAlone()
    {
        const QString sheet = styleSheet(QPalette());
        for (const char *native : {"QPushButton", "QLineEdit", "QComboBox", "QTabBar", "QProgressBar", "QListWidget", "QCheckBox"})
            REQUIRE_MESSAGE(!sheet.contains(QLatin1String(native)), native);
        REQUIRE(!sheet.contains(u'@'));
        REQUIRE(!styleSheet(QPalette(), QColor(15, 118, 110)).contains(u'@'));
    }

    void aProblemKeepsItsContrastAcrossAThemeSwitch()
    {
        QWidget w;
        auto *l = new QVBoxLayout(&w);
        auto *e = new QLineEdit;
        e->setAccessibleName("Name");
        auto *c = new FieldCheck(e, Pieces::notEmpty(e));
        l->addWidget(c);
        c->touch();
        w.show();
        for (const bool dark : {true, false, true, false}) {
            Look::set(dark);
            const QLabel *words = c->findChild<QLabel *>();
            const double r = updraft::test::Contrast::ratio(words->palette().color(QPalette::WindowText), w.palette().color(QPalette::Window));
            REQUIRE_MESSAGE(r >= 4.5, qPrintable(QStringLiteral("dark %1: %2:1").arg(dark).arg(r)));
        }
    }

    void gallery()
    {
        QWidget w;
        w.setWindowTitle("Gallery");
        w.resize(860, 780);
        auto *l = new QVBoxLayout(&w);
        l->setContentsMargins(Metrics::Large, Metrics::Large, Metrics::Large, Metrics::Large);
        l->setSpacing(Metrics::Medium);
        l->addWidget(Labels::title("Shared pieces"));
        auto *b = new Banner;
        b->say({"The fleet server can't be reached.", Tone::Danger, "c", "Try again", {}});
        b->say("Sent. Machines pick it up at their next report.", Tone::Success);
        l->addWidget(b);
        auto *tabs = new QTabWidget;
        tabs->addTab(Pieces::table(&w), "Machines");
        tabs->addTab(new QWidget, "History");
        l->addWidget(tabs, 1);
        l->addWidget(Pieces::controls());
        auto restyle = [&] { w.setStyleSheet(styleSheet(qApp->palette())); };
        w.show();
        for (const bool dark : {true, false}) {
            Look::set(dark);
            restyle();
            updraft::test::snap(&w, dark ? "gallery-dark" : "gallery-light");
        }
        UPDRAFT_COMPARE(Look::unnamed(&w), QString());
    }
};

UPDRAFT_CASE(TstUiStyle, goodNewsFadesAndProblemsStay)
UPDRAFT_CASE(TstUiStyle, messagesWithOtherKeysAreStackedAndEachCanBeDismissed)
UPDRAFT_CASE(TstUiStyle, aFormWaitsAndSaysWhatForButDoesNotScoldBeforeAnythingIsTyped)
UPDRAFT_CASE(TstUiStyle, aHiddenFieldDoesNotHoldTheFormBack)
UPDRAFT_CASE(TstUiStyle, whatIsLostForGoodAsksWithCancelAsTheDefault)
UPDRAFT_CASE(TstUiStyle, aWideReachIsTyped)
UPDRAFT_CASE(TstUiStyle, aListSaysWhyItIsEmpty)
UPDRAFT_CASE(TstUiStyle, theStyleSheetLeavesNativeControlsAlone)
UPDRAFT_CASE(TstUiStyle, gallery)
UPDRAFT_CASE(TstUiStyle, aProblemKeepsItsContrastAcrossAThemeSwitch)

#include "updraft/ui/ProductPage.h"

#include "updraft/quick_style/Theme.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui/Setup.h"
#include "updraft/ui/WorkWords.h"

#include <QLocale>

#include <algorithm>
#include <map>

namespace updraft::ui
{

using ui_style::Tone;

ProductPage::ProductPage(QtAgentClient* agent, UpdatesModel* updates, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_updates(updates)
{
    m_waiting.setSingleShot(true);
    m_waiting.setInterval(10000);
    m_tick.setInterval(1000);
    connect(&m_waiting, &QTimer::timeout, this, &ProductPage::changed);
    connect(&m_tick, &QTimer::timeout, this, &ProductPage::changed);

    const auto onProductsChanged = [this]
    {
        m_waiting.stop();
        emit changed();
    };

    connect(agent, &QtAgentClient::productsChanged, this,
            onProductsChanged); // the answer

    const auto onRequestFailed = [this]
    {
        m_waiting.stop();
        emit changed();
    };

    connect(agent, &QtAgentClient::requestFailed, this, onRequestFailed);
    connect(agent, &QtAgentClient::progressChanged, this, &ProductPage::follow);
    connect(updates, &UpdatesModel::refreshed, this, &ProductPage::refresh);
    connect(updates, &UpdatesModel::currentChanged, this, &ProductPage::refresh);
    refresh();
}

void ProductPage::refresh()
{
    m_product = m_updates->product();
    m_work = m_updates->work();
    m_name = WorkWords::describe(m_work);

    if (working() && !m_tick.isActive())
    {
        m_tick.start();
    }
    else if (!working())
    {
        m_tick.stop();
    }

    emit changed();
}

void ProductPage::follow()
{
    constexpr int kLines = 2000;
    const QJsonObject progress = m_agent->progress();

    if (progress.isEmpty())
    {
        return;
    }

    m_waiting.stop();

    const int job = progress.value(u"job").toInt(-1);
    const QString line =
        progress.value(u"phase").toString() == u"install" ? progress.value(u"detail").toString() : QString();

    if (job == m_job && (line.isEmpty() || (!m_log.isEmpty() && m_log.last() == line)))
    {
        return;
    }

    if (job != m_job)
    {
        m_log.clear();
    }

    m_job = job;
    m_logOf = progress.value(u"product").toString();

    if (!line.isEmpty())
    {
        m_log << line;
    }

    if (m_log.size() > kLines)
    {
        m_log.removeFirst();
    }

    emit changed();
}

int ProductPage::hue() const
{
    return quick_style::Theme::hueOf(name());
}

QString ProductPage::state() const
{
    if (!working())
    {
        return isProduct() ? m_product.status().text : QString();
    }

    return holding() || !isProduct() ? WorkWords::stateText(m_work) : tr("Working");
}

int ProductPage::tone() const
{
    if (!working())
    {
        return int(m_product.status().tone);
    }

    return int(holding() ? Tone::Warning : Tone::Accent);
}

QString ProductPage::from() const
{
    const QString now = m_product.installed();

    return now.isEmpty() && isProduct() ? tr("Not installed") : now;
}

QString ProductPage::to() const
{
    const QString next = working() && isProduct() ? m_work.value(u"version").toString() : m_product.available();

    return next == m_product.installed() ? QString() : next;
}

QString ProductPage::info() const
{
    if (working())
    {
        return {};
    }

    if (asks())
    {
        return releaseInfo();
    }

    const QString more = m_product.detail();
    if (!more.isEmpty() || m_product.status().tone != Tone::Success)
    {
        return more;
    }

    return channel().isEmpty() ? tr("Nothing newer is offered.")
                               : tr("Nothing newer is offered on the %1 channel.").arg(channel());
}

QString ProductPage::releaseInfo() const
{
    const QJsonObject pending = m_product.pending();
    const QString reason = pending.value(u"reason").toString();

    if (reason == u"attended")
    {
        return pending.contains(u"launchedAt") ? tr("The installer was started. Updraft cannot see how it ends.")
                                               : tr("The vendor's installer runs only when you start it.");
    }

    if (reason == u"in-use")
    {
        return tr("Installs when %1 is closed.").arg(ProductView::openApplication(pending));
    }

    QStringList says;

    if (pending.value(u"approved").toBool() && pending.value(u"when").toString() == u"window")
    {
        says << tr("Installs in the next maintenance window.");
    }

    if (const QDateTime at = Moments::parse(pending.value(u"installAt").toString()); at.isValid())
    {
        says << tr("Installs %1.").arg(Moments::ahead(at));
    }

    if (const QDateTime force = Moments::parse(pending.value(u"forceAt").toString()); force.isValid())
    {
        says << tr("The publisher requires this update: it installs on its own after %1.")
                    .arg(QLocale().toString(force, QLocale::ShortFormat));
    }

    return says.isEmpty() ? tr("Downloaded and verified.") : says.join(u' ');
}

QString ProductPage::mainText() const
{
    if (!isProduct() || working())
    {
        return {};
    }

    if (asks())
    {
        if (m_product.pending().value(u"reason").toString() == u"attended")
        {
            return tr("Run installer");
        }

        return tr("Install now");
    }

    return m_product.updateHeld().isEmpty() ? tr("Install now") : QString();
}

// Approved for a time, or released by a schedule, it can still be sped up or moved; approved for now it is on its way.
bool ProductPage::open() const
{
    if (m_waiting.isActive() || working() || !isProduct())
    {
        return false;
    }

    const QJsonObject pending = m_product.pending();
    const QString reason = pending.value(u"reason").toString();

    return !asks() || reason == u"attended" || reason == u"in-use" || !pending.value(u"approved").toBool() ||
           pending.value(u"when").toString() != u"now";
}

bool ProductPage::canWait() const
{
    const QString reason = m_product.pending().value(u"reason").toString();

    return asks() && reason != u"attended" && reason != u"in-use";
}

bool ProductPage::offersWindow() const
{
    const QJsonObject pending = m_product.pending();
    const bool chosen = pending.value(u"approved").toBool() && pending.value(u"when").toString() == u"window";

    return canWait() && !chosen && pending.value(u"reason").toString() == u"approval" &&
           m_agent->status().value(u"maintenanceWindow").toBool();
}

QString ProductPage::rollBackText() const
{
    return m_product.rollBackHeld().isEmpty() ? tr("Roll back to %1…").arg(m_product.previous()) : tr("Roll back…");
}

QString ProductPage::rollBackHeld() const
{
    return working() ? tr("Something is being installed.") : m_product.rollBackHeld();
}

QString ProductPage::channelHeld() const
{
    return working() ? tr("Something is being installed.") : QString();
}

bool ProductPage::canRepair() const
{
    return m_product.repairable() && !working();
}

bool ProductPage::canChange() const
{
    return canRepair() && !m_product.changeDir().isEmpty() && !Setup::program().isEmpty();
}

double ProductPage::progress() const
{
    if (isFiles())
    {
        return m_work.value(u"progress").toDouble(-1);
    }

    const QJsonObject progress = m_agent->progress();

    if (!working() || progress.isEmpty() || m_work.value(u"job").toInt(-1) != progress.value(u"job").toInt(-2))
    {
        return -1;
    }

    return progress.value(u"progress").toDouble();
}

double ProductPage::overall() const
{
    if (isFiles())
    {
        const WorkWords::Files all = WorkWords::files(m_agent->work());

        return all.count > 1 ? all.progress : -1;
    }

    return m_work.value(u"kind").toString() == u"install" ? WorkWords::overall(m_agent->progress())
                                                          : -1; // also for one that waits its turn
}

QString ProductPage::overallLine() const
{
    if (isFiles())
    {
        return overall() < 0 ? QString() : tr("All operations: %1").arg(WorkWords::files(m_agent->work()).count);
    }

    return overall() < 0 ? QString() : WorkWords::overallLine(m_agent->progress());
}

QString ProductPage::line() const
{
    if (!working())
    {
        return {};
    }

    if (isFiles())
    {
        return progress() < 0 ? QString() : WorkWords::filesLine(m_work);
    }

    if (progress() < 0)
    {
        return isProduct() ? WorkWords::stateText(m_work)
                           : QString(); // of anything else, its state is all there is, and stands above
    }

    const QString going = WorkWords::progressLine(m_agent->progressNow());

    return holding() ? tr("%1. %2").arg(WorkWords::stateText(m_work), going) : going;
}

bool ProductPage::holding() const
{
    const QString state = m_work.value(u"state").toString();

    return state == u"paused" || state == u"pausing";
}

bool ProductPage::canPause() const
{
    return !holding() && WorkWords::allows(m_work, QStringLiteral("pause"));
}

bool ProductPage::canResume() const
{
    return holding() && WorkWords::allows(m_work, QStringLiteral("resume"));
}

bool ProductPage::canStop() const
{
    return WorkWords::allows(m_work, QStringLiteral("stop"));
} // not in a health check or a vendor installer

bool ProductPage::wait()
{
    if (m_waiting.isActive())
    {
        return false;
    }

    m_waiting.start();
    emit changed();
    return true;
}

void ProductPage::approve(const ProductView& p, const QString& when)
{
    if (p.asks() && wait())
    {
        m_agent->approve(p.name(), p.pending().value(u"version").toString(), when);
    }
}

void ProductPage::act()
{
    const ProductView view = m_product;

    if (mainText().isEmpty() || !open())
    {
        return;
    }

    if (view.asks() && view.pending().value(u"reason").toString() != u"attended")
    {
        return approve(view, QStringLiteral("now"));
    }

    if (!wait())
    {
        return;
    }

    if (view.asks())
    {
        m_agent->launchInstaller(view.name(), view.pending().value(u"version").toString());
    }
    else
    {
        m_agent->install(view.name(), view.target());
    }
}

void ProductPage::installInWindow()
{
    if (offersWindow() && open())
    {
        approve(m_product, QStringLiteral("window"));
    }
}

// Installs the version that is there once more.
void ProductPage::repair()
{
    if (canRepair() && wait())
    {
        m_agent->install(m_product.name(), m_product.installed());
    }
}

void ProductPage::change()
{
    if (canChange() && !Setup::change(m_product.changeDir()))
    {
        emit setupFailed(m_product.name());
    }
}

void ProductPage::pause()
{
    if (canPause())
    {
        control(QStringLiteral("pause"), m_work);
    }
}

void ProductPage::resume()
{
    if (canResume())
    {
        control(QStringLiteral("resume"), m_work);
    }
}

// An install the agent numbered is named by its job, whatever started it.
void ProductPage::control(const QString& op, const QJsonObject& work)
{
    const int job = work.value(u"job").toInt(-1);

    m_agent->controlWork(op, job > 0 ? job : -1, job > 0 ? QString() : work.value(u"command").toString());
}

void ProductPage::begin(Matter matter)
{
    if (!mayBegin(matter))
    {
        return;
    }

    m_question = questionFor(matter);
    emit asked();
}

bool ProductPage::mayBegin(Matter matter) const
{
    switch (matter)
    {
    case RollBack:
        return rollBackHeld().isEmpty();
    case Skip:
        return asks() && open();
    case Stop:
        return canStop();
    case Later:
        return canWait() && open();
    case Channel:
        return isProduct() && !working();
    case Nothing:
        break;
    }

    return false;
}

ProductPage::Question ProductPage::questionFor(Matter matter) const
{
    const ProductView view = m_product;
    const QString next = view.pending().value(u"version").toString();

    Question question
    {
        matter,
        {},
        {},
        {},
        view,
        m_work
    };

    switch (matter)
    {
    case RollBack:
        question.title = tr("Roll %1 back to %2?").arg(view.name(), view.previous());
        question.words = tr("%1 is installed now and is replaced.").arg(view.installed());
        question.verb = tr("Roll back");
        break;
    case Skip:
        question.title = tr("Skip %1 %2?").arg(view.name(), next);
        question.words = tr("This version isn't offered again; later ones are.");
        question.verb = tr("Skip");
        break;
    case Stop:
        question.title = tr("Stop \"%1\"?").arg(WorkWords::describe(m_work));
        question.words = WorkWords::stopConsequence(m_work);
        question.verb = tr("Stop");
        break;
    case Later:
        question.title = tr("Install %1 %2 later").arg(view.name(), next);
        question.verb = tr("Set time");
        break;
    case Channel:
        question.title = tr("Channel of %1").arg(view.name());
        question.words = tr("A channel decides which versions %1 is offered.").arg(view.name());
        question.verb = tr("Change channel");
        break;
    case Nothing:
        break;
    }

    return question;
}

void ProductPage::forget()
{
    m_question = {};
    emit asked();
}

void ProductPage::confirm()
{
    static const std::map<Matter, Send> sends
    {
        {
            RollBack,
            &ProductPage::sendRollBack
        },
        {
            Skip,
            &ProductPage::sendSkip
        },
        {
            Stop,
            &ProductPage::sendStop
        }
    };

    const Question question = m_question;
    const auto it = sends.find(question.matter);

    if (it == sends.end())
    {
        return;
    }

    forget();
    (this->*it->second)(question);
}

void ProductPage::sendRollBack(const Question& q)
{
    if (wait())
    {
        m_agent->rollback(q.product.name(), q.product.previous());
    }
}

void ProductPage::sendSkip(const Question& q)
{
    if (wait())
    {
        m_agent->skip(q.product.name(), q.product.pending().value(u"version").toString());
    }
}

void ProductPage::sendStop(const Question& q)
{
    control(QStringLiteral("stop"), q.work);
}

QDateTime ProductPage::moment(int day, const QString& time)
{
    const QTime otherTime = Moments::time(time);

    return otherTime.isValid() && day >= 0 && day < Moments::kDays
               ? QDateTime(QDate::currentDate().addDays(day), otherTime)
               : QDateTime();
}

QDateTime ProductPage::suggested() const
{
    const QDateTime now = QDateTime::currentDateTime();

    const QDateTime set = Moments::parse(m_question.product.pending().value(u"installAt").toString());
    if (set.isValid() && set > now && now.date().daysTo(set.date()) < Moments::kDays)
    {
        return set;
    }

    const QDateTime soon = now.addSecs(3600);

    return QDateTime(soon.date(), QTime(soon.time().hour(), 0))
        .addSecs(3600); // the next full hour that is not too near
}

QStringList ProductPage::days() const
{
    return Moments::daysAhead(QDate::currentDate());
}

int ProductPage::suggestedDay() const
{
    return int(QDate::currentDate().daysTo(suggested().date()));
}

QString ProductPage::suggestedTime() const
{
    return suggested().toString(QStringLiteral("HH:mm"));
}

QString ProductPage::timeProblem(int day, const QString& time) const
{
    return Moments::problem(moment(day, time), QDateTime::currentDateTime());
}

void ProductPage::installAt(int day, const QString& time)
{
    const Question question = m_question;

    if (question.matter != Later || !timeProblem(day, time).isEmpty())
    {
        return;
    }

    forget();
    approve(question.product, moment(day, time).toString(Qt::ISODate));
}

// The agent does not send the policy's list, so the usual ones are offered and any other can be typed; the product's
// state says so when the policy has no such channel.
QStringList ProductPage::channels() const
{
    QStringList known{ QStringLiteral("stable"), QStringLiteral("beta") };

    const QString now = m_question.product.channel();
    if (!now.isEmpty() && !known.contains(now))
    {
        known.prepend(now);
    }

    return known;
}

QString ProductPage::channelProblem(const QString& typed) const
{
    const QString channel = typed.trimmed();

    if (channel.isEmpty())
    {
        return tr("Type the channel's name.");
    }

    if (channel.size() > 64)
    {
        return tr("At most 64 characters.");
    }

    const auto isPrint = [](QChar c)
    {
        return c.isPrint();
    };

    if (!std::ranges::all_of(channel, isPrint))
    {
        return tr("Letters, digits and symbols only.");
    }

    return channel == m_question.product.channel() ? tr("%1 follows this channel now.").arg(m_question.product.name())
                                                   : QString();
}

void ProductPage::changeChannel(const QString& channel)
{
    const Question question = m_question;

    if (question.matter != Channel || !channelProblem(channel).isEmpty())
    {
        return;
    }

    forget();

    if (wait())
    {
        m_agent->setChannel(question.product.name(), channel.trimmed());
    }
}

} // namespace updraft::ui

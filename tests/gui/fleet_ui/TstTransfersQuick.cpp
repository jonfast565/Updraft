// The one view of what machines do with files, against a real in-process fleet server: all machines, one machine, and
// those of one command.
#include "support/Test.h"
#include "TransfersQuickBench.h"
#include "updraft/console_core/PushAgain.h"
#include "updraft/fleet_forms/FileForm.h"
#include "updraft/fleet_ui/CommandsDesk.h"
#include "updraft/fleet_ui/MachineDetail.h"
#include "updraft/fleet_ui/MachinesDesk.h"
#include "updraft/fleet_ui/SendDesk.h"

using Kind = TransfersQuickBench::Kind;
using State = TransfersQuickBench::State;

class TstTransfersQuick
{
public:
    void everyFileHasABarBelowItsMachine()
    {
        TransfersQuickBench bench;
        const QString mac = TransfersQuickBench::kMac;
        const QString pc = TransfersQuickBench::kPc;

        UPDRAFT_TRY_COMPARE(bench.d->state(), int(TransfersDesk::Empty), 10000);
        bench.look("transfers-0-empty");

        bench.tells(TransfersQuickBench::kMac,
                    {
                        TransfersQuickBench::one(7, Kind::Send, State::Running, "site.zip", 50 << 20, 200 << 20),
                        TransfersQuickBench::one(8, Kind::Send, State::Running, "<b>photos</b>.tar", 90 << 20, 120 << 20),
                        TransfersQuickBench::one(9, Kind::Get, State::Waiting, "/var/log/system.log"),
                        TransfersQuickBench::one(5, Kind::Delete, State::Done, "/tmp/old")
                    });
        bench.tells(TransfersQuickBench::kPc,
                    { TransfersQuickBench::one(2, Kind::Copy, State::Running, "C:/data/big.iso", 1 << 30, 4LL << 30) });

        UPDRAFT_TRY_COMPARE(bench.d->board()->rows()->count(), 7, 15000);
        UPDRAFT_COMPARE(bench.line(mac), QString("2 running, 1 waiting"));
        UPDRAFT_COMPARE(bench.row(mac + "/7")["far"].toDouble(), 0.25);
        UPDRAFT_COMPARE(bench.row(mac + "/8")["far"].toDouble(), 0.75);
        REQUIRE(std::abs(bench.row(mac)["far"].toDouble() - 1.0 / 3) < 0.01);
        UPDRAFT_COMPARE(bench.row(pc)["far"].toDouble(), 0.25);
        UPDRAFT_COMPARE(bench.d->board()->summary(), QString("3 running, 1 waiting"));
        REQUIRE(bench.line(mac + "/5").startsWith("Done"));
        test::Wait::wait(100);
        REQUIRE(
            (test::QuickLook::item(bench.w(), "bar-" + mac + "/7") && test::QuickLook::item(bench.w(), "bar-" + mac)));
        bench.look("transfers-1-all");

        // a machine is closed and opened
        bench.d->board()->toggle(mac);
        UPDRAFT_COMPARE(bench.d->board()->rows()->count(), 3);
        UPDRAFT_COMPARE(bench.line(mac), QString("2 running, 1 waiting"));
        bench.look("transfers-2-closed");
        bench.d->board()->toggle(mac);

        // one of them is taken off the list of that machine, by its number
        bench.d->board()->ask(mac + "/9", TransferBoard::Remove);
        UPDRAFT_TRY(test::QuickLook::item(bench.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(test::QuickLook::text(bench.w(), "approveSummary"),
                        QString::fromUtf8("Remove “Get system.log” on Build Mac."));
        REQUIRE(test::QuickLook::click(bench.w(), "yes"));
        UPDRAFT_TRY(bench.sent() == 1, 15000);

        const base::Json sent = bench.newest();

        UPDRAFT_COMPARE(sent["action"].asString(), std::string("job"));
        UPDRAFT_COMPARE(sent["targets"]["machines"][0].asString(), std::string(TransfersQuickBench::kMac));

        // and the same view for that machine alone
        bench.desk()->setPlace(ConsoleDesk::Machines);

        MachinesDesk* machines = bench.desk()->machines();

        machines->open(mac);
        machines->details()->setTab(MachineDetail::Transfers);

        TransfersDesk* its = machines->details()->transfers();

        UPDRAFT_TRY_COMPARE(its->board()->rows()->count(), 5, 15000);
        UPDRAFT_COMPARE(TransfersQuickBench::row(its, mac + "/7")["far"].toDouble(), 0.25);
        bench.look("transfers-3-machine");
    }

    void oneCommandOnSeveralMachines()
    {
        TransfersQuickBench bench;
        const QString mac = TransfersQuickBench::kMac;
        const QString pc = TransfersQuickBench::kPc;
        fleet::Command job = bench.command(fleet::CommandAction::FileJob, "");

        job.fileJob.op.kind = Kind::Get;
        job.fileJob.op.paths = { "/etc/hosts" };
        job.fileJob.back = true;
        job.allMachines = false;
        job.machines = { TransfersQuickBench::kMac, TransfersQuickBench::kPc };

        bench.sendFiles(job);

        CommandsDesk* commands = bench.desk()->rollouts()->commands();

        bench.desk()->setPlace(ConsoleDesk::Rollouts);
        bench.desk()->rollouts()->setView(RolloutsDesk::Commands);
        bench.client.refresh();
        UPDRAFT_TRY(commands->hasTransfers(), 15000);

        TransfersDesk* its = commands->transfers();

        UPDRAFT_TRY_COMPARE(its->board()->rows()->count(), 2, 15000);
        UPDRAFT_COMPARE(TransfersQuickBench::row(its, mac)["line"].toString(), QString("No answer yet"));

        // of what else the machine does nothing is shown here
        files::Listed mine = TransfersQuickBench::one(3, Kind::Get, State::Running, "/etc/hosts", 1, 4);

        mine.command = job.id;

        bench.tells(TransfersQuickBench::kMac,
                    { mine, TransfersQuickBench::one(4, Kind::Send, State::Running, "other.zip", 1, 2) });
        bench.state(job.id, TransfersQuickBench::kPc, "refused", "files-off");
        UPDRAFT_TRY_COMPARE(its->board()->rows()->count(), 3, 15000);
        UPDRAFT_COMPARE(TransfersQuickBench::row(its, mac + "/3")["far"].toDouble(), 0.25);
        UPDRAFT_TRY(TransfersQuickBench::row(its, pc)["tone"].toInt() == int(ui_style::Tone::Danger), 15000);
        bench.look("transfers-4-command");
    }

    void whatNobodyHereMayReadSaysSo()
    {
        TransfersQuickBench bench;
        const QString mac = TransfersQuickBench::kMac;

        bench.tells(TransfersQuickBench::kMac,
                    { TransfersQuickBench::one(1, Kind::Get, State::Running, "/secret", 1, 2) }, false);
        UPDRAFT_TRY(bench.line(mac) == "1 to do · No approval key on this computer may read what it does", 15000);
        UPDRAFT_COMPARE(bench.row(mac)["far"].toDouble(), 0.5);
        UPDRAFT_COMPARE(bench.d->board()->rows()->count(), 1);
        bench.look("transfers-5-closed");
    }

    // From the page with the transfers to the command, with files of this computer that go to the server first.
    void filesGoToSeveralMachines()
    {
        TransfersQuickBench bench;

        REQUIRE(base::Fs::writeFileAtomic(bench.path("site one.zip"), std::string(300'000, 'x')));
        REQUIRE(base::Fs::writeFileAtomic(bench.path("b.tar"), "tar"));
        REQUIRE(test::QuickLook::click(bench.w(), "addTransfer"));

        SendDesk* send = bench.desk()->sending();
        FileForm* form = send->formOf<FileForm>();

        REQUIRE(send->form() == form);
        UPDRAFT_COMPARE(send->whyNot(), QString("Choose what to send."));

        const auto mine = [&]
        {
            return QStringList
            {
                QString::fromStdString(bench.path("site one.zip")), QString::fromStdString(bench.path("b.tar"))
            };
        };

        form->setChoose({ mine, {} });
        REQUIRE(test::QuickLook::click(bench.w(), "addFiles"));
        UPDRAFT_COMPARE(form->files()->count(), 2);
        UPDRAFT_COMPARE(send->whyNot(), QString("Say into which folder."));
        form->setTo("srv");
        REQUIRE(!form->toProblem().isEmpty());
        form->setTo("{nowhere}/a");
        UPDRAFT_COMPARE(form->toProblem(), QString("No system has that place."));
        form->setTo("{shared}/www");
        form->setReplace(true);
        bench.look("transfers-6-form");
        send->next();
        UPDRAFT_COMPARE(send->step(), int(SendDesk::For));
        send->target()->choose({ false, {}, { TransfersQuickBench::kMac, TransfersQuickBench::kPc } });
        UPDRAFT_COMPARE(send->missed(), QString());
        send->next();
        UPDRAFT_COMPARE(send->step(), int(SendDesk::Review));
        UPDRAFT_COMPARE(send->sentence(), QString("Send site one.zip and 1 more to {shared}/www"));
        UPDRAFT_COMPARE(send->losses(), QStringList{ "What has the same name there now is lost." });
        send->setUnderstood(true);
        bench.look("transfers-7-review");
        UPDRAFT_COMPARE(send->whyNot(), QString());
        send->next();
        REQUIRE((send->sending() && !send->whyNot().isEmpty()));
        send->goTo(SendDesk::What); // what is approved stays
        UPDRAFT_COMPARE(send->step(), int(SendDesk::Review));
        bench.look("transfers-8-sending");
        UPDRAFT_TRY(bench.sent() == 1 || !send->sending(), 20000);
        REQUIRE_MESSAGE(send->problem().isEmpty(),
                        qPrintable(send->problem() + bench.said.join(QStringLiteral(" | "))));
        UPDRAFT_TRY(bench.sent() == 1, 20000);

        const base::Json sent = bench.newest();

        UPDRAFT_COMPARE(sent["action"].asString(), std::string("file-job"));
        UPDRAFT_COMPARE(sent["targets"]["machines"].size(), std::size_t(2));
        REQUIRE(sent.dump().find("site one") == std::string::npos);
        REQUIRE(sent.dump().find("www") == std::string::npos);

        // once more: what it does is known, the files are chosen again
        bench.core.pushAgain()->again(QString::fromStdString(sent["id"].asString()));
        UPDRAFT_TRY(send->whyNot() == QString("Choose again what to send: site one.zip, b.tar."), 15000);
        UPDRAFT_COMPARE(form->to(), QString("{shared}/www"));
        send->close();
    }

    void whatCantBeSentSaysWhy()
    {
        TransfersQuickBench bench;
        SendDesk* send = bench.desk()->sending();

        bench.desk()->transfers()->add();

        FileForm* form = send->formOf<FileForm>();

        const auto l1 = []
        {
            return QStringList{ "/nowhere/at/all.txt" };
        };

        form->setChoose({ l1, {} });
        form->chooseFiles();
        form->setTo("/srv");
        send->target()->choose({ false, {}, { TransfersQuickBench::kMac } });
        send->goTo(SendDesk::Review);
        send->next();
        UPDRAFT_TRY(!send->sending(), 15000);
        REQUIRE_MESSAGE(send->problem().startsWith("Not sent: "), qPrintable(send->problem()));
        UPDRAFT_COMPARE(bench.sent(), 0);

        // what machines report may come in only now: the reason stays
        const QString why = send->problem();

        test::Wait::wait(500);
        UPDRAFT_COMPARE(send->problem(), why);

        // a folder is deleted for good, and that is asked about
        form->setKind(int(Kind::Delete));
        form->setPath("C:\\Temp\\old files\\");
        form->addPath();
        UPDRAFT_COMPARE(form->paths()->rows()[0]["text"].toString(), QString("C:/Temp/old files"));
        UPDRAFT_COMPARE(send->losses().size(), 1);
        REQUIRE(!send->whyNot().isEmpty());
        send->close();
    }

    void whatMachinesSentIsSavedHere()
    {
        TransfersQuickBench bench;
        fleet::Command job = bench.command(fleet::CommandAction::FileJob, "");

        job.fileJob.op.kind = Kind::Get;
        job.fileJob.op.paths = { "/etc/hosts" };
        job.fileJob.back = true;
        job.allMachines = false;
        job.machines = { TransfersQuickBench::kMac };

        bench.sendFiles(job);

        CommandsDesk* commands = bench.desk()->rollouts()->commands();

        bench.desk()->setPlace(ConsoleDesk::Rollouts);
        bench.desk()->rollouts()->setView(RolloutsDesk::Commands);
        bench.client.refresh();
        UPDRAFT_TRY(commands->hasTransfers(), 15000);

        GotFiles* got = commands->transfers()->got();

        UPDRAFT_COMPARE(got->ready(), 0);
        bench.leaves(job.id, TransfersQuickBench::kMac, "hosts", "127.0.0.1 localhost\n");
        UPDRAFT_TRY_COMPARE(got->ready(), 1, 20000);

        const QTemporaryDir place;

        const auto choose = [&]
        {
            return place.path();
        };

        got->setChoose(choose);
        bench.look("transfers-9-save");
        REQUIRE(test::QuickLook::click(bench.w(), "saveFiles"));
        UPDRAFT_TRY(bench.said.last().startsWith("Saved the files of 1 machine"), 20000);
        UPDRAFT_COMPARE(base::Fs::readFile(place.filePath("Build Mac/hosts").toStdString(), 1000).value_or(""),
                        std::string("127.0.0.1 localhost\n"));
        bench.look("transfers-10-saved");

        // a second time beside it: nothing is replaced
        got->save();
        UPDRAFT_TRY(QFileInfo::exists(place.filePath("Build Mac 2/hosts")), 20000);
    }
};

UPDRAFT_CASE(TstTransfersQuick, everyFileHasABarBelowItsMachine)
UPDRAFT_CASE(TstTransfersQuick, filesGoToSeveralMachines)
UPDRAFT_CASE(TstTransfersQuick, whatCantBeSentSaysWhy)
UPDRAFT_CASE(TstTransfersQuick, whatMachinesSentIsSavedHere)
UPDRAFT_CASE(TstTransfersQuick, oneCommandOnSeveralMachines)
UPDRAFT_CASE(TstTransfersQuick, whatNobodyHereMayReadSaysSo)

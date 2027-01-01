// The one view of what machines do with files, against a real in-process fleet server: all machines, one machine, and
// those of one command.
#include "support/Test.h"
#include "TransfersQuickBench.h"
#include "updraft/fleet_ui/CommandsDesk.h"
#include "updraft/fleet_ui/MachineDetail.h"
#include "updraft/fleet_ui/MachinesDesk.h"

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
        machines->detail()->setTab(MachineDetail::Transfers);

        TransfersDesk* its = machines->detail()->transfers();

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
};

UPDRAFT_CASE(TstTransfersQuick, everyFileHasABarBelowItsMachine)
UPDRAFT_CASE(TstTransfersQuick, oneCommandOnSeveralMachines)
UPDRAFT_CASE(TstTransfersQuick, whatNobodyHereMayReadSaysSo)

#include "TransfersQuickBench.h"

#include "updraft/fleet/MachineLetter.h"
#include "updraft/model/Signature.h"

TransfersQuickBench::TransfersQuickBench()
    : ScriptWorld(withShelf()),
      d(desk()->transfers())
{
    desk()->setPlace(ConsoleDesk::Transfers);
}

FleetServer::Options TransfersQuickBench::withShelf()
{
    static const QTemporaryDir place; // as long as the suite: the base is made before any member
    FleetServer::Options some = options();

    some.files.folder = place.path().toStdString();
    some.files.keepFree = 0;

    return some;
}

files::Listed TransfersQuickBench::one(std::uint64_t number, Kind kind, State state, const std::string& path,
                                       std::uint64_t bytes, std::uint64_t of)
{
    files::Listed listed;

    listed.number = number;
    listed.kind = kind;
    listed.state = state;
    listed.path = path;
    listed.to = kind == Kind::Get || kind == Kind::Delete ? "" : "/srv/www";
    listed.by = "pat";
    listed.asked = listed.changed =
        std::chrono::duration_cast<std::chrono::milliseconds>(base::Time::now().time_since_epoch()).count();
    listed.progress.counted = of > 0;
    listed.progress.bytes = bytes;
    listed.progress.ofBytes = of;
    listed.progress.items = state == State::Done ? 1 : 0;
    listed.progress.ofItems = 1;

    return listed;
}

void TransfersQuickBench::tells(const std::string& machine, const std::vector<files::Listed>& all, bool toMe) const
{
    Json operations = Json::Array{};
    Json jobs = Json::Array{};
    int open = 0;
    int far = 0;

    for (const files::Listed& listed : all)
    {
        operations.push(listed.toJson());
        open += !listed.over();
        far += listed.over() ? 0 : std::max(0, listed.thousandths());

        if (!listed.command.empty())
        {
            jobs.push(Json()
                          .set("command", listed.command)
                          .set("number", std::int64_t(listed.number))
                          .set("state", files::FileBook::name(listed.state))
                          .set("thousandths", listed.thousandths()));
        }
    }

    const std::string secret = test::TestMachines::secretOf(server, machine);

    const auto sign = [&](std::string_view text)
    {
        return Signature::make(DocumentKind::Files, text, secret)->signature;
    };

    const std::string text = Json().set("at", "").set("operations", operations).set("more", 0).dump();
    const std::string letter =
        fleet::MachineLetter::make(fleet::MachineLetter::aboutQueue(machine), text,
                                   { toMe ? pair.publicKey : stranger.publicKey }, sign, SealedLetter::random());

    REQUIRE(!letter.empty());
    report(Json()
               .set("type", "files")
               .set("machine", machine)
               .set("open", open)
               .set("thousandths", open ? far / open : -1)
               .set("jobs", jobs)
               .set("sealed", base::Crypto::toBase64(letter)));
}

void TransfersQuickBench::sendFiles(const fleet::Command& job)
{
    fromHere(job);
}

QVariantMap TransfersQuickBench::row(const TransfersDesk* of, const QString& key)
{
    RowsModel* rows = const_cast<TransfersDesk*>(of)->board()->rows();
    const int at = rows->rowOf(key);

    return at < 0 ? QVariantMap() : rows->rows()[at];
}

base::Json TransfersQuickBench::newest() const
{
    return (*base::Json::parse(
        test::Fetch::run("GET", base().toStdString() + "/admin/commands", ::updraft::test::TestAdmin::kToken, "")
            .body))["commands"][0];
}

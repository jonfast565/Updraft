#include "updraft/rotation/RotationRecord.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/github/Release.h"

namespace updraft::rotation {

using base::Fs;
using base::Json;

std::string RotationRecord::systemFile() { return base::AppPaths::userDataHome() + "/updraft-fleet/key-rotation.json"; }

std::string RotationRecord::dump() const
{
    Json o = Json().set("format", 1).set("on", on).set("server", server).set("recovery", recovery).set("backup", backup).set("destination", destination.toJson())
                 .set("repos", Json::Array(repos.begin(), repos.end())).set("silent", silent).set("start_now", startNow)
                 .set("excused", Json::Array(excused.begin(), excused.end())).set("chain", chain).set("introduced", introduced)
                 .set("switched", switched).set("serial", serial).set("finished", finished).set("current", current);
    return o.dump(2) + "\n";
}

std::optional<RotationRecord> RotationRecord::parse(std::string_view text, std::string *why)
{
    const auto bad = [why](const std::string &what) { if (why) *why = "The record of key changes is damaged (" + what + ")."; return std::nullopt; };
    const auto o = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;
    if (!o || (*o)["format"].integer() != 1) return bad("not such a record");
    for (const char *flag : {"on", "silent", "start_now"}) if (!(*o)[flag].isBool()) return bad(flag);
    for (const char *list : {"repos", "excused"}) {
        if (!(*o)[list].isArray()) return bad(list);
        for (const Json &v : (*o)[list].array()) if (!v.isString()) return bad(list);
    }
    for (const char *word : {"server", "recovery", "backup", "chain", "introduced", "switched", "finished", "current"}) if (!(*o)[word].isString()) return bad(word);
    for (const char *when : {"introduced", "switched", "finished"}) if (!(*o)[when].asString().empty() && !base::Time::parseIso((*o)[when].asString())) return bad(when);
    const auto to = publish::Destination::fromJson((*o)["destination"]);
    const auto serial = (*o)["serial"].integer();
    if (!to) return bad("destination");
    if (!serial || *serial < 0) return bad("serial");
    RotationRecord r;
    r.on = (*o)["on"].asBool();
    r.server = (*o)["server"].asString();
    r.recovery = (*o)["recovery"].asString();
    r.backup = (*o)["backup"].asString();
    r.destination = *to;
    r.silent = (*o)["silent"].asBool();
    r.startNow = (*o)["start_now"].asBool();
    r.chain = (*o)["chain"].asString();
    r.introduced = (*o)["introduced"].asString();
    r.switched = (*o)["switched"].asString();
    r.serial = *serial;
    r.finished = (*o)["finished"].asString();
    r.current = (*o)["current"].asString();
    for (const Json &v : (*o)["repos"].array()) {
        if (!RepoRef::parse(v.asString()).isValid()) return bad("repos");
        r.repos.push_back(v.asString());
    }
    for (const Json &v : (*o)["excused"].array()) r.excused.insert(v.asString());
    if (r.on && (r.server.empty() || r.backup.empty() || !base::Crypto::fromBase64(r.recovery, 32))) return bad("recovery");
    return r;
}

std::optional<RotationRecord> RotationRecord::read(const std::string &file, std::string *why)
{
    if (!Fs::existsAny(file)) return RotationRecord{};
    const auto text = Fs::readFile(file, kMaxBytes, why);
    return text ? parse(*text, why) : std::nullopt;
}

bool RotationRecord::write(const std::string &file, std::string *why) const
{
    return Fs::makeDirs(Fs::utf8(Fs::path(file).parent_path()), why) && Fs::writeFileAtomic(file, dump(), Fs::Access::Private, why);
}

} // namespace updraft::rotation

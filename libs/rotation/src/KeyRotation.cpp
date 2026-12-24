#include "updraft/rotation/KeyRotation.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/publish/KeySteps.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rotation/ReleaseList.h"

#include <algorithm>
#include <filesystem>

namespace updraft::rotation {

using base::Crypto;
using base::Fs;
using base::Json;
using base::Time;
using keys::KeyBackup;
using keys::Role;
using keys::SavedKey;
using publish::PolicyFile;
using publish::PolicyPublisher;

namespace {

std::string shortOf(const std::string &key) { return fleet::KeyFingerprint::shortForm(fleet::KeyFingerprint::of(key)); }

// One program at a time: the console and updraftctl may both be at it. A crash leaves it behind, so an old one does not count.
class Lock {
public:
    explicit Lock(const std::string &file) : m_dir(Fs::path(file + ".lock"))
    {
        std::error_code ec;
        const auto made = std::filesystem::last_write_time(m_dir, ec);
        if (!ec && std::filesystem::file_time_type::clock::now() - made > std::chrono::hours(1)) std::filesystem::remove(m_dir, ec);
        std::string why;
        m_held = Fs::makeDirs(Fs::utf8(m_dir.parent_path()), &why) && std::filesystem::create_directory(m_dir, ec) && !ec;
    }
    ~Lock() { std::error_code ec; if (m_held) std::filesystem::remove(m_dir, ec); }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
    bool held() const { return m_held; }

private:
    std::filesystem::path m_dir;
    bool m_held = false;
};

} // namespace

// ---- one run --------------------------------------------------------------------------------------------------------------

struct KeyRotation::Run {
    World &w;
    const Json *machines;         // nullptr: not known
    const bool act;
    RotationRecord rec;
    Status s = {};
    PolicyPublisher to = {rec.destination, w.token};
    std::string published = {};   // keys.json as it is there
    KeyFile file = {};

    bool step();                  // true when it did something and there may be more
    bool idle(const SavedKey &signer);
    bool create(const SavedKey &signer);
    bool introduce(const KeyChain &chain, const SavedKey &signer, const SavedKey &next);
    bool awaitTrust(const KeyChain &chain, const SavedKey &signer, const SavedKey &next);
    bool switchOver(const KeyChain &chain, const SavedKey &next);
    bool confirm(const KeyChain &chain, const SavedKey &signer);
    bool retire(const KeyChain &chain, const SavedKey &signer, const std::vector<std::string> &manifests);

    bool stuck(std::string why) { s.stage = Stage::Stuck; s.problem = std::move(why); return false; }
    void at(const std::string &what) const { if (w.at) w.at(what); }
    std::string nowText() const { return Time::toIso(w.now()); }
    bool save() { std::string why; return rec.write(w.recordFile, &why) || stuck("The record of key changes can't be written: " + why); }
    bool secret(const std::string &key, std::string *out);
    bool backUp();
    bool readKeyFile();
    bool publishChain(const KeyChain &chain, const std::string &message);
    bool readPolicy(const KeyChain &chain, PolicyFile *policy, std::string *signedWith);
    bool signPolicy(const PolicyFile &policy, const std::string &key);
    bool releases(const KeyChain &chain, const std::string &old, const PolicyFile &policy, std::vector<std::string> *keep);
    bool waits(std::vector<Holdup> holdups);
    static std::string signerOf(const KeyChain &chain, const std::string &document, const std::string &signature);
    static std::set<std::string> versionsIn(const Policy &p);
};

bool KeyRotation::Run::secret(const std::string &key, std::string *out)
{
    const auto k = w.ring.secretOf(key);
    if (!k.ok()) return stuck(k.error);
    *out = k.key;
    return true;
}

// Before anything is published: without the new key's only copy, nobody could update the machines any more.
bool KeyRotation::Run::backUp()
{
    if (KeyBackup::covers(w.ring, rec.recovery, rec.backup)) return true;
    const std::string why = KeyBackup::write(w.ring, rec.recovery, rec.backup);
    at("backed up");
    return why.empty() || stuck(why);
}

// ---- keys.json -----------------------------------------------------------------------------------------------------------

bool KeyRotation::Run::readKeyFile()
{
    const auto text = to.keyFile();
    if (!text) return stuck(text.error().message);
    published = *text;
    std::string why;
    const auto there = published.empty() ? std::optional(KeyFile()) : KeyFile::parse(published, &why);
    if (!there) return stuck("The published keys can't be read: " + why);
    file = *there;
    if (rec.chain.empty()) return true;
    const auto kept = KeyFile::parse(rec.chain, &why);
    if (!kept || kept->chains().size() != 1) return stuck("The record of key changes is damaged.");
    const KeyChain &ours = kept->chains().front();
    const KeyChain *theirs = file.find(ours.root());
    if (theirs && theirs->continues(ours)) return true;
    if (theirs && !ours.continues(*theirs)) return stuck("Another computer changed the keys in another way. Find out who did before anything else is signed.");
    // Saved here but not published, or somebody put an older file back.
    if (why = file.put(ours); !why.empty()) return stuck(why);
    if (!act) return true;
    if (why = to.publishKeyFile(published, file.dump(), "keys: publish them again"); !why.empty()) return stuck(why);
    published = file.dump();
    s.done.push_back("Published the keys again");
    return true;
}

bool KeyRotation::Run::publishChain(const KeyChain &chain, const std::string &message)
{
    KeyFile alone, all = file;
    std::string why = alone.put(chain);
    if (why.empty()) why = all.put(chain);
    if (why.empty() && all.dump().size() > KeyFile::kMaxBytes) why = "The record of keys has become too large for machines to read.";
    if (!why.empty()) return stuck(why);
    rec.chain = alone.dump();
    if (!save()) return false;
    at("chain saved");
    if (why = to.publishKeyFile(published, all.dump(), message); !why.empty()) return stuck(why);
    at("chain published");
    return true;
}

// ---- the policy ------------------------------------------------------------------------------------------------------------

std::string KeyRotation::Run::signerOf(const KeyChain &chain, const std::string &document, const std::string &signature)
{
    for (const std::string &k : chain.valid()) if (SignedDocument::verify(document, signature, Crypto::toBase64(k)).empty()) return k;
    return {};
}

// Only a policy that one of the two keys signed is ever signed again: anybody may have written to that place.
bool KeyRotation::Run::readPolicy(const KeyChain &chain, PolicyFile *policy, std::string *signedWith)
{
    const auto there = to.current();
    if (!there) return stuck(there.error().message);
    if (there->json.empty()) return stuck("No policy is published yet.");
    *policy = *there;
    *signedWith = signerOf(chain, there->json, there->signature);
    return !signedWith->empty() || stuck("The published policy is not signed with your key.");
}

bool KeyRotation::Run::signPolicy(const PolicyFile &policy, const std::string &key)
{
    std::string k, why;
    if (!secret(key, &k)) return false;
    auto editor = publish::PolicyEditor::parse(policy.json);
    if (!editor) { base::Secret::wipe(k); return stuck(editor.error().message); }
    const auto made = editor->finish(k, &why, w.now());
    base::Secret::wipe(k);
    if (!made) return stuck(why);
    const auto out = to.publish({made->json, made->signature}, Crypto::toBase64(key), "policy: serial " + std::to_string(made->serial) + ", signed with the new key");
    if (!out.why.empty()) return stuck(out.why);
    at("policy published");
    rec.serial = made->serial;
    s.done.push_back("Signed the policy with the new key " + shortOf(key));
    return true;
}

// ---- the steps ---------------------------------------------------------------------------------------------------------------

bool KeyRotation::Run::step()
{
    s.holdups.clear();
    s.problem.clear();
    if (!rec.on) { s.stage = Stage::Off; return false; }
    std::string why;
    w.ring.all(&why);
    if (!why.empty()) return stuck(why);
    const auto signer = w.ring.signer(Role::Releases), next = w.ring.next();
    if (!signer) return stuck("No signing key is saved on this computer.");
    if (!readKeyFile()) return false;
    const KeyChain *found = file.find(signer->publicKey);
    const KeyChain chain = found ? *found : KeyChain(signer->publicKey);
    if (!chain.isValid(signer->publicKey)) return stuck("The key saved here is retired: another computer changed it. Save the new one here.");
    if (next && chain.isValid(next->publicKey)) return awaitTrust(chain, *signer, *next);
    if (next && chain.knows(next->publicKey)) return stuck("The next key was retired already. Remove it here.");
    if (chain.valid().size() == 1) return next ? introduce(chain, *signer, *next) : idle(*signer);
    if (!next && signer->publicKey == chain.valid().back()) return confirm(chain, *signer);
    return stuck("Machines were told about a next key that is not saved here. Restore it from the backup.");
}

bool KeyRotation::Run::idle(const SavedKey &signer)
{
    s.stage = Stage::Idle;
    const auto added = Time::parseIso(signer.added);
    const auto age = added ? std::chrono::duration_cast<std::chrono::days>(w.now() - *added).count() : 0;
    s.daysLeft = int(std::max<long long>(0, kDays - age));
    if (!act || (!rec.startNow && s.daysLeft > 0)) return false;
    return create(signer);
}

bool KeyRotation::Run::create(const SavedKey &signer)
{
    const KeyChain *found = file.find(signer.publicKey);
    PolicyFile policy;
    std::string by, why;
    if (!readPolicy(found ? *found : KeyChain(signer.publicKey), &policy, &by)) return false;
    auto pair = Crypto::generateKeyPair();
    const bool added = w.ring.addNext(pair.secretKey, signer.role, &why);
    base::Secret::wipe(pair.secretKey);
    if (!added) return stuck(why);
    at("created");
    s.done.push_back("Made a new signing key " + shortOf(pair.publicKey));
    return true;
}

bool KeyRotation::Run::introduce(const KeyChain &chain, const SavedKey &signer, const SavedKey &next)
{
    s.stage = Stage::Introducing;
    s.oldKey = signer.publicKey;
    s.newKey = next.publicKey;
    if (!act) return false;
    std::string a, b;
    if (!backUp() || !secret(signer.publicKey, &a) || !secret(next.publicKey, &b)) return false;
    const auto longer = publish::KeySteps::add(chain, a, b);
    base::Secret::wipe(a);
    base::Secret::wipe(b);
    if (!longer) return stuck(longer.error().message);
    rec.introduced = nowText();
    rec.startNow = false;
    rec.excused.clear();
    if (!publishChain(*longer, "keys: add " + shortOf(next.publicKey))) return false;
    s.done.push_back("Told the machines about the new key " + shortOf(next.publicKey));
    return true;
}

// Whether something still holds this step up that nobody excused.
bool KeyRotation::Run::waits(std::vector<Holdup> holdups)
{
    std::erase_if(holdups, [&](const Holdup &h) { return rec.excused.count(h.id) > 0; });
    s.holdups = std::move(holdups);
    return !s.holdups.empty();
}

bool KeyRotation::Run::awaitTrust(const KeyChain &chain, const SavedKey &signer, const SavedKey &next)
{
    s.stage = Stage::Introducing;
    s.since = rec.introduced;
    s.oldKey = signer.publicKey;
    s.newKey = next.publicKey;
    if (!machines) { s.problem = "Needs the list of machines of " + rec.server + "."; return false; }
    if (waits(Readiness::trusting(*machines, next.publicKey, signer.publicKey)) || !act) return false;
    return backUp() && switchOver(chain, next);
}

bool KeyRotation::Run::switchOver(const KeyChain &chain, const SavedKey &next)
{
    PolicyFile policy;
    std::string by, why;
    if (!readPolicy(chain, &policy, &by)) return false;
    if (by == next.publicKey) rec.serial = PolicyPublisher::serial(policy);   // it stopped right after that
    else if (!signPolicy(policy, next.publicKey)) return false;
    rec.switched = nowText();
    rec.excused.clear();
    if (!save()) return false;
    at("switch saved");
    if (!w.ring.activateNext(&why)) return stuck(why);
    at("switched");
    s.done.push_back("The new key " + shortOf(next.publicKey) + " signs from now on");
    return backUp();
}

bool KeyRotation::Run::confirm(const KeyChain &chain, const SavedKey &signer)
{
    const std::string old = chain.valid().front();
    s.stage = Stage::Confirming;
    s.since = rec.switched;
    s.oldKey = old;
    s.newKey = signer.publicKey;
    if (act && !backUp()) return false;
    PolicyFile policy;
    std::string by;
    if (!readPolicy(chain, &policy, &by)) return false;
    if (by == old) {   // another computer still signs with the old key
        if (!act) { s.problem = "The published policy is signed with the old key again."; return false; }
        return signPolicy(policy, signer.publicKey) && save();
    }
    if (rec.serial <= 0) rec.serial = PolicyPublisher::serial(policy);
    if (!machines) { s.problem = "Needs the list of machines of " + rec.server + "."; return false; }
    std::vector<Holdup> holdups = Readiness::accepted(*machines, signer.publicKey, old, rec.serial);
    if (rec.silent) holdups.push_back({"silent", "Machines that send no reports", "Nobody can see whether they know the new key"});
    std::vector<std::string> keep;
    return !waits(std::move(holdups)) && releases(chain, old, policy, &keep) && act && retire(chain, signer, keep);
}

std::set<std::string> KeyRotation::Run::versionsIn(const Policy &p)
{
    std::set<std::string> out;
    for (const auto &[name, product] : p.products) {
        const auto want = [&, &product = product, &name = name](const base::Version &v) { if (!product.isRecalled(v)) out.insert(name + " " + v.withoutBuild().toString()); };
        for (const auto &[channel, t] : product.channels) {
            want(t.version);
            if (t.previous) want(*t.previous);
            if (t.next) want(*t.next);
        }
        for (const auto &[who, v] : product.pins) want(v);
        for (const auto &[platform, channels] : product.platformOverrides) for (const auto &[channel, v] : channels) want(v);
    }
    return out;
}

// The releases of the old key that stay good. One that the policy names and that was not found would stop installing.
bool KeyRotation::Run::releases(const KeyChain &chain, const std::string &old, const PolicyFile &policy, std::vector<std::string> *keep)
{
    const auto all = ReleaseList::all(rec.destination, rec.repos, w.token);
    if (!all) return stuck("The releases can't be read: " + all.error().message);
    const auto wanted = Policy::fromJson(policy.json);
    if (!wanted) return stuck("The published policy can't be read.");
    std::set<std::string> missing = versionsIn(*wanted), hashes;
    for (const ReleaseList::Entry &e : *all) {
        const std::string hash = Crypto::sha256Hex(e.manifest), by = signerOf(chain, e.manifest, e.signature);
        const bool kept = by.empty() && std::any_of(chain.known().begin(), chain.known().end(), [&](const std::string &k) { return chain.keeps(k, hash); });
        if (by.empty() && !kept) continue;
        if (by == old) hashes.insert(hash);
        if (const auto m = Manifest::fromJson(e.manifest, nullptr)) missing.erase(m->product + " " + m->version.withoutBuild().toString());
    }
    std::vector<Holdup> holdups;
    for (const std::string &m : missing) holdups.push_back({"release:" + m, m, "The policy names it, but its release was not found"});
    if (waits(std::move(holdups))) return false;
    if (hashes.size() > KeyChain::kMaxManifests) return stuck("There are too many old releases to list. Remove some first.");
    keep->assign(hashes.begin(), hashes.end());
    return true;
}

bool KeyRotation::Run::retire(const KeyChain &chain, const SavedKey &signer, const std::vector<std::string> &manifests)
{
    const std::string old = chain.valid().front();
    std::string k;
    if (!secret(signer.publicKey, &k)) return false;
    const auto longer = publish::KeySteps::retire(chain, k, old, manifests);
    base::Secret::wipe(k);
    if (!longer) return stuck(longer.error().message);
    rec.finished = nowText();
    rec.current = Crypto::toBase64(signer.publicKey);
    rec.introduced.clear();
    rec.switched.clear();
    rec.serial = 0;
    rec.startNow = false;
    rec.excused.clear();
    if (!publishChain(*longer, "keys: retire " + shortOf(old))) return false;
    s.done.push_back("Retired the old key " + shortOf(old));
    return true;
}

// ---- from outside ------------------------------------------------------------------------------------------------------------

Status KeyRotation::run(const std::optional<Fleet> &fleet, bool act)
{
    Status out;
    std::optional<Lock> lock;
    if (act) lock.emplace(m_w.recordFile);
    if (act && !lock->held()) act = false;   // another program is at it; what it does shows next time
    std::string why;
    const auto rec = RotationRecord::read(m_w.recordFile, &why);
    if (!rec) { out.stage = Stage::Stuck; out.problem = why; return out; }
    const bool ours = fleet && rollout::Plan::canonicalServer(fleet->server) == rec->server;
    Run r{m_w, ours ? &fleet->machines : nullptr, act, *rec};
    for (int most = 8; most > 0 && r.step(); --most) {}
    return r.s;
}

std::string KeyRotation::change(const std::function<std::string(RotationRecord &)> &edit)
{
    const Lock lock(m_w.recordFile);
    if (!lock.held()) return "Another program is changing the keys right now. Try again in a minute.";
    std::string why;
    auto rec = RotationRecord::read(m_w.recordFile, &why);
    if (!rec) return why;
    if (const std::string no = edit(*rec); !no.empty()) return no;
    return rec->write(m_w.recordFile, &why) ? std::string() : why;
}

std::string KeyRotation::setUp(const Setup &s)
{
    if (const std::string bad = s.destination.problem(); !bad.empty()) return bad;
    if (s.destination.kind == publish::Destination::Kind::None) return "Choose first where policies are published.";
    if (!m_w.ring.signer(Role::Releases)) return "No signing key is saved on this computer.";
    if (!m_w.ring.lasting()) return "This computer has no secret store, so no key can be kept.";
    const std::string server = rollout::Plan::canonicalServer(s.server);
    if (server.empty()) return "Connect to the fleet server first.";
    if (!Fs::isAbsolute(s.backup)) return "Choose a file for the backup.";
    return change([&](RotationRecord &r) -> std::string {
        if (const std::string why = KeyBackup::write(m_w.ring, s.recoveryKey, s.backup); !why.empty()) return why;
        r.on = true;
        r.server = server;
        r.recovery = s.recoveryKey;
        r.backup = s.backup;
        r.destination = s.destination;
        r.repos = s.repos;
        r.silent = s.silent;
        std::string why;
        return RotationRecord::parse(r.dump(), &why) ? std::string() : why;
    });
}

std::string KeyRotation::moveTo(const publish::Destination &to)
{
    return change([&](RotationRecord &r) -> std::string {
        if (r.on && to.kind == publish::Destination::Kind::None) return "The signing key can only be changed while policies are published from here.";
        r.destination = to;
        return {};
    });
}

std::string KeyRotation::turnOff()
{
    return change([&](RotationRecord &r) -> std::string {
        if (m_w.ring.next() || !r.introduced.empty() || !r.switched.empty()) return "Two keys are in use. Let this change finish first.";
        r.on = false;
        return {};
    });
}

std::string KeyRotation::startNow()
{
    return change([](RotationRecord &r) -> std::string {
        if (!r.on) return "Set it up first.";
        if (!r.introduced.empty()) return "Two keys are in use already.";
        r.startNow = true;
        return {};
    });
}

std::string KeyRotation::excuse(const std::vector<std::string> &ids)
{
    return change([&](RotationRecord &r) -> std::string { if (!r.on) return "Set it up first."; r.excused.insert(ids.begin(), ids.end()); return {}; });
}

} // namespace updraft::rotation

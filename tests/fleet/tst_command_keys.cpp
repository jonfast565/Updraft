// Operators' keys and commands two people sign: the key list, who signed, the envelope, every way of tampering with it,
// and what the second person is shown.
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandReview.h"

#include "Operators.h"
#include "Test.h"

#include <algorithm>
#include <functional>
#include <map>

using namespace updraft;
using namespace updraft::fleet;
using base::Json;
using test::Operator;
using test::Operators;

namespace {

const std::string kMe = "00112233aabbccdd";

struct People {
    Operator alex{"Alex from IT", {"run-script", "install", "job"}}, sam{"Sam", {"run-script", "install"}}, kim{"Kim", {"check-now"}},
        lee{"", {"run-script"}}, stranger{"Stranger", {"run-script"}};
    CommandKeys keys = Operators::keys({&alex, &sam, &kim, &lee}, {"run-script"});
    CommandContext ctx{kMe, {"lab"}, base::Time::now(), 0, 0};

    VerifiedCommand verify(const std::string &envelope) const { return CommandVerifier::verify(envelope, keys, ctx); }
    std::string code(const std::string &envelope) const
    {
        const auto v = verify(envelope);
        return v.command ? "accepted" : v.code.empty() ? v.error : v.code;
    }
};

std::string readError(const Json &config)
{
    std::string why;
    return CommandKeys::read(config, &why) ? std::string() : why;
}

bool has(const std::string &text, const std::string &part) { return base::Text::contains(text, part); }

} // namespace

class TstCommandKeys {
public:
    void aGoodListIsRead()
    {
        const People p;
        UPDRAFT_COMPARE(p.keys.keys().size(), std::size_t(4));
        REQUIRE(p.keys.needsCosign(CommandAction::RunScript));
        REQUIRE(!p.keys.needsCosign(CommandAction::Install));
        REQUIRE(p.keys.find(p.alex.fingerprint())->allows(CommandAction::Job));
        REQUIRE(!p.keys.find(p.sam.fingerprint())->allows(CommandAction::Job));
        REQUIRE(!p.keys.find(p.stranger.fingerprint()));
        UPDRAFT_COMPARE(p.keys.signer(p.lee.fingerprint()).name(), "key " + p.lee.fingerprint().substr(0, 16));
        const auto none = CommandKeys::read(Json(Json::Object{}), nullptr);
        REQUIRE((none && none->empty()));
    }

    // A mistake never falls back to the single publisher key: present and wrong is an error, whatever its type.
    void aBadListIsRefusedAsAWhole()
    {
        const Operator a("Alex", {"run-script"}), b("Sam", {"run-script"}), c("Kim", {"install"});
        const auto with = [](const Json &keys, const Json &cosign = Json(Json::Array{})) { return Json().set("command_keys", keys).set("require_cosign", cosign); };
        const auto list = [](std::vector<Json> entries) { return Json(Json::Array(std::move(entries))); };
        const auto actions = [](std::vector<Json> names) { return Json(Json::Array(std::move(names))); };
        for (const Json &wrong : {Json(), Json("x"), Json(Json::Object{}), Json(true), Json(1)}) {
            REQUIRE(has(readError(with(wrong)), "must be a list"));
            REQUIRE(has(readError(with(list({a.entry(), b.entry()}), wrong)), "must be a list"));
        }
        REQUIRE(has(readError(with(list({}))), "is empty"));
        REQUIRE(has(readError(with(list({"key"}))), "must be an object"));
        REQUIRE(has(readError(with(list({a.entry().set("action", "install")}))), "unknown field 'action'"));
        REQUIRE(has(readError(with(list({a.entry().set("key", "abc")}))), "base64 Ed25519"));
        REQUIRE(has(readError(with(list({a.entry().set("key", Json())}))), "base64 Ed25519"));
        REQUIRE(has(readError(with(list({a.entry().set("actions", actions({}))}))), "could sign nothing"));
        REQUIRE(has(readError(with(list({a.entry().set("actions", Json())}))), "must be a list"));
        REQUIRE(has(readError(with(list({a.entry().set("actions", actions({"*"}))}))), "unknown action"));
        REQUIRE(has(readError(with(list({a.entry().set("actions", actions({"run-script", "run-script"}))}))), "twice"));
        REQUIRE(has(readError(with(list({a.entry().set("actions", actions({7}))}))), "unknown action"));
        // the same key in another spelling (base64 is read past white space and without padding)
        const std::string text = a.publicBase64();
        REQUIRE(has(readError(with(list({a.entry(), b.entry().set("key", " " + text.substr(0, text.find('=')) + "\n")}))), "already in the list"));
        // an action that needs two and can never get them
        REQUIRE(has(readError(with(list({a.entry(), c.entry()}), actions({"run-script"}))), "needs two keys"));
        REQUIRE(has(readError(Json().set("require_cosign", actions({"run-script"}))), "needs two keys"));
        REQUIRE(has(readError(with(list({a.entry(), c.entry()}), actions({"desktop"}))), "can't wait"));
        REQUIRE(has(readError(with(list({a.entry(), b.entry()}), actions({"run-script", "run-script"}))), "twice"));
        REQUIRE(has(readError(with(list({a.entry(), b.entry()}), actions({"run-scripts"}))), "unknown action"));
        UPDRAFT_COMPARE(readError(with(list({a.entry(), b.entry()}), actions({"run-script"}))), std::string());
        Json many = Json::Array{};
        for (int i = 0; i < 65; ++i) many.push(Operator("", {"install"}).entry());
        REQUIRE(has(readError(with(many)), "at most 64"));
    }

    void labelsMustBeWhatTheyLookLike()
    {
        REQUIRE(SignerLabel::valid("Alex from IT"));
        REQUIRE(SignerLabel::valid("Zo\u00eb"));
        REQUIRE(SignerLabel::valid("\u5c71\u7530 \u592a\u90ce"));
        REQUIRE(SignerLabel::valid(std::string(60, 'a')));
        const std::vector<std::string> bad = {"", std::string(61, 'a'), " Alex", "Alex ", "Al\nex", "Al\tex", std::string("Al\0ex", 5), "Al\x7f" "ex", "Al\u0085ex",
            "Alex\u202etI morf", "Al\u200bex", "Al\u200dex", "Al\u2066ex", "Al\u061cex", "Al\u2028ex", "Al\ufeffex", "Al\u00adex", "Al\u2800ex", "Al\u3164ex", "Al\ufe0fex",
            "Al\U000E0041ex", "Al\xff" "ex", "Al\ufffdex", "\u00a0Alex"};
        for (const std::string &b : bad) CHECK_MESSAGE(!SignerLabel::valid(b), SignerLabel::revealed(b));
        const Operator a("Alex from IT", {"install"});
        for (const char *same : {"alex from it", "ALEX FROM IT", "Alex\u00a0from IT", "Alex  from IT", "Alex\u2003from\u3000IT", "Alex from IT"}) {
            const Operator b(same, {"install"});
            CHECK_MESSAGE(has(readError(Operators::config({&a, &b})), "looks the same"), same);
        }
        const Operator z1("Zo\u00eb", {"install"}), z2("Zoe\u0308", {"install"}), n1("", {"install"}), n2("", {"install"}), other("Alexfrom IT", {"install"});
        REQUIRE(has(readError(Operators::config({&z1, &z2})), "looks the same"));
        UPDRAFT_COMPARE(readError(Operators::config({&a, &other, &n1, &n2})), std::string());   // no label is no clash
        REQUIRE(has(readError(Json().set("command_keys", Json(Json::Array{a.entry().set("label", 5)}))), ".label"));
        UPDRAFT_COMPARE(SignerLabel::revealed("rm\u202e x\r\n\ty\u200b"), std::string("rm<U+202E> x<U+000D>\n\ty<U+200B>"));
    }

    void signersAreDescribedInWords()
    {
        const std::string fp(64, 'a');
        const Signer alex{fp, "Alex from IT"}, sam{fp, "Sam"}, bare{"0123456789abcdef" + std::string(48, 'f'), ""};
        UPDRAFT_COMPARE((SignedBy{true, {alex}}.describe()), std::string("Alex from IT"));
        UPDRAFT_COMPARE((SignedBy{true, {alex, sam}}.describe()), std::string("Alex from IT and Sam"));
        UPDRAFT_COMPARE((SignedBy{true, {alex, sam, bare}}.describe()), std::string("Alex from IT, Sam and key 0123456789abcdef"));
        UPDRAFT_COMPARE((SignedBy{true, {bare}}.describe()), std::string("key 0123456789abcdef"));
        UPDRAFT_COMPARE((SignedBy{false, {bare}}.describe()), std::string("an administrator of this fleet"));
        UPDRAFT_COMPARE((SignedBy{true, {}}.describe()), std::string("an unknown signer"));
        UPDRAFT_COMPARE(SignedBy{}.describe(), std::string("an unknown signer"));
    }

    void whoSignedIsPartOfTheResult()
    {
        const People p;
        const auto two = p.verify(Operators::envelope(Operators::script(5, kMe), {&p.sam, &p.alex}));
        REQUIRE_MESSAGE(two.command, two.error);
        REQUIRE(two.signedBy.listed);
        UPDRAFT_COMPARE(two.signedBy.describe(), std::string("Alex from IT and Sam"));   // the list's order, not the envelope's
        UPDRAFT_COMPARE(two.signedBy.signers[0].fingerprint, p.alex.fingerprint());

        Command one = Operators::script(6, kMe);
        one.action = CommandAction::CheckNow;
        const auto single = p.verify(CommandSigner::sign(one, p.kim.pair.secretKey));
        REQUIRE_MESSAGE(single.command, single.error);
        UPDRAFT_COMPARE(single.signedBy.describe(), std::string("Kim"));

        const auto publisher = CommandVerifier::verify(CommandSigner::sign(Operators::script(7, kMe), p.alex.pair.secretKey), p.alex.publicBase64(), p.ctx);
        REQUIRE_MESSAGE(publisher.command, publisher.error);
        UPDRAFT_COMPARE(publisher.signedBy.describe(), std::string("an administrator of this fleet"));
        UPDRAFT_COMPARE(publisher.signedBy.signers[0].fingerprint, p.alex.fingerprint());
        UPDRAFT_COMPARE(publisher.signedBy.signers[0].label, std::string());
    }

    void everyTamperedEnvelopeIsRefused()
    {
        const People p;
        const Command c = Operators::script(5, kMe);
        const std::string good = Operators::envelope(c, {&p.alex, &p.sam});
        UPDRAFT_COMPARE(p.code(good), std::string("accepted"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, {&p.sam, &p.alex})), std::string("accepted"));   // order means nothing
        const auto edit = [&](const std::function<void(CommandEnvelope &)> &change) {
            CommandEnvelope e = *CommandEnvelope::parse(good);
            change(e);
            return p.code(e.dump());
        };
        // stripped to one signature, in either form
        UPDRAFT_COMPARE(edit([](CommandEnvelope &e) { e.signatures.pop_back(); }), std::string("cosign-missing"));
        for (const std::size_t i : {0, 1}) UPDRAFT_COMPARE(p.code(Operators::stripped(good, i)), std::string("cosign-missing"));
        // one key twice: the same signature copied, under its own or the other's name
        UPDRAFT_COMPARE(edit([](CommandEnvelope &e) { e.signatures[1] = e.signatures[0]; }), std::string("cosign-missing"));
        UPDRAFT_COMPARE(edit([](CommandEnvelope &e) { e.signatures[1].signature = e.signatures[0].signature; }), std::string("bad-signature"));
        // swapped: each signature under the other's name
        UPDRAFT_COMPARE(edit([](CommandEnvelope &e) { std::swap(e.signatures[0].signature, e.signatures[1].signature); }), std::string("bad-signature"));
        // keys that are not in the list, or may not sign this
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, {&p.alex, &p.stranger})), std::string("unknown-key"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, {&p.stranger, &p.stranger})), std::string("unknown-key"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, {&p.alex, &p.kim})), std::string("key-not-allowed"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, {&p.kim})), std::string("key-not-allowed"));
        // junk beside two good signatures changes nothing
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, {&p.stranger, &p.alex, &p.kim, &p.sam})), std::string("accepted"));
        // a changed payload: both signatures fail, and nothing in it is believed
        const auto changed = [&] {
            CommandEnvelope e = *CommandEnvelope::parse(good);
            e.payload.replace(e.payload.find("echo hi"), 7, "echo no");
            return p.verify(e.dump());
        }();
        UPDRAFT_COMPARE(changed.code, std::string("bad-signature"));
        UPDRAFT_COMPARE(changed.refusedId, std::string());
        // the second person signed something else
        CommandEnvelope other = *CommandEnvelope::parse(good);
        other.signatures[1] = CommandEnvelope::parse(Operators::envelope(Operators::script(5, kMe, "echo bye\n"), {&p.sam}))->signatures[0];
        UPDRAFT_COMPARE(p.code(other.dump()), std::string("bad-signature"));
        // two signatures put around a command made for one
        const std::string v1 = CommandCodec::encode(c);
        UPDRAFT_COMPARE(p.code(Operators::envelopeOf(v1, {&p.alex, &p.sam})), std::string("bad-signature"));
        UPDRAFT_COMPARE(p.code(CommandSigner::sign(c, p.alex.pair.secretKey)), std::string("cosign-missing"));
    }

    // With no key list the machine trusts one key, and a command made for two is refused in every form.
    void aSingleKeyMachineNeverTakesACommandMadeForTwo()
    {
        const People p;
        const std::string both = Operators::envelope(Operators::script(5, kMe), {&p.alex, &p.sam});
        for (const std::string &e : {both, Operators::stripped(both, 0), Operators::envelope(Operators::script(5, kMe), {&p.alex})})
            REQUIRE(!CommandVerifier::verify(e, p.alex.publicBase64(), p.ctx).command);
        REQUIRE(CommandSigner::sign([] { Command c = Operators::script(5, kMe); c.cosign = true; return c; }(), p.alex.pair.secretKey).empty());
        REQUIRE(!CommandVerifier::verify(both, CommandKeys{}, p.ctx).command);   // an empty list accepts nothing
    }

    void envelopesOfTheTwoFormsAreNeverMixed()
    {
        const People p;
        const Json good = *Json::parse(Operators::envelope(Operators::script(5, kMe), {&p.alex, &p.sam}));
        const auto parses = [](const Json &j) { return CommandEnvelope::parse(j.dump()).has_value(); };
        REQUIRE(parses(good));
        UPDRAFT_COMPARE(CommandEnvelope::parse(good.dump())->dump(), good.dump());
        const Json sig = good["signatures"][0];
        REQUIRE(!parses(Json(good).set("signature", sig["signature"])));
        REQUIRE(!parses(Json(good).set("extra", 1)));
        for (const Json &bad : {Json(), Json("x"), Json(Json::Array{}), Json(Json::Array{sig, sig, sig, sig, sig}), Json(Json::Array{sig, Json(sig).set("note", "x")}),
                                Json(Json::Array{Json(sig).set("key", "abc")}), Json(Json::Array{Json(sig).set("signature", "abc")}), Json(Json::Array{Json(sig["signature"])})})
            REQUIRE(!parses(Json(good).set("signatures", bad)));
    }

    // The two kinds of command count their serials apart, each strictly upwards, and the kind is in the signed bytes.
    void serialsAreCountedApart()
    {
        People p;
        const std::string waiting = Operators::envelope(Operators::script(5, kMe), {&p.alex, &p.sam});
        Command single = Operators::script(9, kMe);
        single.action = CommandAction::Install;
        single.product = "acme";
        single.version = "1.0.0";
        const std::string later = CommandSigner::sign(single, p.alex.pair.secretKey);
        p.ctx.lastSerial = 100;   // later single commands ran during the wait
        UPDRAFT_COMPARE(p.code(waiting), std::string("accepted"));
        UPDRAFT_COMPARE(p.code(later), std::string("command serial already seen"));
        p.ctx.lastSerial = 0;
        p.ctx.lastCosignedSerial = 5;
        UPDRAFT_COMPARE(p.code(waiting), std::string("command serial already seen"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(Operators::script(5, kMe), {&p.alex, &p.lee})), std::string("command serial already seen"));   // another pair, same command
        UPDRAFT_COMPARE(p.code(later), std::string("accepted"));
        // one key cannot use up the serials
        Command far = Operators::script(std::int64_t(1) << 53, kMe);
        far.action = CommandAction::CheckNow;
        UPDRAFT_COMPARE(p.code(CommandSigner::sign(far, p.kim.pair.secretKey)), std::string("serial-ahead"));
    }

    void expiryAndTargetStillHold()
    {
        People p;
        const std::string both = Operators::envelope(Operators::script(5, kMe), {&p.alex, &p.sam});
        p.ctx.now += std::chrono::hours(2);
        UPDRAFT_COMPARE(p.code(both), std::string("command expired"));
        p.ctx.now = base::Time::now();
        p.ctx.machineId = "ffffffffffffffff";
        const auto v = p.verify(both);
        REQUIRE((v.notForThisMachine && !v.command && v.code.empty()));
        REQUIRE(p.verify(Operators::envelope(Operators::script(5, kMe), {&p.alex})).notForThisMachine);   // someone else's refusal is not ours to report
    }

    // ---- the second person ------------------------------------------------------------------------------------------

    void theReviewShowsWhatIsSigned()
    {
        const People p;
        Command c = Operators::script(5, kMe, "rm -rf /tmp/x\necho \u202edone\n");
        c.script.args = {"--force"};
        c.script.checks = {{"gone", ScriptCheck::Kind::Program, "/bin/test", {"!", "-e", "/tmp/x"}}};
        c.hostGroups = {"lab"};
        std::string why;
        const auto r = CommandReview::open(Operators::envelope(c, {&p.alex}), p.keys, &why);
        REQUIRE_MESSAGE(r, why);
        REQUIRE((r->first() == CommandReview::First::Verified));
        UPDRAFT_COMPARE(r->firstText(), std::string("Alex from IT"));
        std::map<std::string, std::string> facts;
        for (const auto &f : r->facts()) facts[f.name] = f.value;
        UPDRAFT_COMPARE(facts["Action"], std::string("run-script"));
        UPDRAFT_COMPARE(facts["Targets"], "Group lab; Machine " + kMe);
        UPDRAFT_COMPARE(facts["Valid until"], base::Time::toIso(c.expires));
        UPDRAFT_COMPARE(facts["script.args[0]"], std::string("--force"));
        UPDRAFT_COMPARE(facts["script.checks[0].value"], std::string("/bin/test"));
        UPDRAFT_COMPARE(facts["script.checks[0].args[2]"], std::string("/tmp/x"));
        UPDRAFT_COMPARE(r->texts().size(), std::size_t(1));
        UPDRAFT_COMPARE(r->texts()[0].value, std::string("rm -rf /tmp/x\necho <U+202E>done\n"));
        UPDRAFT_COMPARE(r->problem(base::Time::now()), std::string());
    }

    void approvingSignsTheSameBytes()
    {
        const People p;
        const auto now = base::Time::now();
        const std::string first = Operators::envelope(Operators::script(5, kMe), {&p.alex});
        const auto r = CommandReview::open(first, p.keys, nullptr);
        const auto ok = r->approve(p.sam.pair.secretKey, now);
        REQUIRE_MESSAGE(!ok.body.empty(), ok.error);
        const Json body = *Json::parse(ok.body);
        CommandEnvelope e = *CommandEnvelope::parse(first);
        e.signatures.push_back({body["key"].asString(), *base::Crypto::fromBase64(body["signature"].asString(), 64)});
        UPDRAFT_COMPARE(p.code(e.dump()), std::string("accepted"));
        REQUIRE(has(r->approve(p.alex.pair.secretKey, now).error, "signed it first"));
        REQUIRE(has(r->approve(p.kim.pair.secretKey, now).error, "Kim may not sign run-script"));
        REQUIRE(has(r->approve(p.stranger.pair.secretKey, now).error, "not in the keys file"));
        REQUIRE(has(r->approve("short", now).error, "Couldn't sign"));
        REQUIRE(has(r->approve(p.sam.pair.secretKey, now + std::chrono::hours(2)).error, "expired"));
    }

    void whatCannotBeCheckedCannotBeApproved()
    {
        const People p;
        const auto now = base::Time::now();
        const Command c = Operators::script(5, kMe);
        const auto problem = [&](const std::string &env) { const auto r = CommandReview::open(env, p.keys, nullptr); return r ? r->problem(now) : "unreadable"; };
        const auto unknown = CommandReview::open(Operators::envelope(c, {&p.stranger}), p.keys, nullptr);
        UPDRAFT_COMPARE(unknown->firstText(), "unknown key " + p.stranger.fingerprint().substr(0, 16));
        REQUIRE(has(unknown->problem(now), "unknown key"));
        REQUIRE(unknown->approve(p.sam.pair.secretKey, now).body.empty());
        CommandEnvelope forged = *CommandEnvelope::parse(Operators::envelope(c, {&p.stranger}));
        forged.signatures[0].key = p.alex.fingerprint();
        REQUIRE(has(problem(forged.dump()), "not genuine"));
        REQUIRE(has(problem(Operators::envelope(c, {&p.kim})), "may not sign"));
        // a field the codec reads past must not slip by the second person
        Command two = c;
        two.cosign = true;
        const std::string hidden = Json::parse(CommandCodec::encode(two))->set("note", "x").dump();
        REQUIRE(has(problem(Operators::envelopeOf(hidden, {&p.alex})), "cannot show"));
        UPDRAFT_COMPARE(problem(CommandSigner::sign(c, p.alex.pair.secretKey)), std::string("unreadable"));
        UPDRAFT_COMPARE(problem(Operators::envelopeOf(CommandCodec::encode(c), {&p.alex})), std::string("unreadable"));
    }

    void approvingTheNewerOfTwoIsPointedOut()
    {
        const People p;
        Json list = Json::Array{};
        Command other = Operators::script(6, "ffffffffffffffff"), group = Operators::script(8, kMe);
        group.machines.clear();
        group.hostGroups = {"lab"};
        for (const Command &c : {group, Operators::script(5, kMe), other, Operators::script(7, kMe)})
            list.push(Json().set("envelope", *Json::parse(Operators::envelope(c, {&p.alex}))));
        list.push(Json().set("envelope", "junk"));
        int unreadable = 0;
        const auto all = CommandReview::openAll(Json().set("pending", std::move(list)), p.keys, &unreadable);
        UPDRAFT_COMPARE(all.size(), std::size_t(4));
        UPDRAFT_COMPARE(unreadable, 1);
        UPDRAFT_COMPARE(all[0].command().id, std::string("cmd-5"));   // oldest first
        REQUIRE(all[0].overtakes(all).empty());
        REQUIRE(all[1].overtakes(all).empty());                        // another machine
        REQUIRE((all[2].overtakes(all) == std::vector<std::string>{"cmd-5"}));
        REQUIRE((all[3].overtakes(all) == std::vector<std::string>{"cmd-5", "cmd-6", "cmd-7"}));
    }

    void theBuilderMakesCommandsForTwo()
    {
        CommandTarget everyone;
        everyone.all = true;
        const auto b = CommandBuilder::cosigned(CommandBuilder::build(CommandAction::CheckNow, "", "", everyone, false, base::Time::now(), 0));
        REQUIRE_MESSAGE(b.command, b.error);
        REQUIRE(b.command->cosign);
        REQUIRE(has(CommandCodec::encode(*b.command), "\"v\":2"));
        REQUIRE(CommandCodec::decode(CommandCodec::encode(*b.command))->cosign);
        REQUIRE(!CommandBuilder::cosigned(CommandBuilder::build(CommandAction::Install, "", "", everyone, false, base::Time::now(), 0)).command);
    }

    // Alex has a second key: the same rights, and still one person.
    void aKeyThatFollowedAnother()
    {
        const People p;
        const Operator next("", {});
        const auto now = [&](std::vector<std::string> valid) {
            return p.keys.followed([&, valid](const std::string &key) -> std::optional<CommandKeys::Line> {
                if (key != p.alex.pair.publicKey) return std::nullopt;
                return CommandKeys::Line{key, {key, next.pair.publicKey}, valid};
            });
        };
        const std::string a = p.alex.pair.publicKey, b = next.pair.publicKey;
        const CommandKeys both = now({a, b}), after = now({b});
        UPDRAFT_COMPARE(both.signer(next.fingerprint()).label, std::string("Alex from IT"));
        REQUIRE((both.find(next.fingerprint())->allows(CommandAction::Job) && !both.find(next.fingerprint())->allows(CommandAction::CheckNow)));
        REQUIRE((!after.find(p.alex.fingerprint()) && after.find(next.fingerprint())));

        const auto code = [&](const CommandKeys &keys, const std::vector<const Operator *> &by) {
            const auto v = CommandVerifier::verify(Operators::envelope(Operators::script(5, kMe, "echo\n", "sh"), by), keys, p.ctx);
            return v.command ? std::string("accepted") : v.code.empty() ? v.error : v.code;
        };
        REQUIRE(code(both, {&p.alex, &next}) != "accepted");   // one person can't be two
        UPDRAFT_COMPARE(code(both, {&next, &p.sam}), std::string("accepted"));
        UPDRAFT_COMPARE(code(both, {&p.alex, &p.sam}), std::string("accepted"));
        UPDRAFT_COMPARE(code(after, {&next, &p.sam}), std::string("accepted"));
        REQUIRE(code(after, {&p.alex, &p.sam}) != "accepted");

        // for a program that knows nothing of this: one entry each, the one that signed, and a list it takes
        const CommandKeys sent = both.onePerHolder({{next.fingerprint(), "Alex from IT"}});
        REQUIRE((sent.keys().size() == 4 && sent.find(next.fingerprint()) && !sent.find(p.alex.fingerprint())));
        std::string why;
        REQUIRE_MESSAGE(CommandKeys::read(sent.toJson(), &why), why);
    }

    // The owner listed both keys of one line, each with its own rights.
    void aLineTheOwnerListedTwice()
    {
        const Operator first("Alex", {"run-script", "install"}), second("Alex, new key", {"install"}), sam("Sam", {"run-script"});
        const CommandKeys keys = Operators::keys({&first, &second, &sam}, {"run-script"}).followed([&](const std::string &key) -> std::optional<CommandKeys::Line> {
            if (key == sam.pair.publicKey) return std::nullopt;
            return CommandKeys::Line{first.pair.publicKey, {first.pair.publicKey, second.pair.publicKey}, {first.pair.publicKey, second.pair.publicKey}};
        });
        UPDRAFT_COMPARE(keys.keys().size(), std::size_t(3));
        REQUIRE(!keys.find(second.fingerprint())->allows(CommandAction::RunScript));
        UPDRAFT_COMPARE(keys.find(first.fingerprint())->who(), keys.find(second.fingerprint())->who());
    }
};

UPDRAFT_CASE(TstCommandKeys, aKeyThatFollowedAnother)
UPDRAFT_CASE(TstCommandKeys, aLineTheOwnerListedTwice)
UPDRAFT_CASE(TstCommandKeys, aGoodListIsRead)
UPDRAFT_CASE(TstCommandKeys, aBadListIsRefusedAsAWhole)
UPDRAFT_CASE(TstCommandKeys, labelsMustBeWhatTheyLookLike)
UPDRAFT_CASE(TstCommandKeys, signersAreDescribedInWords)
UPDRAFT_CASE(TstCommandKeys, whoSignedIsPartOfTheResult)
UPDRAFT_CASE(TstCommandKeys, everyTamperedEnvelopeIsRefused)
UPDRAFT_CASE(TstCommandKeys, aSingleKeyMachineNeverTakesACommandMadeForTwo)
UPDRAFT_CASE(TstCommandKeys, envelopesOfTheTwoFormsAreNeverMixed)
UPDRAFT_CASE(TstCommandKeys, serialsAreCountedApart)
UPDRAFT_CASE(TstCommandKeys, expiryAndTargetStillHold)
UPDRAFT_CASE(TstCommandKeys, theReviewShowsWhatIsSigned)
UPDRAFT_CASE(TstCommandKeys, approvingSignsTheSameBytes)
UPDRAFT_CASE(TstCommandKeys, whatCannotBeCheckedCannotBeApproved)
UPDRAFT_CASE(TstCommandKeys, approvingTheNewerOfTwoIsPointedOut)
UPDRAFT_CASE(TstCommandKeys, theBuilderMakesCommandsForTwo)

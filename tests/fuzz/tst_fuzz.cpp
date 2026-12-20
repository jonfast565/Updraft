// Deterministic mutation fuzzing of every parser that consumes untrusted bytes: signed documents (manifest, policy),
// the agent config, UDS source, the .upkg archive reader/extractor, the SFX trailer, the setup command line and the
// servers' HTTP request parser.
// Fixed seeds keep failures reproducible; the properties are "never crash, never hang, never escape the sandbox,
// and any change to a signed document invalidates its signature".
#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtText.h"
#include "updraft/core/Crypto.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/tls_openssl/OpenSsl.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/package/Sfx.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Program.h"
#include "../support/TestUtil.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using updraft::test::readAll;
using updraft::test::writeFile;

#include "FuzzSupport.h"
#include "updraft/base/Redirect.h"
#include "updraft/ipc/Protocol.h"
#include "updraft/base/Url.h"

class TstFuzz : public QObject {
public:
    // Garbage and mutated TLS records never crash a server session and never come out as plaintext.
    void tlsSessionRefusesGarbage()
    {
        QTemporaryDir dir;
        const std::string cert = dir.filePath("c.pem").toStdString(), key = dir.filePath("k.pem").toStdString();
        std::string err;
        REQUIRE_MESSAGE(tls::OpenSsl::writeSelfSigned(cert, key, &err), err.c_str());
        const auto ctx = tls::OpenSsl::server(cert, key, &err);
        REQUIRE_MESSAGE(ctx, err.c_str());
        QRandomGenerator rng(0x7151);
        // the start of a TLS 1.2 ClientHello record: handshake (0x16), version 3.1, a length, ClientHello (0x01)
        const QByteArray seed = QByteArray::fromHex("160301004a010000460303") + QByteArray(32, '\x11') + QByteArray::fromHex("000004c02bc02f0100001900000014000f000000000a000400020017");
        for (int i = 0; i < kTextIters; ++i) {
            const auto s = ctx->accept();
            std::string plain, why;
            const QByteArray m = mutate(rng, seed);
            for (int at = 0; at < m.size(); at += 7) {   // in pieces, as a socket delivers it
                if (!s->receive(std::string_view(m.constData() + at, std::size_t(std::min<qsizetype>(7, m.size() - at))), &plain, &why)) break;
            }
            s->takeOutgoing();
            REQUIRE(plain.empty());
            std::string again;
            if (!why.empty()) REQUIRE(!s->receive("more", &again, &why));   // a failed session stays failed
        }
    }

    // A request is complete only with its whole declared body; bytes after it never change it; nothing else crashes.
    void httpRequestParserRefusesOrParsesWhole()
    {
        using P = http::RequestParser;
        QRandomGenerator rng(0x477D);
        const QByteArray seed = "POST /v1/report?product=a%20b HTTP/1.1\r\nHost: x\r\nAuthorization: Bearer t\r\n"
                                "Content-Length: 11\r\n\r\n{\"ok\":true}";
        http::Request r;
        UPDRAFT_COMPARE(P::parse(seed.toStdString(), 1024, &r), P::State::Complete);
        int complete = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const std::string m = mutate(rng, seed).toStdString();
            http::Request a, b;
            if (P::parse(m, 1024, &a) != P::State::Complete) continue;
            ++complete;
            UPDRAFT_COMPARE(a.body.size(), std::size_t(std::stoull(a.header("content-length").empty() ? "0" : a.header("content-length"))));
            REQUIRE(a.header("transfer-encoding").empty());
            UPDRAFT_COMPARE(P::parse(m + "trailing bytes", 1024, &b), P::State::Complete);
            UPDRAFT_COMPARE(b.body, a.body);
            UPDRAFT_COMPARE(b.path, a.path);
        }
        REQUIRE(complete > 0);
    }

    // A mutated Location either is refused or names a canonical http(s) URL: parsing it again gives the same text.
    void redirectTargetsAreCanonicalOrRefused()
    {
        QRandomGenerator rng(0x2ED1);
        const QByteArray seed = "../assets/a%20b.zip?sig=1&x=y#frag";
        int allowed = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const std::string m = mutate(rng, seed).toStdString();
            const auto d = base::Redirect::check("https://api.example/o", "https://api.example/repos/o/r/x", m);
            if (!d.allowed) { REQUIRE(!d.reason.empty()); continue; }
            ++allowed;
            const auto again = base::Url::parse(d.target);
            REQUIRE_MESSAGE(again, d.target.c_str());
            UPDRAFT_COMPARE(again->toString(), d.target);
            UPDRAFT_COMPARE(again->scheme(), std::string("https"));   // never downgraded
        }
        REQUIRE(allowed > 0);
    }

    // Mutated IPC lines: a request either parses whole (string method, object params) or is refused, and what the
    // server writes back always reads as one line the client can take apart.
    void ipcLinesParseOrRefuse()
    {
        QRandomGenerator rng(0x1C0);
        const QByteArray seed = R"({"id":7,"method":"install","params":{"product":"acme","version":"1.0.0"}})";
        int parsed = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const std::string m = mutate(rng, seed).toStdString();
            const auto req = ipc::Protocol::parseRequest(m);
            ipc::Protocol::parseIncoming(m);
            if (!req) continue;
            ++parsed;
            REQUIRE(req->params.isObject());
            const std::string back = ipc::Protocol::response(req->id, ipc::Reply::ok(req->params));
            UPDRAFT_COMPARE(std::count(back.begin(), back.end(), '\n'), 1);
            std::vector<std::string> lines;
            ipc::LineSplitter split;
            REQUIRE(split.feed(back, &lines));
            UPDRAFT_COMPARE(lines.size(), std::size_t(1));
        }
        REQUIRE(parsed > 0);
    }

    void fleetCommandsAndRulesParseOrRejectCleanly()
    {
        QRandomGenerator rng(0xF1EE7);
        const auto kp = crypto::generateKeyPair();
        fleet::Command c;
        c.id = "c1"; c.serial = 3; c.action = fleet::CommandAction::Install; c.product = "acme"; c.version = "1.2.3";
        c.issued = base::Time::now() - std::chrono::seconds(10); c.expires = c.issued + std::chrono::hours(1); c.allMachines = true;
        const QByteArray envelope = QtBytes::fromStd(fleet::CommandSigner::sign(c, QtBytes::view(kp.secretKey)));
        const QByteArray pub = crypto::toBase64(kp.publicKey).toLatin1();
        const fleet::CommandContext ctx{"abcdef0123456789", {}, base::Time::now(), 0};
        const auto verify = [&](const QByteArray &env) { return fleet::CommandVerifier::verify(QtBytes::view(env), QtBytes::view(pub), ctx); };
        const QByteArray encoded = QtBytes::fromStd(fleet::CommandCodec::encode(c));
        REQUIRE(verify(envelope).command);   // the seed is valid
        const QByteArray rule = R"({"id":"r","title":"t","fact":"agent.version","op":"version_ge","value":"1.0.0","host_group":"lab"})";
        int accepted = 0;
        for (int i = 0; i < kTextIters; ++i) {
            // A mutated envelope may still verify (JSON whitespace, a non-canonical base64 tail), but only when the signed
            // bytes are unchanged, so what comes out is always exactly the command that was signed.
            const auto v = verify(mutate(rng, envelope));
            if (v.command) UPDRAFT_COMPARE(QtBytes::fromStd(fleet::CommandCodec::encode(*v.command)), encoded);
            fleet::CommandCodec::decode(QtBytes::view(mutate(rng, encoded)));
            if (const auto j = base::Json::parse(QtBytes::view(mutate(rng, rule))); j && fleet::RuleParser::fromJson(*j)) ++accepted;
        }
        REQUIRE(accepted < kTextIters);
    }

    void signedDocumentsParseOrRejectCleanly()
    {
        QRandomGenerator rng(0xC0FFEE);
        int manifestAccepted = 0, policyAccepted = 0;
        for (int i = 0; i < kTextIters; ++i) {
            QString why;
            std::string mwhy;
            if (Manifest::fromJson(QtBytes::view(mutate(rng, kManifest)), &mwhy)) ++manifestAccepted; else REQUIRE(!mwhy.empty());
            mwhy.clear();
            if (Policy::fromJson(QtBytes::view(mutate(rng, kPolicy)), &mwhy)) ++policyAccepted; else REQUIRE(!mwhy.empty());
            mwhy.clear();
            if (!Manifest::fromJson(QtBytes::view(mutate(rng, kExternalManifest)), &mwhy)) REQUIRE(!mwhy.empty());   // vendor-installer artifacts, same rules
        }
        REQUIRE((manifestAccepted < kTextIters && policyAccepted < kTextIters));   // the mutator does break things
        REQUIRE((Manifest::fromJson(QtBytes::view(kManifest)) && Policy::fromJson(QtBytes::view(kPolicy)) && Manifest::fromJson(QtBytes::view(kExternalManifest))));     // ...and the seeds are valid
        // pathological shapes
        for (const QByteArray &b : {QByteArray(), QByteArray("null"), QByteArray("[]"), QByteArray("{}"), QByteArray(200000, '['), QByteArray("{\"serial\":1e999,\"products\":{}}")}) {
            Manifest::fromJson(QtBytes::view(b));
            Policy::fromJson(QtBytes::view(b));
        }
    }

    void anyChangeToASignedDocumentBreaksTheSignature()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray pub = crypto::toBase64(kp.publicKey).toUtf8();
        const QByteArray sig = QtBytes::fromStd(SignedDocument::sign(QtBytes::view(kManifest), QtBytes::view(kp.secretKey)));
        REQUIRE(QtBytes::text(SignedDocument::verify(QtBytes::view(kManifest), QtBytes::view(sig), QtBytes::view(pub))).isEmpty());
        QRandomGenerator rng(1234);
        for (int i = 0; i < 1500; ++i) {
            const QByteArray m = mutate(rng, kManifest);
            if (m == kManifest) continue;
            REQUIRE_MESSAGE(!QtBytes::text(SignedDocument::verify(QtBytes::view(m), QtBytes::view(sig), QtBytes::view(pub))).isEmpty(), "a mutated document must never verify");
        }
        // mutated signatures / keys never verify and never crash
        for (int i = 0; i < 500; ++i) {
            const QByteArray badSig = mutate(rng, sig);
            if (badSig != sig && QByteArray::fromBase64(badSig.trimmed()) != QByteArray::fromBase64(sig.trimmed()))
                REQUIRE_MESSAGE(!QtBytes::text(SignedDocument::verify(QtBytes::view(kManifest), QtBytes::view(badSig), QtBytes::view(pub))).isEmpty(), "a mutated signature must never verify");
            QtBytes::text(SignedDocument::verify(QtBytes::view(kManifest), QtBytes::view(sig), QtBytes::view(mutate(rng, pub))));
        }
        const auto other = crypto::generateKeyPair();
        REQUIRE(!QtBytes::text(SignedDocument::verify(QtBytes::view(kManifest), QtBytes::view(sig), QtBytes::view(crypto::toBase64(other.publicKey).toUtf8()))).isEmpty());
    }

    void agentConfigParserSurvivesMutations()
    {
        QRandomGenerator rng(42);
        REQUIRE(agent::AgentConfig::fromJson(QByteArray(kConfig).toStdString()));
        int accepted = 0;
        for (int i = 0; i < kTextIters; ++i) {
            std::string why;
            if (agent::AgentConfig::fromJson(mutate(rng, kConfig).toStdString(), &why)) ++accepted; else REQUIRE(!why.empty());
        }
        REQUIRE(accepted < kTextIters);
    }

    void udsCompilerSurvivesMutatedScripts()
    {
        QDir golden(UDS_TEST_DATA_DIR "/golden");
        const QStringList scripts = golden.entryList({"*.uds"}, QDir::Files);
        REQUIRE(!scripts.isEmpty());
        QRandomGenerator rng(777);
        QElapsedTimer total;
        total.start();
        int compiled = 0, rejected = 0;
        for (const QString &name : scripts) {
            const QByteArray seed = readAll(golden.filePath(name));
            REQUIRE(!seed.isEmpty());
            for (int i = 0; i < 600; ++i) {
                uds::CompileOptions co;
                co.target = *uds::Target::parse(i % 3 == 0 ? "windows-x64" : (i % 3 == 1 ? "linux-x64" : "macos-arm64"));
                co.payloadDir = golden.path().toStdString();
                QElapsedTimer t;
                t.start();
                const auto r = uds::compileSource(updraft::test::u8(name), mutate(rng, seed), co);
                REQUIRE_MESSAGE(t.elapsed() < 2000, "compiler took >2s on a small input (algorithmic blow-up?)");
                if (r.ok()) ++compiled; else { ++rejected; REQUIRE(!r.diagnostics.empty()); }
            }
        }
        REQUIRE_MESSAGE((rejected > 0 && compiled > 0), qPrintable(QString("compiled %1, rejected %2").arg(compiled).arg(rejected)));
        qInfo("compiler fuzz: %d accepted, %d rejected in %lld ms", compiled, rejected, total.elapsed());
        // hostile shapes: deep nesting and huge tokens must be rejected, not overflow the stack
        QByteArray deep = "Product \"x\"\nName \"x\"\nVersion \"1.0.0\"\n";
        for (int i = 0; i < 5000; ++i) deep += "${If} 1 == 1\n";
        uds::CompileOptions co;
        co.target = *uds::Target::parse("linux-x64");
        REQUIRE(!uds::compileSource("deep", deep, co).ok());
        uds::compileSource("long", "Name \"" + QByteArray(4 * 1024 * 1024, 'a') + "\"\n", co);   // must return, not hang or crash
    }

    // The compiled program (".udsc" in packages and install records): mutated text is either rejected with a reason or
    // read into a program that writes itself back unchanged.
    void compiledProgramReaderRejectsOrRoundTrips()
    {
        const QDir golden(UDS_TEST_DATA_DIR "/golden");
        uds::CompileOptions co;
        co.target = *uds::Target::parse("linux-x64");
        co.payloadDir = golden.filePath("payload").toStdString();
        QRandomGenerator rng(4711);
        int accepted = 0, rejected = 0;
        for (const QString &name : golden.entryList({"*.uds"}, QDir::Files)) {
            const auto r = uds::compileFile(golden.filePath(name).toStdString(), co);
            if (name == "errors.uds") continue;
            REQUIRE_MESSAGE(r.ok(), qPrintable(name));
            const QByteArray seed = QByteArray::fromStdString(r.program->dump());
            REQUIRE(uds::Program::parse(seed.toStdString()));
            for (int i = 0; i < 2000; ++i) {
                std::string why;
                const auto p = uds::Program::parse(mutate(rng, seed).toStdString(), &why);
                if (!p) { ++rejected; REQUIRE(!why.empty()); continue; }
                ++accepted;
                const std::string text = p->dump();
                const auto again = uds::Program::parse(text, &why);
                REQUIRE_MESSAGE(again, why.c_str());
                UPDRAFT_COMPARE(again->dump(), text);
            }
        }
        REQUIRE_MESSAGE((accepted > 0 && rejected > 0), qPrintable(QString("accepted %1, rejected %2").arg(accepted).arg(rejected)));
        // hostile shapes: deep nesting is refused, not a stack overflow
        REQUIRE(!uds::Program::parse(std::string(200000, '[')));
        REQUIRE(!uds::Program::parse("{\"format\":1,\"sections\":[{\"code\":[{\"op\":\"__jf\",\"d\":" + std::string(100000, '[') + "}]}]}"));
    }

    void deltaReaderNeverProducesWrongOutput()
    {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        QRandomGenerator gen(77);
        QByteArray base(120'000, Qt::Uninitialized);
        for (char &c : base) c = char(gen.bounded(256u));
        QByteArray target = base;
        target.replace(2000, 400, QByteArray(400, 'x'));
        target.append("tail");
        REQUIRE(writeFile(root + "/old", base));
        REQUIRE(writeFile(root + "/new", target));
        REQUIRE(pkg::Delta::make(QString(root + "/old").toStdString(), QString(root + "/new").toStdString(), QString(root + "/d").toStdString(), 5).ok());
        const QByteArray delta = readAll(root + "/d");
        QRandomGenerator rng(11);
        int accepted = 0, rejected = 0;
        for (int i = 0; i < kBinaryIters; ++i) {
            REQUIRE(writeFile(root + "/m", mutate(rng, delta)));
            const auto r = pkg::Delta::apply(QString(root + "/old").toStdString(), QString(root + "/m").toStdString(), QString(root + "/out").toStdString());
            if (r.ok()) { ++accepted; UPDRAFT_COMPARE(readAll(root + "/out"), target); QFile::remove(root + "/out"); }
            else { ++rejected; REQUIRE(!QFileInfo::exists(root + "/out")); }
            REQUIRE(!QFileInfo::exists(root + "/out.part"));
        }
        REQUIRE(rejected > accepted);
        qInfo() << "delta fuzz: accepted" << accepted << "rejected" << rejected;
    }

    void packageReaderNeverEscapesItsDestination()
    {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const QString root = QFileInfo(dir.path()).canonicalFilePath();
        REQUIRE(writeFile(root + "/payload/bin/a.txt", "alpha"));
        REQUIRE(writeFile(root + "/payload/bin/sub/b.txt", "beta"));
        const QString seedPath = root + "/seed.upkg";
        pkg::PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        REQUIRE(pkg::Package::build((seedPath).toStdString(), info, R"({"format":1})", {}, (root + "/payload").toStdString()));
        const QByteArray seed = readAll(seedPath);
        REQUIRE(pkg::Package::inspect((seedPath).toStdString()));

        QRandomGenerator rng(2024);
        int ok = 0, bad = 0;
        for (int i = 0; i < kBinaryIters; ++i) {
            const QString p = root + "/m.upkg";
            REQUIRE(writeFile(p, mutate(rng, seed)));
            QString before;   // sentinel files outside the destination must be untouched
            const QString sandbox = root + "/out" + QString::number(i);
            QDir().mkpath(sandbox);
            REQUIRE(writeFile(sandbox + "/../sentinel.txt", "safe"));
            pkg::Package::inspect((p).toStdString());
            const auto ex = pkg::Package::extract((p).toStdString(), (sandbox + "/dest").toStdString());
            ex ? ++ok : ++bad;
            UPDRAFT_COMPARE(readAll(sandbox + "/../sentinel.txt"), QByteArray("safe"));
            // nothing may appear next to the destination except the destination itself
            const QStringList siblings = QDir(sandbox).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            REQUIRE_MESSAGE((siblings.isEmpty() || siblings == QStringList{"dest"}), qPrintable(siblings.join(",")));
            QDir(sandbox).removeRecursively();
        }
        REQUIRE_MESSAGE(bad > 0, "mutations should break some archives");
        qInfo("package fuzz: %d extracted, %d rejected", ok, bad);

        // the SFX trailer: random garbage appended to arbitrary "executables"
        for (int i = 0; i < 300; ++i) {
            QByteArray exe = mutate(rng, QByteArray(256, 'M')) + seed;
            exe += mutate(rng, QByteArray("\x00\x00\x00\x00\x00\x00\x00\x00UDSFX001", 16));
            const QString p = root + "/fake.exe";
            REQUIRE(writeFile(p, exe));
            pkg::Sfx::find(QString(p).toStdString());
        }
    }

    void setupCommandLineParserSurvivesGarbage()
    {
        QRandomGenerator rng(99);
        const QStringList atoms = {"/S", "/D=", "/D=C:\\x y", "--silent", "--dir", "--package", "--sections", "--uninstall", "--log", "--sandbox",
                                   "--elevated", "--dry-run", "--help", "-", "--", "", "x", "/", "\xff", "--dir=", "--allow-foreign-target"};
        for (int i = 0; i < 4000; ++i) {
            QStringList args;
            for (int n = int(rng.bounded(8u)); n > 0; --n) args << atoms[int(rng.bounded(quint32(atoms.size())))] + (rng.bounded(4u) == 0 ? QString::number(rng.bounded(100u)) : QString());
            const auto o = setup::SetupOptions::parse(updraft::test::u8(args));
            Q_UNUSED(o)
        }
    }
};

UPDRAFT_CASE(TstFuzz, tlsSessionRefusesGarbage)
UPDRAFT_CASE(TstFuzz, httpRequestParserRefusesOrParsesWhole)
UPDRAFT_CASE(TstFuzz, redirectTargetsAreCanonicalOrRefused)
UPDRAFT_CASE(TstFuzz, ipcLinesParseOrRefuse)
UPDRAFT_CASE(TstFuzz, fleetCommandsAndRulesParseOrRejectCleanly)
UPDRAFT_CASE(TstFuzz, signedDocumentsParseOrRejectCleanly)
UPDRAFT_CASE(TstFuzz, anyChangeToASignedDocumentBreaksTheSignature)
UPDRAFT_CASE(TstFuzz, agentConfigParserSurvivesMutations)
UPDRAFT_CASE(TstFuzz, udsCompilerSurvivesMutatedScripts)
UPDRAFT_CASE(TstFuzz, compiledProgramReaderRejectsOrRoundTrips)
UPDRAFT_CASE(TstFuzz, deltaReaderNeverProducesWrongOutput)
UPDRAFT_CASE(TstFuzz, packageReaderNeverEscapesItsDestination)
UPDRAFT_CASE(TstFuzz, setupCommandLineParserSurvivesGarbage)

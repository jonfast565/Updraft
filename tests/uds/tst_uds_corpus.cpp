// Replays every compile a full test run made (recorded with -DUPDRAFT_UDS_CORPUS_RECORD=ON, see
// libs/uds_lang/src/CorpusRecorder.h) and requires the same program and diagnostics, with folder paths normalised.
// To refresh: record into DIR with UPDRAFT_UDS_CORPUS=DIR ctest -E 'native|tst_uds_corpus', then run this suite with UPDRAFT_UDS_CORPUS_PACK=DIR.
#include "../support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/package/Zstd.h"
#include "updraft/uds/Compiler.h"
#include "reference/QtCompiler.h"
#include "../fuzz/FuzzSupport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <filesystem>
#include <map>

using namespace updraft;
using base::Json;

namespace {

const QString kCorpus = QStringLiteral(UDS_CORPUS_FILE);

// The records and the file contents they refer to.
struct Corpus {
    std::map<std::string, std::string> blobs;
    std::vector<Json> records;
};

bool readCorpus(Corpus *c, QString *why)
{
    QFile f(kCorpus);
    if (!f.open(QIODevice::ReadOnly)) { *why = "cannot read " + kCorpus; return false; }
    const QByteArray packed = f.readAll();
    std::string text;
    pkg::ZstdDecompressor z;
    if (const auto e = z.feed(std::string_view(packed.constData(), std::size_t(packed.size())), [&](std::string_view d) { text.append(d); return true; }); e || !z.finished()) {
        *why = "corrupt corpus";
        return false;
    }
    base::Json::ParseOptions po;
    po.maxDepth = 1000;   // programs nest deeply
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t nl = text.find('\n', at);
        const auto line = base::Json::parse(std::string_view(text).substr(at, nl - at), nullptr, po);
        at = nl == std::string::npos ? text.size() : nl + 1;
        if (!line) { *why = "bad corpus line"; return false; }
        if ((*line).contains("blob")) c->blobs[(*line)["blob"].asString()] = *base::Crypto::fromBase64Up((*line)["data"].asString(), 64 << 20);
        else c->records.push_back((*line)["record"]);
    }
    return true;
}

// Folder trees written once per distinct content.
class Trees {
public:
    explicit Trees(const Corpus &c) : m_corpus(c) {}

    // A folder holding `tree`, or a path that does not exist when the original folder did not.
    QString make(const Json &tree, bool existed)
    {
        if (!existed) return m_tmp.filePath(QStringLiteral("missing"));
        const std::string key = tree.dump();
        if (const auto it = m_made.find(key); it != m_made.end()) return it->second;
        const QString dir = m_tmp.filePath(QString::number(m_made.size()));
        QDir().mkpath(dir);
        for (const Json &e : tree.array()) {
            const QString path = dir + u'/' + QString::fromStdString(e["path"].asString());
            if (e["dir"].asBool()) { QDir().mkpath(path); continue; }
            QDir().mkpath(QFileInfo(path).path());
            if (e.contains("link")) { QFile::link(linkTarget(e), path); continue; }
            QFile f(path);
            const std::string &data = m_corpus.blobs.at(e["blob"].asString());
            if (f.open(QIODevice::WriteOnly)) f.write(data.data(), qint64(data.size()));
            f.close();
            if (e["exec"].asBool()) f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
        }
        return m_made[key] = dir;
    }

private:
    // The recorded target, or a stand-in of the same kind when it is not there any more.
    QString linkTarget(const Json &e)
    {
        const QString target = QString::fromStdString(e["link"].asString());
        if (QFileInfo(target).isAbsolute() && QFileInfo::exists(target)) return target;
        const QString standIn = m_tmp.filePath(QStringLiteral("link-target-%1").arg(m_standIns++));
        if (e["linkToDir"].asBool()) QDir().mkpath(standIn);
        else { QFile f(standIn); f.open(QIODevice::WriteOnly); }
        return standIn;
    }

    const Corpus &m_corpus;
    int m_standIns = 0;
    QTemporaryDir m_tmp;
    std::map<std::string, QString> m_made;
};

// Prefix rewriting, longest first, so a payload inside the include root maps to the payload.
class Paths {
public:
    void add(const QString &from, const QString &to)
    {
        if (!from.isEmpty()) m_map.emplace_back(from, to);
        std::sort(m_map.begin(), m_map.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    }
    QString apply(QString s) const
    {
        for (const auto &[from, to] : m_map) s.replace(from, to);
        return s;
    }

private:
    std::vector<std::pair<QString, QString>> m_map;
};

QString firstDifference(const QString &a, const QString &b)
{
    qsizetype i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
    const qsizetype from = std::max<qsizetype>(0, i - 80);
    return a.mid(from, 200) + "\n vs\n " + b.mid(from, 200);
}

QString q(const Json &j, const char *key) { return QString::fromStdString(j[key].asString()); }

// Turns a raw recording into a committed record: the folders become @INC@ / @PAY@ everywhere, and a record that still
// names this machine's home or temp folders (directly or in a file it uses) is left out.
class Packer {
public:
    static Json tokenize(const Json &r)
    {
        std::vector<std::pair<std::string, std::string>> roots;
        for (const char *k : {"includeRoot", "includeRootCanonical"}) if (!r[k].asString().empty()) roots.emplace_back(r[k].asString(), "@INC@");
        for (const char *k : {"payloadDir", "payloadDirCanonical"}) if (!r[k].asString().empty()) roots.emplace_back(r[k].asString(), "@PAY@");
        std::sort(roots.begin(), roots.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
        return walk(r, roots);
    }

    static bool isPrivate(std::string_view text)
    {
        for (const char *p : {"/Users/", "/home/", "/var/folders/", "C:\\Users"})
            if (text.find(p) != std::string_view::npos) return true;
        return false;
    }

    // The files a record uses, read from the recording; false when one is missing or private.
    static bool blobsOf(const Json &r, const std::string &raw, std::map<std::string, std::string> *out)
    {
        std::vector<std::string> ids{r["source"].asString()};
        for (const char *t : {"includeTree", "payloadTree"})
            for (const Json &e : r[t].array()) if (e.contains("blob")) ids.push_back(e["blob"].asString());
        for (const auto &[k, v] : r["reads"].object()) if (v.isString()) ids.push_back(v.asString());
        for (const std::string &id : ids) {
            const auto data = base::Fs::readFile(raw + "/blobs/" + id, 64 << 20);
            if (!data || isPrivate(*data)) return false;
            (*out)[id] = *data;
        }
        return true;
    }

private:
    static std::string replaced(std::string s, const std::vector<std::pair<std::string, std::string>> &roots)
    {
        for (const auto &[from, to] : roots)
            for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
        return s;
    }
    static Json walk(const Json &j, const std::vector<std::pair<std::string, std::string>> &roots)
    {
        if (j.isString()) return Json(replaced(j.asString(), roots));
        if (j.isArray()) {
            Json a = Json::Array();
            for (const Json &x : j.array()) a.push(walk(x, roots));
            return a;
        }
        if (!j.isObject()) return j;
        Json o = Json::Object();
        for (const auto &[k, v] : j.object()) o.set(replaced(k, roots), walk(v, roots));
        return o;
    }
};

} // namespace

// One record's compile: its options with the folders rebuilt here, and how to name those folders back.
struct Replay {
    uds::CompileOptions options;
    std::string name, source;
    Paths newToToken;

    static Replay prepare(const Json &r, Trees &trees, const Corpus &c)
    {
        Replay p;
        const bool custom = r["customReader"].asBool();
        // a custom reader never touches the disk: its include root only has to look like a path
        const QString inc = custom ? QStringLiteral("/corpus/inc") : trees.make(r["includeTree"], !r["includeRootCanonical"].asString().empty());
        const QString pay = trees.make(r["payloadTree"], !r["payloadDirCanonical"].asString().empty());
        Paths toNew;
        toNew.add(QStringLiteral("@INC@"), inc);
        toNew.add(QStringLiteral("@PAY@"), pay);
        for (const QString &d : {inc, QFileInfo(inc).canonicalFilePath()}) p.newToToken.add(d, "@INC@");
        for (const QString &d : {pay, QFileInfo(pay).canonicalFilePath()}) p.newToToken.add(d, "@PAY@");
        uds::CompileOptions &o = p.options;
        o.target = *uds::Target::parse(r["target"].asString());
        o.includeRoot = r["includeRoot"].asString().empty() ? std::string() : inc.toStdString();
        o.payloadDir = r["payloadDir"].asString().empty() ? std::string() : pay.toStdString();
        for (const auto &[k, v] : r["defines"].object()) o.defines[k] = toNew.apply(QString::fromStdString(v.asString())).toStdString();
        if (custom) {
            const Json reads = r["reads"];
            const Paths back = p.newToToken;
            o.readFile = [reads, &c, back](const std::string &path) -> std::optional<std::string> {
                const Json &v = reads[back.apply(QString::fromStdString(path)).toStdString()];
                if (!v.isString()) return std::nullopt;
                return c.blobs.at(v.asString());
            };
        }
        p.name = toNew.apply(q(r, "name")).toStdString();
        p.source = c.blobs.at(r["source"].asString());
        return p;
    }
};

// Script mutations: the byte-level ones every parser fuzz uses, plus edits a script author makes (a word from another
// script, a line dropped or doubled, a word's case changed) and characters whose case or width trips text code.
class Mutator {
public:
    explicit Mutator(const Corpus &c)
    {
        for (const auto &[id, data] : c.blobs) {
            if (m_words.size() > 20000) break;
            for (const QString &w : QString::fromStdString(data).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
                if (w.size() < 40) m_words << w;
        }
        if (m_words.isEmpty()) m_words << "x";
    }
    // A third of the time the last edit is on the raw bytes, so invalid UTF-8 reaches the compiler too.
    std::string mutate(QRandomGenerator &rng, const std::string &source) const
    {
        QString s = QString::fromStdString(source);
        for (int n = rng.bounded(4u) == 0 ? 2 : 1; n > 0; --n) s = once(rng, s);
        if (rng.bounded(3u) == 0) return ::mutate(rng, s.toUtf8()).toStdString();
        return s.toStdString();
    }

private:
    QString once(QRandomGenerator &rng, const QString &s) const
    {
        static const QStringList tricky = {"\u0130", "\u0131", "\u00df", "\u212a", "\u017f", "\u00e9", "\U0001F600", "\t", "\"", "'", "`", "$", "$$", "${",
                                           "}", "/", "..", "%1", "\\", "|", "&&", "||", "!", "\u00a0", "\u3000", ";", "#", "\r\n", "\n"};
        QStringList lines = s.split(u'\n');
        const int li = lines.isEmpty() ? 0 : int(rng.bounded(quint32(lines.size())));
        switch (rng.bounded(7u)) {
        case 0: if (!lines.isEmpty()) lines.removeAt(li); break;
        case 2: if (!lines.isEmpty()) lines.insert(li, lines[li]); break;
        case 3: if (!lines.isEmpty()) lines.insert(li, m_words[rng.bounded(quint32(m_words.size()))] + u' ' + m_words[rng.bounded(quint32(m_words.size()))]); break;
        default: {
            if (lines.isEmpty()) break;
            QStringList w = lines[li].split(u' ');
            const int wi = int(rng.bounded(quint32(w.size())));
            const quint32 k = rng.bounded(4u);
            if (k == 0) w[wi] = m_words[rng.bounded(quint32(m_words.size()))];
            else if (k == 1) w[wi] = rng.bounded(2u) ? w[wi].toUpper() : w[wi].toLower();
            else w[wi].insert(int(rng.bounded(quint32(w[wi].size() + 1))), tricky[rng.bounded(quint32(tricky.size()))]);
            lines[li] = w.join(u' ');
        }
        }
        return lines.join(u'\n');
    }
    QStringList m_words;
};

class TstUdsCorpus : public QObject {
    Q_OBJECT
private slots:
    void pack()
    {
        const QString raw = qEnvironmentVariable("UPDRAFT_UDS_CORPUS_PACK");
        if (raw.isEmpty()) QSKIP("set UPDRAFT_UDS_CORPUS_PACK=DIR to rebuild the corpus from a recording");
        std::vector<Json> records;
        std::map<std::string, std::string> blobs;
        base::Json::ParseOptions po;
        po.maxDepth = 1000;
        int dropped = 0;
        for (const QString &n : QDir(raw).entryList({"*.json"}, QDir::Files, QDir::Name)) {
            const auto r = base::Fs::readFile((raw + u'/' + n).toStdString(), 64 << 20);
            const auto j = r ? base::Json::parse(*r, nullptr, po) : std::nullopt;
            QVERIFY2(j, qPrintable(n));
            const Json rec = Packer::tokenize(*j);
            std::map<std::string, std::string> mine;
            if (!Packer::blobsOf(rec, raw.toStdString(), &mine) || Packer::isPrivate(rec.dump())) { ++dropped; continue; }
            blobs.insert(mine.begin(), mine.end());
            records.push_back(rec);
        }
        std::string text;
        for (const auto &[h, data] : blobs) text += Json().set("blob", h).set("data", base::Crypto::toBase64(data)).dump() + "\n";
        for (const Json &r : records) text += Json().set("record", r).dump() + "\n";
        QVERIFY(base::Fs::writeFileAtomic(kCorpus.toStdString(), pkg::ZstdCompressor::compress(text, 19), base::Fs::Access::KeepOrShared));
        qInfo("packed %zu records, %zu blobs; dropped %d that name a home or temp folder", records.size(), blobs.size(), dropped);
    }

    void replaysEveryRecordedCompile()
    {
        Corpus c;
        QString why;
        QVERIFY2(readCorpus(&c, &why), qPrintable(why));
        QVERIFY(c.records.size() > 1000);
        Trees trees(c);
        int failures = 0;
        for (const Json &r : c.records) {
            const Replay p = Replay::prepare(r, trees, c);
            const uds::CompileResult got = uds::compileSource(p.name, p.source, p.options);
            QStringList want, have;
            for (const Json &d : r["diagnostics"].array()) want << QString::fromStdString(d.asString());
            for (const auto &d : got.diagnostics) have << p.newToToken.apply(QString::fromStdString(d.toString()));
            const QString wantProg = r["program"].isString() ? q(r, "program") : QString();
            const QString haveProg = got.program ? p.newToToken.apply(QString::fromStdString(got.program->dump())) : QString();
            if (want == have && wantProg == haveProg) continue;
            if (++failures <= 5)
                qWarning().noquote() << "MISMATCH" << q(r, "name") << "\n want:" << want.join(" | ") << "\n have:" << have.join(" | ")
                                     << (wantProg == haveProg ? QString() : "\n program differs at:\n " + firstDifference(wantProg, haveProg));
        }
        QCOMPARE(failures, 0);
    }

    // Every recorded script, mutated the ways script authors and attackers get things wrong, compiles to the same
    // diagnostics and program with the compiler as with its frozen Qt reference (reference/QtCompiler.cpp).
    void compilerMatchesTheQtReferenceOnMutatedScripts()
    {
        Corpus c;
        QString why;
        QVERIFY2(readCorpus(&c, &why), qPrintable(why));
        Trees trees(c);
        Mutator mutator(c);
        QRandomGenerator rng(20261219);
        const int perRecord = qEnvironmentVariableIntValue("UPDRAFT_UDS_DIFF_ROUNDS") > 0 ? qEnvironmentVariableIntValue("UPDRAFT_UDS_DIFF_ROUNDS") : 2;
        int failures = 0, compiled = 0, rejected = 0;
        for (const Json &r : c.records) {
            Replay p = Replay::prepare(r, trees, c);
            for (int i = 0; i < perRecord; ++i) {
                const std::string src = mutator.mutate(rng, p.source);
                const uds::CompileResult got = uds::compileSource(p.name, src, p.options);
                const uds::CompileResult want = uds::reference::compileSource(p.name, src, p.options);
                QStringList w, h;
                for (const auto &d : want.diagnostics) w << QString::fromStdString(d.toString());
                for (const auto &d : got.diagnostics) h << QString::fromStdString(d.toString());
                const std::string wp = want.program ? want.program->dump() : std::string(), hp = got.program ? got.program->dump() : std::string();
                (got.ok() ? compiled : rejected)++;
                if (w == h && wp == hp) continue;
                if (++failures <= 5)
                    qWarning().noquote() << "DIFFERS" << q(r, "name") << "\n source:" << QString::fromStdString(src).left(2000) << "\n want:" << w.join(" | ")
                                         << "\n have:" << h.join(" | ")
                                         << (wp == hp ? QString() : "\n program differs at:\n " + firstDifference(QString::fromStdString(wp), QString::fromStdString(hp)));
            }
        }
        qInfo("differential: %d compiled, %d rejected", compiled, rejected);
        QVERIFY2(compiled > 500 && rejected > 500, "the mutations should leave many scripts valid and break many");
        QCOMPARE(failures, 0);
    }

    // Short scripts aimed at the places where Qt text, path and wildcard rules differ from naive byte handling. The
    // frozen Qt compiler is the oracle: both must give the same diagnostics and program. Activation URLs are the one
    // deliberate difference (base::Url, not QUrl); tst_uds_compile pins them.
    void compilerMatchesTheQtReferenceOnTrapScripts()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pay = QFileInfo(dir.path()).canonicalFilePath() + "/payload";
        for (const char *d : {"", "/sub", "/sub/deep", "/bin", "/art"}) QVERIFY(QDir().mkpath(pay + d));
        const QStringList files = {"a.txt", "B.TXT", QString::fromUtf8("\xF0\x9F\x98\x80.txt"), QString(QChar(0xF900)) + ".txt",
                                   QString("e") + QChar(0x301) + ".txt", ".x", ".png", "sub/c.txt", "sub/deep/d.txt", "sub/.h",
                                   "bin/app", "art/logo.png", "art/side.JPG", "README.txt", "a%1.txt", "sp ace.txt", "[x].txt"};
        for (const QString &n : files) {
            QFile f(pay + "/" + n);
            QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(n));
            f.write(n.toUtf8());
        }
        QFile::setPermissions(pay + "/bin/app", QFile::permissions(pay + "/bin/app") | QFileDevice::ExeOwner);
        QVERIFY(QDir().mkpath(pay + "/links"));
        QVERIFY(QFile::link(pay + "/a.txt", pay + "/links/to-a"));
        QVERIFY(QFile::link(pay + "/missing", pay + "/links/broken"));
        QVERIFY(QFile::link(pay + "/a.txt", pay + "/top-link.txt"));
        QVERIFY(QFile::link(pay + "/nowhere", pay + "/top-broken.txt"));

        const QString hdr = "Product \"p\"\nVersion \"1.0.0\"\n";
        const auto inSection = [&](const QString &body) { return hdr + "Var A\nSection \"s\" S1\n" + body + "\nSectionEnd\n"; };
        QStringList scripts;
        // upper and lower case beyond ASCII
        for (const QString &v : {QString::fromUtf8("\xEF\xAC\x81le"), QString::fromUtf8("stra\xC3\x9F" "e"), QString::fromUtf8("\xC4\xB1x"),
                                 QString::fromUtf8("\xC5\xBFx"), QString::fromUtf8("\xE2\x84\xAAx"), QString::fromUtf8("\xC4\xB0x"), QString::fromUtf8("x\xCE\xA3")})
            scripts << hdr + "Var " + v + "\nSection \"s\"\nStrCpy $" + v + " 1\nDetailPrint \"$" + v + "\"\nSectionEnd\n";
        for (const QString &sd : {QString::fromUtf8("\xC4\xB1" "dok"), QString("idok"), QString::fromUtf8("IDO\xE2\x84\xAA"), QString::fromUtf8("\xC5\xBF" "x")})
            scripts << inSection("MessageBox mb_ok \"x\" /SD " + sd) << inSection("MessageBox " + QString::fromUtf8("mb_\xC4\xB1" "conquestion") + " \"x\" /SD IDOK");
        scripts << inSection(QString::fromUtf8("DeleteRegKe\xE2\x84\xAA HKLM \"x\""))
                << inSection(QString::fromUtf8("DETAILPR\xC4\xB0NT \"x\"")) << inSection(QString::fromUtf8("detailpr\xC4\xB1nt \"x\""))
                << hdr + "Var A\nPage custom \"p\"\nField " + QString::fromUtf8("chec\xE2\x84\xAA") + " A \"l\"\nPageEnd\n"
                << hdr + "Var A\nVar B\nPage custom \"p\"\nField check A \"l\"\nField text B \"m\" /if " + QString::fromUtf8("\xC4\xB1") + "a\nPageEnd\n"
                << inSection("Goto L" + QString::fromUtf8("\xE2\x84\xAA") + "\nLk:")
                << inSection("Goto Lk\nLK:\nDetailPrint \"x\"");
        // platform suffixes and callbacks compared with case folding
        for (const QString &s : {QString::fromUtf8(".maco\xC5\xBF"), QString::fromUtf8(".window\xC5\xBF"), QString(".LINUX"), QString(".linux.windows"),
                                 QString(".windows.linux"), QString(".macos.macos"), QString::fromUtf8(".linu\xC3\x97")})
            scripts << inSection("DetailPrint" + s + " \"x\"") << hdr + "InstallDir" + s + " \"/x\"\n" << hdr + "WizardColor" + s + " \"#aabbcc\"\n";
        scripts << hdr + ".windows \"x\"\n" << hdr + "x.windows\n";
        for (const QString &fn : {QString::fromUtf8(".onIn\xC5\xBFtSuccess"), QString(".ONINIT"), QString::fromUtf8("UN.onInit"), QString("un.s1"), QString("Un.S1"),
                                  QString("un.nosuch"), QString::fromUtf8("un.\xC5\xBF" "1"), QString("un."), QString(".bogus")})
            scripts << hdr + "Function " + fn + "\nFunctionEnd\nSection \"s\" S1\nSectionEnd\nSection \"" + QString::fromUtf8("\xC5\xBF") + "2\"\nSectionEnd\n";
        // paths: UTF-16 indexing, resource paths, cleaning
        for (const QString &p : {QString::fromUtf8("\xC3\xA9:x"), QString::fromUtf8("\xF0\x9F\x98\x80:x"), QString(":x"), QString("a//..//../x"), QString("a//b"),
                                 QString("./a.txt"), QString("a/./../a.txt"), QString("sub//c.txt"), QString("..x"), QString("/abs"), QString("c:/x"), QString("sub\\c.txt"),
                                 QString("..//../x"), QString("a/b/../../.."), QString("x/.."), QString(".."), QString(".")})
            scripts << hdr + "Requires runtime dotnet /installer \"" + p + "\"\n" << inSection("File \"" + p + "\"") << hdr + "WizardIcon \"" + p + "\"\n"
                    << inSection("File /oname=" + p + " \"a.txt\"");
        for (const QString &img : {QString(".png"), QString("art/logo.png"), QString("art/side.JPG"), QString("art/side.jpg"), QString("art/x.png"), QString("a.txt"),
                                   QString::fromUtf8("art/logo.p\xE2\x84\xAAg"), QString("links/to-a"), QString("top-link.txt")})
            scripts << hdr + "WizardImage \"" + img + "\"\n";
        // wildcards and payload listing
        for (const QString &pat : {QString("*.TXT"), QString("*.txt"), QString("*"), QString("?.txt"), QString("sub/*"), QString("*/c.txt"), QString("[ab].txt"),
                                   QString("[!a].txt"), QString("[]].txt"), QString("[a-c].TXT"), QString("[x].txt"), QString("\\[x].txt"), QString("a%1.txt"),
                                   QString("sp ace.txt"), QString("{a,b}.txt"), QString("a.txt|B.TXT"), QString("(a).txt"), QString("a+.txt"), QString("^a.txt"),
                                   QString("$a.txt"), QString("[/].txt"), QString("[a"), QString("E") + QChar(0x301) + ".txt", QString(QChar(0xE9)) + ".txt",
                                   QString::fromUtf8("\xF0\x9F\x98\x80.TXT"), QString("top-*"), QString("links"), QString(".x"), QString(".*")})
            scripts << inSection("File \"" + pat + "\"") << inSection("File /r \"" + pat + "\"") << inSection("File /r /x \"" + pat + "\" \"sub\"")
                    << inSection("File /r /x \"" + pat + "\" \"*\"");
        scripts << inSection("File /r \"links\"") << inSection("File /r \"sub\" \"sub\"") << inSection("File /oname=x.txt \"*.txt\"")
                << inSection("File /oname=x.txt /r \"a.txt\"") << inSection("File \"a.txt\" \"A.TXT\"") << inSection("File /r /x \"*.txt\" /x \"deep\" \"sub\"");
        // keys, timeouts, sizes, versions and commands
        const QString key = "MCowBQYDK2VwAyEA+Gk3oBQcJbr3L3/cBL2zOP2y5GZpZW8wYmlu";   // 36 bytes: too long
        for (const QString &k : {QString(key), QString("A").repeated(43), QString("A").repeated(43) + "=", QString("A").repeated(44), QString("A").repeated(42) + "==",
                                 QString("A").repeated(42) + "-_", QString("A").repeated(21) + " " + QString("A").repeated(22) + "=", QString("A").repeated(43) + "=\n",
                                 QString("A").repeated(40) + "AA=A", QString("A").repeated(43) + "==", QString(QChar(0xC0)).repeated(43) + "="})
            scripts << hdr + "Var K\nActivation \"https://h/v1/activate\" /page p /key K /pubkey \"" + k + "\"\nPage custom \"p\"\nField text K \"k\"\nPageEnd\n";
        for (const QString &t : {QString(" 5"), QString("+5"), QString("5 "), QString("-1"), QString("120"), QString("121"), QString("4294967297"), QString("0x10"),
                                 QString("1e1"), QString::fromUtf8("\xD9\xA5"), QString("05"), QString("")})
            scripts << hdr + "Var K\nActivation \"https://h/v1/activate\" /page p /key K /timeout \"" + t + "\"\nPage custom \"p\"\nField text K \"k\"\nPageEnd\n";
        for (const QString &s : {QString("500MB"), QString("1.5 GB"), QString::fromUtf8("10\xE2\x84\xAA" "B"), QString("10kb"), QString("10 tb"), QString("10"), QString("99999999999999999999TB"),
                                 QString("1.TB"), QString("0.0000001MB"), QString::fromUtf8("1\xC2\xA0MB"), QString("1\tMB"), QString("12 B"), QString("1,5MB")})
            scripts << hdr + "Requires diskspace \"" + s + "\"\n";
        for (const QString &s : {QString("windows>=10.0"), QString::fromUtf8("maco\xC5\xBF"), QString("LINUX>=1"), QString("linux>=1."), QString("macos>=a")})
            scripts << hdr + "Requires os \"" + s + "\"\n";
        for (const QString &s : {QString("git>=2.3"), QString("git"), QString("g>=t>=1"), QString(">=1"), QString("a.b+c-d>=1.2.3"), QString("git>="), QString::fromUtf8("g\xC3\xAFt")})
            scripts << hdr + "Requires command \"" + s + "\"\n";
        for (const QString &v : {QString("1.0.0-rc.1+b"), QString("01.0.0"), QString("1.0"), QString::fromUtf8("1.0.\xD9\xA5")})
            scripts << "Product \"p\"\nVersion \"" + v + "\"\n" << inSection("${If} \"1.0.0\" V< \"" + v + "\"\nDetailPrint \"x\"\n${EndIf}");
        // ids, names and messages built from user text
        for (const QString &fn : {QString("f%0"), QString("f%L1"), QString("f%05"), QString("f%99"), QString("f%100"), QString("f%1%1"), QString("f%"), QString("f%L")})
            scripts << hdr + "Function " + fn + "\nDelete \"y\"\nFunctionEnd\nRequires check " + fn + "\n";
        scripts << hdr + "Function f%1\nDetailPrint \"x\"\nDelete \"y\"\nFunctionEnd\nVar A\nPage custom \"p\" /validate f%1\nField text A \"a\"\nPageEnd\n"
                << hdr + "Function f%2\nDelete \"y\"\nFunctionEnd\nRequires check f%2\n"
                << hdr + "Section \"" + QString::fromUtf8("\xC5\xBF") + "\" " + QString::fromUtf8("\xC4\xB1" "d") + "\nSectionEnd\nSection \"t\" ID\nSectionEnd\n"
                << hdr + "Section \"a\" " + QString::fromUtf8("stra\xC3\x9F" "e") + "\nSectionEnd\nSection \"b\" STRASSE\nSectionEnd\n"
                << hdr + "LangString " + QString::fromUtf8("stra\xC3\x9F" "e") + " en \"x\"\nLangString STRASSE de \"y\"\n"
                << hdr + "LangString L EN \"x\" " + QString::fromUtf8("d\xE2\x84\xAA") + " \"y\"\n"
                << hdr + "LangString L en \"x\" EN \"y\"\n" << hdr + "LangString L pt-BR \"x\" PT-br \"y\"\n"
                << hdr + "Page " + QString::fromUtf8("WELCOME") + "\nPage " + QString::fromUtf8("\xE2\x84\xAA") + "\n"
                << hdr + "Var A\nPage custom \"Id\"\nField text A \"a\"\nPageEnd\nPage custom \"ID\"\nField text A \"a\"\nPageEnd\n"
                << hdr + "Var A\nPage custom \"" + QString::fromUtf8("I\xC4\xB0") + "\"\nField text A \"a\"\nPageEnd\n"
                << hdr + "RequestExecutionLevel " + QString::fromUtf8("ADM\xC4\xB0N") + "\n" << hdr + "RequestExecutionLevel USER\n"
                << hdr + "Var A\nActivation \"https://h/v1/activate\" /page P /key " + QString::fromUtf8("\xC4\xB1") + "a /offline ALLOW\nPage custom \"p\"\nField text " + QString::fromUtf8("\xC4\xB1") + "a \"k\"\nPageEnd\n"
                << hdr + "Var IA\nActivation \"https://h/v1/activate\" /page P /key " + QString::fromUtf8("\xC4\xB1") + "a /out \"ia|" + QString::fromUtf8("\xC4\xB1") + "a\"\nPage custom \"p\"\nField text IA \"k\"\nPageEnd\n"
                << inSection(QString("\xEF\xBB\xBF") + "DetailPrint \"x\"") << inSection("DetailPrint \"\xEF\xBB\xBFx\"") << inSection("DetailPrint \xEF\xBB\xBF\"x\"")
                << inSection("DetailPrint /nofail \"x\"") << inSection("CopyFiles /SILENT=1 \"a\" \"b\"") << inSection("Delete /=x \"a\"")
                << inSection("${iF} 1 == 1\nDetailPrint \"x\"\n${endif}") << inSection("${If} ${FileExists} \"x%1\"\n${EndIf}")
                << inSection("${ForEach} $" + QString::fromUtf8("\xC4\xB1") + " 1 2\n${EndForEach}") << inSection("${ForEach} $a 1 2\n${EndForEach}");

        uds::CompileOptions o;
        o.payloadDir = pay.toStdString();
        o.includeRoot = dir.path().toStdString();
        int failures = 0, compiled = 0;
        for (const char *target : {"linux-x64", "macos-arm64", "windows-x64"}) {
            o.target = *uds::Target::parse(target);
            for (const QString &script : std::as_const(scripts)) {
                for (const bool withPayload : {true, false}) {
                    uds::CompileOptions oo = o;
                    if (!withPayload) oo.payloadDir.clear();
                    const std::string src = script.toStdString();
                    const auto got = uds::compileSource("trap.uds", src, oo), want = uds::reference::compileSource("trap.uds", src, oo);
                    QStringList w, h;
                    for (const auto &d : want.diagnostics) w << QString::fromStdString(d.toString());
                    for (const auto &d : got.diagnostics) h << QString::fromStdString(d.toString());
                    const std::string wp = want.program ? want.program->dump() : std::string(), hp = got.program ? got.program->dump() : std::string();
                    compiled += got.ok();
                    if (w == h && wp == hp) continue;
                    if (++failures <= 8)
                        qWarning().noquote() << "DIFFERS" << target << "\n source:" << script << "\n want:" << w.join(" | ") << "\n have:" << h.join(" | ")
                                             << (wp == hp ? QString() : "\n program differs at:\n " + firstDifference(QString::fromStdString(wp), QString::fromStdString(hp)));
                }
            }
        }
        qInfo("trap scripts: %lld, %d compiled", qint64(scripts.size()) * 6, compiled);
        QCOMPARE(failures, 0);
    }
};

QTEST_GUILESS_MAIN(TstUdsCorpus)
#include "tst_uds_corpus.moc"

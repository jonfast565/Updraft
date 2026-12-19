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
    std::string mutate(QRandomGenerator &rng, const std::string &source) const
    {
        QString s = QString::fromStdString(source);
        for (int n = rng.bounded(4u) == 0 ? 2 : 1; n > 0; --n) s = once(rng, s);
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
        case 0: return QString::fromUtf8(::mutate(rng, s.toUtf8()));
        case 1: if (!lines.isEmpty()) lines.removeAt(li); break;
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
};

QTEST_GUILESS_MAIN(TstUdsCorpus)
#include "tst_uds_corpus.moc"

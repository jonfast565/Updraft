// Replays every compile a full test run made (recorded with -DUPDRAFT_UDS_CORPUS_RECORD=ON, see
// libs/uds_lang/src/CorpusRecorder.h) and requires the same program and diagnostics, with folder paths normalised.
// To refresh: record into DIR with UPDRAFT_UDS_CORPUS=DIR ctest -E 'native|tst_uds_corpus', then run this suite with UPDRAFT_UDS_CORPUS_PACK=DIR.
#include "../support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/package/Zstd.h"
#include "updraft/uds/Compiler.h"
#include "CorpusSupport.h"
#include "reference/QtCompiler.h"
#include "../fuzz/FuzzSupport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

#include <algorithm>
#include <filesystem>
#include <map>

using namespace updraft;
using base::Json;
using namespace updraft::test::corpus;

namespace {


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



class TstUdsCorpus : public QObject {
public:
    void pack()
    {
        const QString raw = qEnvironmentVariable("UPDRAFT_UDS_CORPUS_PACK");
        if (raw.isEmpty()) UPDRAFT_SKIP("set UPDRAFT_UDS_CORPUS_PACK=DIR to rebuild the corpus from a recording");
        std::vector<Json> records;
        std::map<std::string, std::string> blobs;
        base::Json::ParseOptions po;
        po.maxDepth = 1000;
        int dropped = 0;
        for (const QString &n : QDir(raw).entryList({"*.json"}, QDir::Files, QDir::Name)) {
            const auto r = base::Fs::readFile((raw + u'/' + n).toStdString(), 64 << 20);
            const auto j = r ? base::Json::parse(*r, nullptr, po) : std::nullopt;
            REQUIRE_MESSAGE(j, qPrintable(n));
            const Json rec = Packer::tokenize(*j);
            std::map<std::string, std::string> mine;
            if (!Packer::blobsOf(rec, raw.toStdString(), &mine) || Packer::isPrivate(rec.dump())) { ++dropped; continue; }
            blobs.insert(mine.begin(), mine.end());
            records.push_back(rec);
        }
        std::string text;
        for (const auto &[h, data] : blobs) text += Json().set("blob", h).set("data", base::Crypto::toBase64(data)).dump() + "\n";
        for (const Json &r : records) text += Json().set("record", r).dump() + "\n";
        REQUIRE(base::Fs::writeFileAtomic(kCorpus.toStdString(), pkg::ZstdCompressor::compress(text, 19), base::Fs::Access::KeepOrShared));
        qInfo("packed %zu records, %zu blobs; dropped %d that name a home or temp folder", records.size(), blobs.size(), dropped);
    }

    void replaysEveryRecordedCompile()
    {
        Corpus c;
        QString why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), qPrintable(why));
        REQUIRE(c.records.size() > 1000);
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
        UPDRAFT_COMPARE(failures, 0);
    }


};

UPDRAFT_CASE(TstUdsCorpus, pack)
UPDRAFT_CASE(TstUdsCorpus, replaysEveryRecordedCompile)

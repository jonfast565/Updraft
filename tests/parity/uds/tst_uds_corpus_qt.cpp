// Replays every compile a full test run made (recorded with -DUPDRAFT_UDS_CORPUS_RECORD=ON, see
// libs/uds_lang/src/CorpusRecorder.h) and requires the same program and diagnostics, with folder paths normalised.
// To refresh: record into DIR with UPDRAFT_UDS_CORPUS=DIR ctest -E 'native|tst_uds_corpus', then run this suite with UPDRAFT_UDS_CORPUS_PACK=DIR.
#include "../../support/TestUtil.h"
#include "QtTestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/package/Zstd.h"
#include "updraft/uds/Compiler.h"
#include "../support/QtCorpusSupport.h"
#include "reference/QtCompiler.h"
#include "../support/QtFuzzSupport.h"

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

namespace
{

} // namespace

// Script mutations: the byte-level ones every parser fuzz uses, plus edits a script author makes (a word from another
// script, a line dropped or doubled, a word's case changed) and characters whose case or width trips text code.
class Mutator
{
public:
    explicit Mutator(const Corpus& c)
    {
        for (const auto& [id, data] : c.blobs)
        {
            if (m_words.size() > 20000)
            {
                break;
            }

            for (const QString& w :
                 QString::fromStdString(data).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
            {
                if (w.size() < 40)
                {
                    m_words << w;
                }
            }
        }

        if (m_words.isEmpty())
        {
            m_words << "x";
        }
    }

    // A third of the time the last edit is on the raw bytes, so invalid UTF-8 reaches the compiler too.
    std::string mutate(QRandomGenerator& rng, const std::string& source) const
    {
        QString s = QString::fromStdString(source);

        for (int n = rng.bounded(4u) == 0 ? 2 : 1; n > 0; --n)
        {
            s = once(rng, s);
        }

        if (rng.bounded(3u) == 0)
        {
            return ::mutate(rng, s.toUtf8()).toStdString();
        }

        return s.toStdString();
    }

private:
    QString once(QRandomGenerator& rng, const QString& s) const
    {
        static const QStringList tricky =
        {
            "\u0130",     "\u0131", "\u00df", "\u212a", "\u017f", "\u00e9",
            "\U0001F600", "\t",     "\"",     "'",      "`",      "$",
            "$$",         "${",     "}",      "/",      "..",     "%1",
            "\\",         "|",      "&&",     "||",     "!",      "\u00a0",
            "\u3000",     ";",      "#",      "\r\n",   "\n"
        };

        QStringList lines = s.split(u'\n');

        const int li = lines.isEmpty() ? 0 : int(rng.bounded(quint32(lines.size())));
        switch (rng.bounded(7u))
        {
        case 0:
            if (!lines.isEmpty())
            {
                lines.removeAt(li);
            }

            break;
        case 2:
            if (!lines.isEmpty())
            {
                lines.insert(li, lines[li]);
            }

            break;
        case 3:
            if (!lines.isEmpty())
            {
                lines.insert(li, m_words[rng.bounded(quint32(m_words.size()))] + u' ' +
                                     m_words[rng.bounded(quint32(m_words.size()))]);
            }

            break;
        default:
        {
            if (lines.isEmpty())
            {
                break;
            }

            QStringList w = lines[li].split(u' ');

            const int wi = int(rng.bounded(quint32(w.size())));
            const quint32 k = rng.bounded(4u);
            if (k == 0)
            {
                w[wi] = m_words[rng.bounded(quint32(m_words.size()))];
            }
            else if (k == 1)
            {
                w[wi] = rng.bounded(2u) ? w[wi].toUpper() : w[wi].toLower();
            }
            else
            {
                w[wi].insert(int(rng.bounded(quint32(w[wi].size() + 1))), tricky[rng.bounded(quint32(tricky.size()))]);
            }

            lines[li] = w.join(u' ');
        }
        }

        return lines.join(u'\n');
    }

    QStringList m_words;
};

class TstUdsCorpus : public QObject
{
public:
    // Every recorded script, mutated the ways script authors and attackers get things wrong, compiles to the same
    // diagnostics and program with the compiler as with its frozen Qt reference (reference/QtCompiler.cpp).
    void compilerMatchesTheQtReferenceOnMutatedScripts()
    {
        Corpus c;
        QString why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), qPrintable(why));
        Trees trees(c);
        Mutator mutator(c);
        QRandomGenerator rng(20261219);
        const int perRecord = qEnvironmentVariableIntValue("UPDRAFT_UDS_DIFF_ROUNDS") > 0
                                  ? qEnvironmentVariableIntValue("UPDRAFT_UDS_DIFF_ROUNDS")
                                  : 2;
        int failures = 0, compiled = 0, refused = 0;

        for (const Json& r : c.records)
        {
            Replay p = Replay::prepare(r, trees, c);
            for (int i = 0; i < perRecord; ++i)
            {
                const std::string src = mutator.mutate(rng, p.source);
                const uds::CompileResult got = uds::compileSource(p.name, src, p.options);
                const uds::CompileResult want = uds::reference::compileSource(p.name, src, p.options);
                QStringList w, h;

                for (const auto& d : want.diagnostics)
                {
                    w << QString::fromStdString(d.toString());
                }

                for (const auto& d : got.diagnostics)
                {
                    h << QString::fromStdString(d.toString());
                }

                const std::string wp = want.program ? want.program->dump() : std::string(),
                                  hp = got.program ? got.program->dump() : std::string();
                (got.ok() ? compiled : refused)++;

                if (w == h && wp == hp)
                {
                    continue;
                }

                if (++failures <= 5)
                {
                    qWarning().noquote() << "DIFFERS" << q(r, "name")
                                         << "\n source:" << QString::fromStdString(src).left(2000)
                                         << "\n want:" << w.join(" | ") << "\n have:" << h.join(" | ")
                                         << (wp == hp ? QString()
                                                      : "\n program differs at:\n " +
                                                            firstDifference(QString::fromStdString(wp),
                                                                            QString::fromStdString(hp)));
                }
            }
        }

        qInfo("differential: %d compiled, %d rejected", compiled, refused);
        REQUIRE_MESSAGE((compiled > 500 && refused > 500),
                        "the mutations should leave many scripts valid and break many");
        UPDRAFT_COMPARE(failures, 0);
    }

    // Short scripts aimed at the places where Qt text, path and wildcard rules differ from naive byte handling. The
    // frozen Qt compiler is the oracle: both must give the same diagnostics and program. Activation URLs are the one
    // deliberate difference (base::Url, not QUrl); tst_uds_compile pins them.
    void compilerMatchesTheQtReferenceOnTrapScripts()
    {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const QString pay = QFileInfo(dir.path()).canonicalFilePath() + "/payload";

        for (const char* d : { "", "/sub", "/sub/deep", "/bin", "/art" })
        {
            REQUIRE(QDir().mkpath(pay + d));
        }

        const QStringList files =
        {
            "a.txt", "B.TXT", QString::fromUtf8("\xF0\x9F\x98\x80.txt"), QString(QChar(0xF900)) + ".txt",
            QString("e") + QChar(0x301) + ".txt", ".x", ".png", "sub/c.txt", "sub/deep/d.txt", "sub/.h", "bin/app",
            "art/logo.png", "art/side.JPG", "README.txt", "a%1.txt", "sp ace.txt", "[x].txt"
        };

        for (const QString& n : files)
        {
            QFile f(pay + "/" + n);
            REQUIRE_MESSAGE(f.open(QIODevice::WriteOnly), qPrintable(n));
            f.write(n.toUtf8());
        }

        QFile::setPermissions(pay + "/bin/app", QFile::permissions(pay + "/bin/app") | QFileDevice::ExeOwner);
        REQUIRE(QDir().mkpath(pay + "/links"));
        REQUIRE(QFile::link(pay + "/a.txt", pay + "/links/to-a"));
        REQUIRE(QFile::link(pay + "/missing", pay + "/links/broken"));
        REQUIRE(QFile::link(pay + "/a.txt", pay + "/top-link.txt"));
        REQUIRE(QFile::link(pay + "/nowhere", pay + "/top-broken.txt"));

        const QString hdr = "Product \"p\"\nVersion \"1.0.0\"\n";
        const auto inSection = [&](const QString& body)
        {
            return hdr + "Var A\nSection \"s\" S1\n" + body + "\nSectionEnd\n";
        };

        QStringList scripts;

        // upper and lower case beyond ASCII
        for (const QString& v :
             {
                 QString::fromUtf8("\xEF\xAC\x81le"),
                 QString::fromUtf8("stra\xC3\x9F"
                                   "e"),
                 QString::fromUtf8("\xC4\xB1x"), QString::fromUtf8("\xC5\xBFx"), QString::fromUtf8("\xE2\x84\xAAx"),
                 QString::fromUtf8("\xC4\xB0x"), QString::fromUtf8("x\xCE\xA3")
             })
        {
            scripts << hdr + "Var " + v + "\nSection \"s\"\nStrCpy $" + v + " 1\nDetailPrint \"$" + v +
                           "\"\nSectionEnd\n";
        }

        for (const QString& sd :
        {
            QString::fromUtf8("\xC4\xB1"
                              "dok"),
            QString("idok"), QString::fromUtf8("IDO\xE2\x84\xAA"),
            QString::fromUtf8("\xC5\xBF"
                              "x")
        })
        {
            scripts << inSection("MessageBox mb_ok \"x\" /SD " + sd)
                    << inSection("MessageBox " +
                                 QString::fromUtf8("mb_\xC4\xB1"
                                                   "conquestion") +
                                 " \"x\" /SD IDOK");
        }

        scripts << inSection(QString::fromUtf8("DeleteRegKe\xE2\x84\xAA HKLM \"x\""))
                << inSection(QString::fromUtf8("DETAILPR\xC4\xB0NT \"x\""))
                << inSection(QString::fromUtf8("detailpr\xC4\xB1nt \"x\""))
                << hdr + "Var A\nPage custom \"p\"\nField " + QString::fromUtf8("chec\xE2\x84\xAA") +
                       " A \"l\"\nPageEnd\n"
                << hdr + "Var A\nVar B\nPage custom \"p\"\nField check A \"l\"\nField text B \"m\" /if " +
                       QString::fromUtf8("\xC4\xB1") + "a\nPageEnd\n"
                << inSection("Goto L" + QString::fromUtf8("\xE2\x84\xAA") + "\nLk:")
                << inSection("Goto Lk\nLK:\nDetailPrint \"x\"");

        // platform suffixes and callbacks compared with case folding
        for (const QString& s :
        {
            QString::fromUtf8(".maco\xC5\xBF"), QString::fromUtf8(".window\xC5\xBF"), QString(".LINUX"),
            QString(".linux.windows"), QString(".windows.linux"), QString(".macos.macos"),
            QString::fromUtf8(".linu\xC3\x97")
        })
        {
            scripts << inSection("DetailPrint" + s + " \"x\"") << hdr + "InstallDir" + s + " \"/x\"\n"
                    << hdr + "WizardColor" + s + " \"#aabbcc\"\n";
        }

        scripts << hdr + ".windows \"x\"\n" << hdr + "x.windows\n";

        for (const QString& fn :
             {
                 QString::fromUtf8(".onIn\xC5\xBFtSuccess"), QString(".ONINIT"), QString::fromUtf8("UN.onInit"),
                 QString("un.s1"), QString("Un.S1"), QString("un.nosuch"),
                 QString::fromUtf8("un.\xC5\xBF"
                                   "1"),
                 QString("un."), QString(".bogus")
             })
        {
            scripts << hdr + "Function " + fn + "\nFunctionEnd\nSection \"s\" S1\nSectionEnd\nSection \"" +
                           QString::fromUtf8("\xC5\xBF") + "2\"\nSectionEnd\n";
        }

        // paths: UTF-16 indexing, resource paths, cleaning
        for (const QString& p :
             {
                 QString::fromUtf8("\xC3\xA9:x"), QString::fromUtf8("\xF0\x9F\x98\x80:x"), QString(":x"),
                 QString("a//..//../x"), QString("a//b"), QString("./a.txt"), QString("a/./../a.txt"),
                 QString("sub//c.txt"), QString("..x"), QString("/abs"), QString("c:/x"), QString("sub\\c.txt"),
                 QString("..//../x"), QString("a/b/../../.."), QString("x/.."), QString(".."), QString(".")
             })
        {
            scripts << hdr + "Requires runtime dotnet /installer \"" + p + "\"\n"
                    << inSection("File \"" + p + "\"") << hdr + "WizardIcon \"" + p + "\"\n"
                    << inSection("File /oname=" + p + " \"a.txt\"");
        }

        for (const QString& img :
             {
                 QString(".png"), QString("art/logo.png"), QString("art/side.JPG"), QString("art/side.jpg"),
                 QString("art/x.png"), QString("a.txt"), QString::fromUtf8("art/logo.p\xE2\x84\xAAg"),
                 QString("links/to-a"), QString("top-link.txt")
             })
        {
            scripts << hdr + "WizardImage \"" + img + "\"\n";
        }

        // wildcards and payload listing
        for (const QString& pat :
        {
            QString("*.TXT"), QString("*.txt"), QString("*"), QString("?.txt"), QString("sub/*"), QString("*/c.txt"),
            QString("[ab].txt"), QString("[!a].txt"), QString("[]].txt"), QString("[a-c].TXT"), QString("[x].txt"),
            QString("\\[x].txt"), QString("a%1.txt"), QString("sp ace.txt"), QString("{a,b}.txt"),
            QString("a.txt|B.TXT"), QString("(a).txt"), QString("a+.txt"), QString("^a.txt"), QString("$a.txt"),
            QString("[/].txt"), QString("[a"), QString("E") + QChar(0x301) + ".txt", QString(QChar(0xE9)) + ".txt",
            QString::fromUtf8("\xF0\x9F\x98\x80.TXT"), QString("top-*"), QString("links"), QString(".x"), QString(".*")
        })
        {
            scripts << inSection("File \"" + pat + "\"") << inSection("File /r \"" + pat + "\"")
                    << inSection("File /r /x \"" + pat + "\" \"sub\"") << inSection("File /r /x \"" + pat + "\" \"*\"");
        }

        scripts << inSection("File /r \"links\"") << inSection("File /r \"sub\" \"sub\"")
                << inSection("File /oname=x.txt \"*.txt\"") << inSection("File /oname=x.txt /r \"a.txt\"")
                << inSection("File \"a.txt\" \"A.TXT\"") << inSection("File /r /x \"*.txt\" /x \"deep\" \"sub\"");

        // timeouts, sizes, versions and commands
        for (const QString& t :
        {
            QString(" 5"), QString("+5"), QString("5 "), QString("-1"), QString("120"), QString("121"),
            QString("4294967297"), QString("0x10"), QString("1e1"), QString::fromUtf8("\xD9\xA5"), QString("05"),
            QString("")
        })
        {
            scripts << hdr + "Var K\nActivation \"https://h/v1/activate\" /page p /key K /timeout \"" + t +
                           "\"\nPage custom \"p\"\nField text K \"k\"\nPageEnd\n";
        }

        for (const QString& s :
        {
            QString("500MB"), QString("1.5 GB"),
            QString::fromUtf8("10\xE2\x84\xAA"
                              "B"),
            QString("10kb"), QString("10 tb"), QString("10"), QString("99999999999999999999TB"),
            QString("1.TB"), QString("0.0000001MB"), QString::fromUtf8("1\xC2\xA0MB"),
            QString("1\tMB"), QString("12 B"), QString("1,5MB")
        })
        {
            scripts << hdr + "Requires diskspace \"" + s + "\"\n";
        }

        for (const QString& s :
        {
            QString("windows>=10.0"), QString::fromUtf8("maco\xC5\xBF"), QString("LINUX>=1"), QString("linux>=1."),
            QString("macos>=a")
        })
        {
            scripts << hdr + "Requires os \"" + s + "\"\n";
        }

        for (const QString& s :
        {
            QString("git>=2.3"), QString("git"), QString("g>=t>=1"), QString(">=1"), QString("a.b+c-d>=1.2.3"),
            QString("git>="), QString::fromUtf8("g\xC3\xAFt")
        })
        {
            scripts << hdr + "Requires command \"" + s + "\"\n";
        }

        for (const QString& v :
             { QString("1.0.0-rc.1+b"), QString("01.0.0"), QString("1.0"), QString::fromUtf8("1.0.\xD9\xA5") })
        {
            scripts << "Product \"p\"\nVersion \"" + v + "\"\n"
                    << inSection("${If} \"1.0.0\" V< \"" + v + "\"\nDetailPrint \"x\"\n${EndIf}");
        }

        // ids, names and messages built from user text
        for (const QString& fn :
        {
            QString("f%0"), QString("f%L1"), QString("f%05"), QString("f%99"), QString("f%100"), QString("f%1%1"),
            QString("f%"), QString("f%L")
        })
        {
            scripts << hdr + "Function " + fn + "\nDelete \"y\"\nFunctionEnd\nRequires check " + fn + "\n";
        }

        scripts
            << hdr +
                   "Function f%1\nDetailPrint \"x\"\nDelete \"y\"\nFunctionEnd\nVar A\nPage custom \"p\" /validate f%1\nField text A \"a\"\nPageEnd\n"
            << hdr + "Function f%2\nDelete \"y\"\nFunctionEnd\nRequires check f%2\n"
            << hdr + "Section \"" + QString::fromUtf8("\xC5\xBF") + "\" " +
                   QString::fromUtf8("\xC4\xB1"
                                     "d") +
                   "\nSectionEnd\nSection \"t\" ID\nSectionEnd\n"
            << hdr + "Section \"a\" " +
                   QString::fromUtf8("stra\xC3\x9F"
                                     "e") +
                   "\nSectionEnd\nSection \"b\" STRASSE\nSectionEnd\n"
            << hdr + "LangString " +
                   QString::fromUtf8("stra\xC3\x9F"
                                     "e") +
                   " en \"x\"\nLangString STRASSE de \"y\"\n"
            << hdr + "LangString L EN \"x\" " + QString::fromUtf8("d\xE2\x84\xAA") + " \"y\"\n"
            << hdr + "LangString L en \"x\" EN \"y\"\n"
            << hdr + "LangString L pt-BR \"x\" PT-br \"y\"\n"
            << hdr + "Page " + QString::fromUtf8("WELCOME") + "\nPage " + QString::fromUtf8("\xE2\x84\xAA") + "\n"
            << hdr +
                   "Var A\nPage custom \"Id\"\nField text A \"a\"\nPageEnd\nPage custom \"ID\"\nField text A \"a\"\nPageEnd\n"
            << hdr + "Var A\nPage custom \"" + QString::fromUtf8("I\xC4\xB0") + "\"\nField text A \"a\"\nPageEnd\n"
            << hdr + "RequestExecutionLevel " + QString::fromUtf8("ADM\xC4\xB0N") + "\n"
            << hdr + "RequestExecutionLevel USER\n"
            << hdr + "Var A\nActivation \"https://h/v1/activate\" /page P /key " + QString::fromUtf8("\xC4\xB1") +
                   "a /offline ALLOW\nPage custom \"p\"\nField text " + QString::fromUtf8("\xC4\xB1") +
                   "a \"k\"\nPageEnd\n"
            << hdr + "Var IA\nActivation \"https://h/v1/activate\" /page P /key " + QString::fromUtf8("\xC4\xB1") +
                   "a /out \"ia|" + QString::fromUtf8("\xC4\xB1") +
                   "a\"\nPage custom \"p\"\nField text IA \"k\"\nPageEnd\n"
            << inSection(QString("\xEF\xBB\xBF") + "DetailPrint \"x\"") << inSection("DetailPrint \"\xEF\xBB\xBFx\"")
            << inSection("DetailPrint \xEF\xBB\xBF\"x\"") << inSection("DetailPrint /nofail \"x\"")
            << inSection("CopyFiles /SILENT=1 \"a\" \"b\"") << inSection("Delete /=x \"a\"")
            << inSection("${iF} 1 == 1\nDetailPrint \"x\"\n${endif}")
            << inSection("${If} ${FileExists} \"x%1\"\n${EndIf}")
            << inSection("${ForEach} $" + QString::fromUtf8("\xC4\xB1") + " 1 2\n${EndForEach}")
            << inSection("${ForEach} $a 1 2\n${EndForEach}");

        uds::CompileOptions o;
        o.payloadDir = pay.toStdString();
        o.includeRoot = dir.path().toStdString();
        int failures = 0, compiled = 0;

        for (const char* target : { "linux-x64", "macos-arm64", "windows-x64" })
        {
            o.target = *uds::Target::parse(target);

            for (const QString& script : std::as_const(scripts))
            {
                for (const bool withPayload : { true, false })
                {
                    uds::CompileOptions oo = o;

                    if (!withPayload)
                    {
                        oo.payloadDir.clear();
                    }

                    const std::string src = script.toStdString();
                    const auto got = uds::compileSource("trap.uds", src, oo),
                               want = uds::reference::compileSource("trap.uds", src, oo);
                    QStringList w, h;

                    for (const auto& d : want.diagnostics)
                    {
                        w << QString::fromStdString(d.toString());
                    }

                    for (const auto& d : got.diagnostics)
                    {
                        h << QString::fromStdString(d.toString());
                    }

                    const std::string wp = want.program ? want.program->dump() : std::string(),
                                      hp = got.program ? got.program->dump() : std::string();
                    compiled += got.ok();

                    if (w == h && wp == hp)
                    {
                        continue;
                    }

                    if (++failures <= 8)
                    {
                        qWarning().noquote()
                            << "DIFFERS" << target << "\n source:" << script << "\n want:" << w.join(" | ")
                            << "\n have:" << h.join(" | ")
                            << (wp == hp ? QString()
                                         : "\n program differs at:\n " +
                                               firstDifference(QString::fromStdString(wp), QString::fromStdString(hp)));
                    }
                }
            }
        }

        qInfo("trap scripts: %lld, %d compiled", qint64(scripts.size()) * 6, compiled);
        UPDRAFT_COMPARE(failures, 0);
    }
};

UPDRAFT_CASE(TstUdsCorpus, compilerMatchesTheQtReferenceOnMutatedScripts)
UPDRAFT_CASE(TstUdsCorpus, compilerMatchesTheQtReferenceOnTrapScripts)

#include "updraft/base/CommandLine.h"

#include <QtTest>

using updraft::base::CommandLine;

class TstBaseCmdline : public QObject {
    Q_OBJECT
    static CommandLine make()
    {
        CommandLine c("tool", "A tool");
        c.add({"port", "port", "Port.", "8444"}).add({"verbose", "", "Talk more.", ""}).add({"name", "text", "A name.", ""});
        return c;
    }
    static bool run(CommandLine &c, std::vector<const char *> args, std::string *err)
    {
        args.insert(args.begin(), "tool");
        return c.parse(int(args.size()), args.data(), err);
    }

private slots:
    void parsesValuesFlagsAndDefaults()
    {
        CommandLine c = make();
        std::string err;
        QVERIFY(run(c, {"--port", "0", "--verbose", "--name=a=b"}, &err));
        QCOMPARE(c.value("port"), std::string("0"));
        QVERIFY(c.isSet("verbose"));
        QCOMPARE(c.value("name"), std::string("a=b"));
        CommandLine d = make();
        QVERIFY(run(d, {}, &err));
        QCOMPARE(d.value("port"), std::string("8444"));
        QVERIFY(!d.isSet("port") && !d.isSet("verbose"));
        QCOMPARE(d.value("name"), std::string());
        QVERIFY(run(d, {"--name", "--port"}, &err));   // a value may look like an option
        QCOMPARE(d.value("name"), std::string("--port"));
    }

    void refusesWhole()
    {
        const std::vector<std::vector<const char *>> bad = {{"--nope"}, {"--port"}, {"--verbose=1"}, {"stray"}, {"-p", "1"},
                                                            {"--port", "1", "--port=2"}, {"--"}, {"--=x"}};
        for (const auto &args : bad) {
            CommandLine c = make();
            std::string err;
            QVERIFY(!run(c, args, &err));
            QVERIFY(!err.empty());
        }
    }

    void help()
    {
        CommandLine c = make();
        std::string err;
        QVERIFY(run(c, {"-h"}, &err));
        QVERIFY(c.helpRequested());
        const std::string text = c.helpText();
        QVERIFY(text.find("Usage: tool [options]") == 0);
        QVERIFY(text.find("--port <port>") != std::string::npos);
        QVERIFY(text.find("--verbose") != std::string::npos);
    }
};

QTEST_GUILESS_MAIN(TstBaseCmdline)
#include "tst_base_cmdline.moc"

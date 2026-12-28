#include "RolloutPlansWorld.h"

#include "../../../apps/updraft-fleet-server/FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/publish/PolicyEditor.h"

#include <QDir>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTemporaryDir>
#include <QObject>
#include <QUrl>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <QtQml/qqmlregistration.h>
#include <QNetworkRequest>

using namespace updraft;

RolloutPlansWorld::RolloutPlansWorld()
{
    FleetServer::Options options;
    options.http.port = 0;
    options.adminToken = "admin";

    server = std::make_unique<FleetServer>(options);

    QString err;

    REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
    REQUIRE(base::Fs::writeFileAtomic(keyFile().toStdString(), base::Crypto::toBase64(keys.secretKey)));

    publish::PolicyEditor editor = publish::PolicyEditor::empty();

    REQUIRE(editor.promote("acme-app", "stable", "2.0.0").empty());

    const auto result = editor.finish(keys.secretKey, nullptr);

    REQUIRE((publish::PolicyFile{ result->json, result->signature }.write(policyFile(), nullptr)));
}

void RolloutPlansWorld::post(base::Json entry)
{
    base::Json list = base::Json::Array{};

    list.push(std::move(entry));

    QNetworkRequest request(url().resolved(QUrl("/v1/report")));

    request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));

    const std::string body = base::Json().set("reports", std::move(list)).dump();

    request.setRawHeader("Authorization", QByteArray::fromStdString(updraft::test::TestMachines::authorization(
                                              "POST", request.url().toString().toStdString(), body)));

    QNetworkReply* rep = nam.post(request, QByteArray::fromStdString(body));
    QEventLoop loop;

    QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    UPDRAFT_COMPARE(int(base::Json::parse(rep->readAll().toStdString())->operator[]("accepted").asInt()), 1);
    rep->deleteLater();
}

void RolloutPlansWorld::state(int i, const std::string& version)
{
    base::Json groups = base::Json::Array{};
    base::Json products = base::Json::Array{};

    groups.push(i < 4 ? "canary" : "office");
    products.push(base::Json()
                      .set("product", "acme-app")
                      .set("installed", version)
                      .set("channel", "stable")
                      .set("install_mode", "auto"));
    post(base::Json()
             .set("type", "state")
             .set("machine", machine(i))
             .set("host_groups", std::move(groups))
             .set("products", std::move(products)));
}

void RolloutPlansWorld::installed(int i, const std::string& outcome)
{
    post(base::Json()
             .set("machine", machine(i))
             .set("product", "acme-app")
             .set("from", "2.0.0")
             .set("version", "2.1.0")
             .set("kind", "update")
             .set("outcome", outcome)
             .set("error_code", outcome == "succeeded" ? "" : "health"));
    state(i, outcome == "succeeded" ? "2.1.0" : "2.0.0");
}

void RolloutPlansWorld::result(int i, const std::string& command, const std::string& outcome)
{
    post(base::Json()
             .set("type", "command_result")
             .set("machine", machine(i))
             .set("command", command)
             .set("outcome", outcome)
             .set("code", outcome == "applied" ? "" : "exit")
             .set("final", true)
             .set("exit_code", 0)
             .set("bytes", 0)
             .set("checks", base::Json::Array{}));
}

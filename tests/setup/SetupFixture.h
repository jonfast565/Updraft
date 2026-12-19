#pragma once
#include "../support/TestUtil.h"
#include "updraft/package/Package.h"
#include "updraft/core/QtText.h"
#include "updraft/uds/Compiler.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QString>
#include <QTest>

// Builds the example package for the host platform into `outPath`.
inline bool buildHelloPackage(const QString &outPath, QString *why)
{
    using namespace updraft;
    const QString example = QStringLiteral(EXAMPLE_DIR);
    uds::CompileOptions co;
#if defined(Q_OS_MACOS)
    co.target = *uds::Target::parse(QSysInfo::currentCpuArchitecture() == u"arm64" ? "macos-arm64" : "macos-x64");
#elif defined(Q_OS_WIN)
    co.target = *uds::Target::parse("windows-x64");
#else
    co.target = *uds::Target::parse("linux-x64");
#endif
    co.payloadDir = updraft::test::u8(example + "/payload");
    const auto r = uds::compileFile(updraft::test::u8(example + "/hello.uds"), co);
    if (!r.ok()) {
        QStringList l;
        for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
        *why = l.join('\n');
        return false;
    }
    pkg::PackageInfo info{1, r.program->product.toStdString(), r.program->version.toStdString(), co.target.id()};
    const auto b = pkg::Package::build((outPath).toStdString(), info, QtBytes::view(QJsonDocument(r.program->toJson()).toJson(QJsonDocument::Compact)), {}, co.payloadDir);
    if (!b) { *why = QString::fromStdString(b.error().message); return false; }
    return true;
}

// Builds a package for the host platform from script text and a payload directory.
inline bool buildPackageFrom(const QByteArray &script, const QString &payloadDir, const QString &outPath, QString *why)
{
    using namespace updraft;
    uds::CompileOptions co;
#if defined(Q_OS_MACOS)
    co.target = *uds::Target::parse(QSysInfo::currentCpuArchitecture() == u"arm64" ? "macos-arm64" : "macos-x64");
#elif defined(Q_OS_WIN)
    co.target = *uds::Target::parse("windows-x64");
#else
    co.target = *uds::Target::parse("linux-x64");
#endif
    co.payloadDir = updraft::test::u8(payloadDir);
    const auto r = uds::compileSource("t.uds", script, co);
    if (!r.ok()) {
        QStringList l;
        for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
        *why = l.join('\n');
        return false;
    }
    pkg::PackageInfo info{1, r.program->product.toStdString(), r.program->version.toStdString(), co.target.id()};
    const auto b = pkg::Package::build((outPath).toStdString(), info, QtBytes::view(QJsonDocument(r.program->toJson()).toJson(QJsonDocument::Compact)), {}, (payloadDir).toStdString());
    if (!b) { *why = QString::fromStdString(b.error().message); return false; }
    return true;
}

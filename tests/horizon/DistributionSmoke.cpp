// SPDX-License-Identifier: GPL-3.0-only
// Exercise the exact downloaded archive, then check the same code used by first-run setup.
#include "horizon/HorizonDistribution.h"
#include "horizon/HorizonLaunchSpec.h"
#include "horizon/HorizonPortable.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QDebug>
#include "../TestPaths.h"

#define VERIFY(expr) do { if (!(expr)) { qCritical() << "failed at" << __LINE__ << #expr; return 1; } } while (false)
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    using namespace HorizonDistribution;
    QTemporaryDir scratch(testTemporaryPath());
    VERIFY(scratch.isValid());
    const auto work = scratch.filePath("sandbox with spaces");
    VERIFY(QDir().mkpath(work));
    VERIFY(QDir::setCurrent(work));
    const auto engine = managedRoot();
    const auto pin = release();
    const auto data = app.arguments().value(1, bundledData());
    const auto archive = data + "/" + pin.name;
    auto wrong = pin;
    wrong.sha256 = QByteArray(64,'0');
    VERIFY(!extract(archive, engine, wrong).isEmpty());
    VERIFY(!QFileInfo::exists(engine));
    const auto error = extract(archive, engine, pin);
    if (!error.isEmpty())
        qCritical() << error;
    VERIFY(error.isEmpty());
    HorizonLaunchSpec spec;
    spec.buildDirectory = engine;
    spec.gameDirectory = work;
    VERIFY(spec.minecraftVersion() == "26.4.1");
    VERIFY(spec.validateProfile().isEmpty());
    VERIFY(!spec.validate().isEmpty());
    for (const auto& file : { spec.preparer(), spec.executable() }) {
        QProcess proc;
        proc.setWorkingDirectory(work);
        proc.start(file, {"--launch-api"});
        VERIFY(proc.waitForFinished(120000));
        qInfo().noquote() << proc.readAllStandardError();
        VERIFY(proc.exitCode() == 0 && proc.exitStatus() == QProcess::NormalExit);
        const auto json = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
        VERIFY(json["minecraft"] == QStringLiteral("26.4.1"));
        VERIFY(json["launch_api"].toString().startsWith("0.1."));
    }
    const auto collection = app.arguments().value(2, data);
    const auto issue = installCollection(collection, work);
    if (!issue.isEmpty())
        qCritical() << issue;
    VERIFY(issue.isEmpty());
    VERIFY(!installCollection(collection, work).isEmpty());
    QJsonObject result;
    auto manage = [&](const QString& action, QJsonObject args = {}) {
        return HorizonPortable::manage(work,collection,action,args,result).isEmpty();
    };
    VERIFY(manage("mods-list"));
    const auto mods = result["mods"].toArray();
    VERIFY(!mods.isEmpty());
    for (const auto& entry : mods) {
        VERIFY(entry.toObject()["enabled"].toBool());
        VERIFY(entry.toObject()["kind"] == QStringLiteral("WebAssembly"));
    }
    VERIFY(manage("catalog"));
    VERIFY(mods.size() == result["mods"].toArray().size());
    const auto id = mods.first().toObject().value("id");
    VERIFY(manage("mod-toggle", {{"id",id},{"enabled",false}}));
    VERIFY(manage("mods-list"));
    VERIFY(!result["mods"].toArray().first().toObject()["enabled"].toBool());
    VERIFY(manage("mod-remove", {{"id",id}}));
    VERIFY(manage("mod-install", {{"id",id}}));
    VERIFY(!manage("mod-install", {{"id","../../invalid"}}));
    qInfo() << pin.name << mods.size() << "mods, engine API, enable, disable, remove, reinstall OK";
    return 0;
}

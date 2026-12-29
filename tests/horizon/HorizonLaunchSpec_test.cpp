// SPDX-License-Identifier: GPL-3.0-only
#include "horizon/HorizonLaunchSpec.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "../TestPaths.h"
#include <QTest>

class HorizonLaunchSpecTest : public QObject {
    Q_OBJECT
    static void write(const QString& path, const QByteArray& bytes)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }
    static HorizonLaunchSpec fixture(const QString& root)
    {
        HorizonLaunchSpec spec;
        spec.buildDirectory = root + "/engine with spaces";
        spec.gameDirectory = root + "/isolated world";
        spec.playerName = "Tea_Player";
        write(spec.buildDirectory + "/research-lock.json", R"({"minecraft":{"version":"26.3"}})");
        write(spec.resourcesDirectory() + "/horizon-resources.json", R"({"schema":7,"minecraft":"26.3"})");
        write(spec.executable(), "native executable fixture");
        QFile::setPermissions(spec.executable(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        write(spec.preparer(), "preparer fixture");
        QFile::setPermissions(spec.preparer(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return spec;
    }
   private slots:
    void launchesWithOnlyALocalName()
    {
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        QVERIFY2(spec.validate().isEmpty(), qPrintable(spec.validate()));
        const auto args = spec.arguments();
        QCOMPARE(args.at(args.indexOf("--name") + 1), QString("Tea_Player"));
        QVERIFY(!args.contains("--session-file"));
        QVERIFY(!args.contains("--session-stdin"));
        QCOMPARE(args.at(args.indexOf("--game-dir") + 1), spec.gameDirectory);
        QCOMPARE(args.at(args.indexOf("--resources") + 1), spec.resourcesDirectory());
    }
    void missingResourcesNeverValidate()
    {
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        QFile::remove(spec.resourcesDirectory() + "/horizon-resources.json");
        QVERIFY(!spec.validate().isEmpty());
    }
    void invalidNamesFail_data()
    {
        QTest::addColumn<QString>("name");
        for (const auto& name : { "", "ab", "a name", "abcdefghijklmnopq", "user;exit", "téa" })
            QTest::newRow(name) << QString::fromUtf8(name);
    }
    void invalidNamesFail()
    {
        QFETCH(QString, name);
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        spec.playerName = name;
        QVERIFY(!spec.validate().isEmpty());
    }
    void preservesArgumentBoundaries()
    {
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        spec.extraArguments = { "--world", "Tea World", "--seed", "42" };
        QVERIFY(spec.validate().isEmpty());
        QCOMPARE(spec.arguments().at(1), QString("Tea World"));
        QCOMPARE(spec.arguments().count(spec.gameDirectory), 2);  // game directory and log home
    }
    void rejectsIdentityAndIsolationOverrides_data()
    {
        QTest::addColumn<QString>("argument");
        for (const auto& arg :
             { "--session-file", "--session-stdin", "--name=Other", "--game-dir", "--home", "--resources", "--player-dir" })
            QTest::newRow(arg) << QString(arg);
    }
    void rejectsIdentityAndIsolationOverrides()
    {
        QFETCH(QString, argument);
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        spec.extraArguments = { argument };
        QVERIFY(!spec.validate().isEmpty());
    }
    void rejectsVersionPathTraversal()
    {
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        write(spec.buildDirectory + "/research-lock.json", R"({"minecraft":{"version":"../../outside"}})");
        QVERIFY(!spec.validate().isEmpty());
    }
    void rejectsMismatchedResources()
    {
        QTemporaryDir temp(testTemporaryPath());
        auto spec = fixture(temp.path());
        write(spec.resourcesDirectory() + "/horizon-resources.json", R"({"minecraft":"26.2"})");
        QVERIFY(!spec.validate().isEmpty());
    }
};
QTEST_GUILESS_MAIN(HorizonLaunchSpecTest)
#include "HorizonLaunchSpec_test.moc"

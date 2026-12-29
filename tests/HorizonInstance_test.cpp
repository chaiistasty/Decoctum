// SPDX-License-Identifier: GPL-3.0-only
#include "horizon/HorizonInstance.h"
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include "TestPaths.h"
#include "horizon/HorizonCreationTask.h"
#include "launch/LaunchTask.h"
#include "settings/INISettingsObject.h"

class HorizonInstanceTest : public QObject {
    Q_OBJECT
    static void write(const QString& path, const QByteArray& bytes, bool executable = false)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        if (executable)
            QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }
    static void globals(INISettingsObject& settings)
    {
        for (const auto* key : { "ShowGameTime", "RecordGameTime", "ShowConsole", "AutoCloseConsole", "ShowConsoleOnError",
                                 "LogPrePostOutput", "ConsoleOverflowStop" })
            settings.registerSetting(QString(key), false);
        for (const auto* key : { "PreLaunchCommand", "WrapperCommand", "PostExitCommand" })
            settings.registerSetting(QString(key), QString());
        settings.registerSetting("ConsoleMaxLines", 10000);
    }
    static void engine(const QString& root, const QByteArray& script, const QByteArray& checker = "#!/bin/sh\nexit 0\n")
    {
        write(root + "/horizon-client", script, true);
        write(root + "/horizon-prepare", checker, true);
        write(root + "/research-lock.json", R"({"minecraft":{"version":"26.3"}})");
        write(root + "/.local/horizon-client/26.3/horizon-resources.json", R"({"minecraft":"26.3"})");
    }
   private slots:
    void initTestCase()
    {
        qRegisterMetaType<LaunchTask*>("LaunchTask*");
#ifdef Q_OS_WIN
        QSKIP("These process fixtures require /bin/sh; Windows process acceptance tests are required before a Windows release.");
#endif
    }
    void createsPersistentNativeInstance()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("build");
        engine(build, "#!/bin/sh\nexit 0\n");
        HorizonCreationTask task(build, "Tea_Player", "--render-distance 4");
        task.setParentSettings(&global);
        task.setStagingPath(temp.filePath("instance"));
        task.setName("Native Tea");
        QSignalSpy done(&task, &Task::finished);
        task.start();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY2(task.wasSuccessful(), qPrintable(task.failReason()));
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance/instance.cfg")),
                                 temp.filePath("instance"));
        QCOMPARE(instance.instanceType(), QString("Horizon"));
        QCOMPARE(instance.name(), QString("Native Tea"));
        QCOMPARE(instance.launchSpec().playerName, QString("Tea_Player"));
        QCOMPARE(instance.launchSpec().buildDirectory, build);
        QVERIFY(!instance.requiresAccount());
        QVERIFY(!instance.settings()->contains("JvmArgs"));
        QVERIFY(instance.canLaunch());
    }
    void launchesRealProcessWithoutSession()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("engine with spaces");
        engine(build, "#!/bin/sh\nprintf '%s\\n' \"$@\" > received-arguments.txt\nexit 0\n");
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        instance.settings()->set("HorizonBuild", build);
        auto* task = instance.createLaunchTask({}, {});
        connect(task, &LaunchTask::readyForLaunch, task, &LaunchTask::proceed);
        QSignalSpy done(task, &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QVERIFY2(task->wasSuccessful(), qPrintable(task->failReason()));
        QVERIFY(!instance.isRunning());
        QFile output(instance.gameRoot() + "/received-arguments.txt");
        QVERIFY(output.open(QIODevice::ReadOnly));
        const auto args = output.readAll().split('\n');
        QVERIFY(args.contains("Player"));
        QVERIFY(!args.contains("--session-file"));
        QVERIFY(!args.contains("--session-stdin"));
        QVERIFY(args.contains(instance.gameRoot().toUtf8()));
    }
    void creationRejectsIncompleteResources()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("build");
        engine(build, "#!/bin/sh\nexit 0\n", "#!/bin/sh\necho Missing terrain tables\nexit 2\n");
        HorizonCreationTask task(build, "Tea_Player", "");
        task.setParentSettings(&global);
        task.setStagingPath(temp.filePath("instance"));
        QSignalSpy done(&task, &Task::finished);
        task.start();
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!task.wasSuccessful());
        QVERIFY(task.failReason().contains("Missing terrain tables"));
        QVERIFY(!QFile::exists(temp.filePath("instance/instance.cfg")));
    }
    void notifiesConsoleForEveryNewLaunch()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("build");
        engine(build, "#!/bin/sh\nexit 0\n");
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        instance.settings()->set("HorizonBuild", build);
        QSignalSpy changed(&instance, &BaseInstance::launchTaskChanged);
        for (int launch = 1; launch <= 2; ++launch) {
            auto* task = instance.createLaunchTask({}, {});
            QCOMPARE(changed.count(), launch);
            QCOMPARE(qvariant_cast<LaunchTask*>(changed.last().at(0)), task);
            connect(task, &LaunchTask::readyForLaunch, task, &LaunchTask::proceed);
            QSignalSpy done(task, &Task::finished);
            task->start();
            QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
            QVERIFY(task->wasSuccessful());
        }
    }
    void failedPreparationNeverStartsTheGame()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("build");
        engine(build, "#!/bin/sh\ntouch should-not-exist\n", "#!/bin/sh\necho Missing terrain tables\nexit 2\n");
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        instance.settings()->set("HorizonBuild", build);
        auto* task = instance.createLaunchTask({}, {});
        connect(task, &LaunchTask::readyForLaunch, task, &LaunchTask::proceed);
        QSignalSpy done(task, &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QVERIFY(!task->wasSuccessful());
        QVERIFY(task->failReason().contains("Missing terrain tables"));
        QVERIFY(!QFile::exists(instance.gameRoot() + "/should-not-exist"));
        QVERIFY(!instance.isRunning());
    }
    void stopResetsRunningState()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("build");
        engine(build, "#!/bin/sh\nexec /bin/sleep 30\n");
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        instance.settings()->set("HorizonBuild", build);
        auto* task = instance.createLaunchTask({}, {});
        connect(task, &LaunchTask::readyForLaunch, task, &LaunchTask::proceed);
        QSignalSpy done(task, &Task::finished);
        task->start();
        QTRY_VERIFY_WITH_TIMEOUT(task->pid() > 0, 10000);
        QVERIFY(task->abort());
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QVERIFY(!instance.isRunning());
        QCOMPARE(task->pid(), qint64(-1));
    }
    void gameFailureRemainsVisible()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        const auto build = temp.filePath("build");
        engine(build, "#!/bin/sh\necho Native failure >&2\nexit 7\n");
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        instance.settings()->set("HorizonBuild", build);
        auto* task = instance.createLaunchTask({}, {});
        connect(task, &LaunchTask::readyForLaunch, task, &LaunchTask::proceed);
        QSignalSpy done(task, &Task::finished);
        task->start();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QVERIFY(!task->wasSuccessful());
        QVERIFY(task->failReason().contains("7"));
        QVERIFY(instance.hasCrashed());
        QVERIFY(!instance.isRunning());
    }
};
QTEST_GUILESS_MAIN(HorizonInstanceTest)
#include "HorizonInstance_test.moc"

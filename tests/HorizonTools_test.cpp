// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include "TestPaths.h"
#include "horizon/HorizonInstance.h"
#include "horizon/HorizonTools.h"
#include "settings/INISettingsObject.h"

class HorizonToolsTest : public QObject {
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
    static void engine(const QString& path)
    {
        write(path + "/horizon-client", "#!/bin/sh\nexit 0\n", true);
        write(path + "/horizon-prepare", "#!/bin/sh\nexit 0\n", true);
        write(path + "/research-lock.json", R"({"minecraft":{"version":"26.3"}})");
        write(path + "/.local/horizon-client/26.3/horizon-resources.json", R"({"minecraft":"26.3"})");
    }
    static void globals(INISettingsObject& settings)
    {
        for (const auto* key : {"ShowGameTime", "RecordGameTime", "ShowConsole", "AutoCloseConsole", "ShowConsoleOnError", "LogPrePostOutput", "ConsoleOverflowStop"})
            settings.registerSetting(key, false);
        for (const auto* key : {"PreLaunchCommand", "WrapperCommand", "PostExitCommand"})
            settings.registerSetting(key, QString());
        settings.registerSetting("ConsoleMaxLines", 10000);
    }
   private slots:
    void cleanup() { qunsetenv("DECOCTUM_HORIZON_TOOLS"); }
    void legacyProvenanceOnlyAppliesToItsOriginalBuild()
    {
        QTemporaryDir temp(testTemporaryPath());
        engine(temp.filePath("original"));
        engine(temp.filePath("rebuilt"));
        const auto path = temp.filePath("provenance.json");
        write(path, QJsonDocument(QJsonObject{{"base_build", temp.filePath("original")}}).toJson());
        QCOMPARE(HorizonTools::matchingProvenance(temp.filePath("original"), path), path);
        QVERIFY(HorizonTools::matchingProvenance(temp.filePath("rebuilt"), path).isEmpty());
    }
    void linkedStorageIsRejectedBeforeAnyWrite()
    {
#ifdef Q_OS_WIN
        QSKIP("Directory symlink fixture requires Unix.");
#endif
        for (const auto& relative : {QString(".decoctum"), QString(".decoctum/requests"), QString(".decoctum/logs"), QString(".decoctum/launcher")}) {
            QTemporaryDir temp(testTemporaryPath());
            INISettingsObject global(temp.filePath("global.cfg"));
            globals(global);
            HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
            const auto helper = temp.filePath("helper");
            write(helper, "#!/bin/sh\necho '{\"ok\":true}'\n", true);
            qputenv("DECOCTUM_HORIZON_TOOLS", helper.toUtf8());
            const auto linked = QDir(instance.gameRoot()).filePath(relative);
            QVERIFY(QDir().mkpath(QFileInfo(linked).absolutePath()));
            const auto outside = temp.filePath("outside");
            QVERIFY(QDir().mkpath(outside));
            QVERIFY(QFile::link(outside, linked));
            HorizonTools tools(&instance);
            QSignalSpy failed(&tools, &HorizonTools::failed);
            QVERIFY(!tools.start("mods-list"));
            QCOMPARE(failed.count(), 1);
            QVERIFY(!instance.isContentBusy());
            QVERIFY(QDir(outside).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
            QVERIFY(QDir(outside).removeRecursively());
            QVERIFY(QFileInfo(linked).isSymLink());
            failed.clear();
            QVERIFY(!tools.start("mods-list"));
            QCOMPARE(failed.count(), 1);
            QVERIFY(!QFileInfo::exists(outside));
        }
    }
    void packOrderUsesOnlyEnabledResourcePacks()
    {
        const QJsonObject a{{"id", "a.zip"}, {"enabled", true}, {"kind", "resource"}};
        const QJsonObject b{{"id", "b.zip"}, {"enabled", true}, {"kind", "resource"}};
        const QJsonObject disabled{{"id", "off.zip"}, {"enabled", false}, {"kind", "resource"}};
        const QJsonObject shader{{"id", "shader.zip"}, {"enabled", true}, {"kind", "shader"}};
        const auto ordered = HorizonTools::orderedResourcePacks({a, disabled, b, shader}, {"b.zip", "a.zip"});
        QCOMPARE(ordered, (QJsonArray{b, a, disabled}));
        QCOMPARE(HorizonTools::enabledResourceOrder(ordered), (QJsonArray{"b.zip", "a.zip"}));
    }
    void failedOrPartialBuildPreservesSelection()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        engine(temp.filePath("old"));
        engine(temp.filePath("new"));
        instance.settings()->set("HorizonBuild", temp.filePath("old"));
        for (const auto& result : {QJsonObject{{"ok", false}},
                                  QJsonObject{{"ok", true}, {"build_root", temp.filePath("new")}, {"left_out", QJsonArray{"broken"}}},
                                  QJsonObject{{"ok", true}, {"build_root", temp.filePath("new")}}}) {
            QVERIFY(!HorizonTools::activateBuild(&instance, result).isEmpty());
            QCOMPARE(instance.launchSpec().buildDirectory, temp.filePath("old"));
        }
    }
    void completeBuildKeepsRollback()
    {
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        engine(temp.filePath("new engine"));
        instance.settings()->set("HorizonBuild", temp.filePath("old"));
        QJsonObject result{{"ok", true}, {"build_root", temp.filePath("new engine")}, {"left_out", QJsonArray{}},
                           {"mod_ids", QJsonArray{"tea"}}};
        QVERIFY(HorizonTools::activateBuild(&instance, result).isEmpty());
        QCOMPARE(instance.launchSpec().buildDirectory, temp.filePath("new engine"));
        QCOMPARE(instance.settings()->get("HorizonPreviousBuild").toString(), temp.filePath("old"));
        instance.setRunning(true);
        QVERIFY(!HorizonTools::activateBuild(&instance, result).isEmpty());
    }
    void processReportsFailureAndMalformedOutput()
    {
#ifdef Q_OS_WIN
        QSKIP("Process fixture requires /bin/sh.");
#endif
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        const auto helper = temp.filePath("helper with spaces");
        qputenv("DECOCTUM_HORIZON_TOOLS", helper.toUtf8());
        for (const auto& script : {QByteArray("#!/bin/sh\necho '{\"ok\":false,\"error\":\"dependency conflict\"}'\nexit 2\n"),
                                  QByteArray("#!/bin/sh\necho 'not json'\n")}) {
            write(helper, script, true);
            HorizonTools tools(&instance);
            QSignalSpy failed(&tools, &HorizonTools::failed);
            QSignalSpy done(&tools, &HorizonTools::completed);
            QVERIFY(tools.start("mods-list"));
            QTRY_COMPARE(failed.count(), 1);
            QCOMPARE(done.count(), 0);
            QVERIFY(!tools.busy());
        }
    }
    void serializesInstanceOperationsAndCancels()
    {
#ifdef Q_OS_WIN
        QSKIP("Process fixture requires /bin/sh.");
#endif
        QTemporaryDir temp(testTemporaryPath());
        INISettingsObject global(temp.filePath("global.cfg"));
        globals(global);
        HorizonInstance instance(&global, std::make_unique<INISettingsObject>(temp.filePath("instance.cfg")), temp.path());
        engine(temp.filePath("build"));
        instance.settings()->set("HorizonBuild", temp.filePath("build"));
        const auto helper = temp.filePath("helper");
        write(helper, "#!/bin/sh\nexec /bin/sleep 30\n", true);
        qputenv("DECOCTUM_HORIZON_TOOLS", helper.toUtf8());
        HorizonTools first(&instance), second(&instance);
        QSignalSpy failed(&first, &HorizonTools::failed);
        instance.setRunning(true);
        QVERIFY(!first.start("mods-list"));
        instance.setRunning(false);
        failed.clear();
        QVERIFY(first.start("build"));
        QVERIFY(instance.isContentBusy());
        QVERIFY(!instance.canLaunch());
        QVERIFY(!second.start("pack-install"));
        QTest::qWait(100);
        first.cancel();
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!instance.isContentBusy());
        QVERIFY(instance.canLaunch());
        QFile log(first.logPath());
        QVERIFY(log.open(QIODevice::ReadOnly));
        QVERIFY(log.readAll().contains("build"));
    }
};
QTEST_GUILESS_MAIN(HorizonToolsTest)
#include "HorizonTools_test.moc"

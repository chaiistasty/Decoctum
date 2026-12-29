// SPDX-License-Identifier: GPL-3.0-only
#include <QAction>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include "Application.h"
#include "InstanceList.h"
#include "TestPaths.h"
#include "horizon/HorizonInstance.h"
#include "ui/InstanceWindow.h"
#include "ui/MainWindow.h"

class HorizonUiTest : public QObject {
    Q_OBJECT
   private slots:
    void nativeShortcutIsDisabled()
    {
        MainWindow* main = nullptr;
        for (auto* widget : QApplication::topLevelWidgets())
            if (auto* candidate = qobject_cast<MainWindow*>(widget))
                main = candidate;
        QVERIFY(main);
        QVERIFY(QMetaObject::invokeMethod(main, "instanceSelectRequest", Qt::DirectConnection, Q_ARG(QString, "NativeUi")));
        auto* shortcut = main->findChild<QAction*>("actionCreateInstanceShortcut");
        QVERIFY(shortcut);
        QVERIFY(!shortcut->isEnabled());
        auto* launch = main->findChild<QAction*>("actionLaunchInstance");
        auto* native = qobject_cast<HorizonInstance*>(APPLICATION->instances()->getInstanceById("NativeUi"));
        QVERIFY(launch && native);
        native->setContentBusy(true);
        const bool blockedWhileBusy = !launch->isEnabled();
        native->setContentBusy(false);
        QVERIFY(blockedWhileBusy);
        QVERIFY(launch->isEnabled());
    }
    void nativeConsoleWindowOpens()
    {
        auto* instance = APPLICATION->instances()->getInstanceById("NativeUi");
        QVERIFY(instance);
        auto* window = new InstanceWindow(instance);
        QVERIFY(window->selectPage("horizon"));
        QVERIFY(window->selectPage("horizon-mods"));
        QVERIFY(window->selectPage("horizon-packs"));
        QVERIFY(window->saveAll());
        window->close();
    }
};

int main(int argc, char** argv)
{
    Q_INIT_RESOURCE(multimc);
    Q_INIT_RESOURCE(documents);
    Q_INIT_RESOURCE(decoctum);
    Q_INIT_RESOURCE(pe_colored);
    Q_INIT_RESOURCE(pe_light);
    Q_INIT_RESOURCE(pe_dark);
    QTemporaryDir data(testTemporaryPath());
    if (!data.isValid())
        return 2;
    QDir().mkpath(data.filePath("instances/NativeUi/minecraft"));
    auto write = [](const QString& path, const QByteArray& bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    QDir().mkpath(data.filePath("engine/.local/horizon-client/26.3"));
    for (const auto* name : { "horizon-client", "horizon-prepare" }) {
        const auto file = data.filePath(QString("engine/%1").arg(name));
        if (!write(file, "#!/bin/sh\nexit 0\n") || !QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            return 2;
    }
    if (!write(data.filePath("engine/research-lock.json"), R"({"minecraft":{"version":"26.3"}})") ||
        !write(data.filePath("engine/.local/horizon-client/26.3/horizon-resources.json"), R"({"minecraft":"26.3"})"))
        return 2;
    if (!write(data.filePath("decoctum.cfg"),
               "[General]\nLanguage=en_US\nIgnoreJavaWizard=true\nAutomaticJavaDownload=true\n"
               "AutomaticJavaSwitch=true\nUserAskedAboutAutomaticJavaDownload=true\nApplicationTheme=system\nIconTheme=pe_"
               "colored\nPastebinURL=\n"))
        return 2;
    if (!write(data.filePath("instances/NativeUi/instance.cfg"),
               "[General]\nInstanceType=Horizon\nname=Native UI test\nHorizonBuild=" + data.filePath("engine").toUtf8() + "\n"))
        return 2;
    QByteArray path = data.path().toUtf8();
    QByteArray executable(argv[0]);
    char dirFlag[] = "--dir";
    char* appArgv[] = { executable.data(), dirFlag, path.data(), nullptr };
    int appArgc = 3;
    Application app(appArgc, appArgv);
    HorizonUiTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "HorizonUi_test.moc"

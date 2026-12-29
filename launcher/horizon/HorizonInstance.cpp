// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonInstance.h"
#include <QDir>
#include "HorizonLaunchStep.h"
#include "launch/LaunchTask.h"
#include "minecraft/auth/AuthSession.h"

HorizonInstance::HorizonInstance(SettingsObject* global, std::unique_ptr<SettingsObject> settings, const QString& root)
    : BaseInstance(global, std::move(settings), root)
{
    loadSpecificSettings();
}

void HorizonInstance::loadSpecificSettings()
{
    if (isSpecificSettingsLoaded())
        return;
    m_settings->registerSetting("HorizonBuild", qEnvironmentVariable("HORIZON_INSTALL_DIR"));
    m_settings->registerSetting("HorizonPreviousBuild", "");
    m_settings->registerSetting("OfflinePlayerName", "Player");
    m_settings->registerSetting("HorizonArguments", "");
    m_settings->set("InstanceType", "Horizon");
    setSpecificSettingsLoaded(true);
}

HorizonLaunchSpec HorizonInstance::launchSpec(const QString& player) const
{
    return { m_settings->get("HorizonBuild").toString(), gameRoot(),
             player.isEmpty() ? m_settings->get("OfflinePlayerName").toString() : player,
             QProcess::splitCommand(m_settings->get("HorizonArguments").toString()) };
}

QString HorizonInstance::gameRoot() const
{
    return QDir(instanceRoot()).filePath("minecraft");
}
QString HorizonInstance::modsRoot() const
{
    return QDir(gameRoot()).filePath("mods");
}
QString HorizonInstance::instanceConfigFolder() const
{
    return QDir(gameRoot()).filePath("config");
}
bool HorizonInstance::canLaunch() const
{
    return !isRunning() && !m_contentBusy && launchSpec().validate().isEmpty();
}

void HorizonInstance::selectBuild(const QString& root)
{
    SettingsObject::Lock lock(settings());
    const auto previous = launchSpec().buildDirectory;
    if (root != previous)
        settings()->set("HorizonPreviousBuild", previous);
    settings()->set("HorizonBuild", root);
    emit horizonBuildChanged(root);
}
QString HorizonInstance::getStatusbarDescription()
{
    return tr("Minecraft %1 · Horizon Rust · Local profile: %2")
        .arg(launchSpec().minecraftVersion(), m_settings->get("OfflinePlayerName").toString());
}

LaunchTask* HorizonInstance::createLaunchTask(AuthSessionPtr session, MinecraftTarget::Ptr)
{
    m_launchProcess = LaunchTask::create(this);
    m_launchProcess->appendStep(
        makeShared<HorizonLaunchStep>(m_launchProcess.get(), this, launchSpec(session ? session->player_name : QString())));
    emit launchTaskChanged(m_launchProcess.get());
    return m_launchProcess.get();
}

QProcessEnvironment HorizonInstance::createEnvironment()
{
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("HORIZON_HOME", gameRoot());
    return env;
}

QMap<QString, QString> HorizonInstance::getVariables()
{
    return { { "INST_NAME", name() }, { "INST_DIR", instanceRoot() }, { "INST_MC_DIR", gameRoot() } };
}

QStringList HorizonInstance::verboseDescription(AuthSessionPtr, MinecraftTarget::Ptr)
{
    return { tr("Engine: Horizon (Rust)"), tr("Player: local offline profile"), tr("Build folder: %1").arg(launchSpec().buildDirectory),
             tr("Game folder: %1").arg(gameRoot()) };
}

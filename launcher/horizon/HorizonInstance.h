// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "BaseInstance.h"
#include "HorizonLaunchSpec.h"

class HorizonInstance : public BaseInstance {
    Q_OBJECT
   public:
    HorizonInstance(SettingsObject* global, std::unique_ptr<SettingsObject> settings, const QString& root);
    HorizonLaunchSpec launchSpec(const QString& player = {}) const;
    void saveNow() override {}
    void loadSpecificSettings() override;
    QString gameRoot() const override;
    QString modsRoot() const override;
    QString instanceConfigFolder() const override;
    QString typeName() const override { return "Horizon"; }
    bool requiresAccount() const override { return false; }
    QString getStatusbarDescription() override;
    QSet<QString> traits() const override { return { "native", "local-profile" }; }
    QList<Task::Ptr> createUpdateTask() override { return {}; }
    LaunchTask* createLaunchTask(AuthSessionPtr session, MinecraftTarget::Ptr target) override;
    QProcessEnvironment createEnvironment() override;
    QProcessEnvironment createLaunchEnvironment() override { return createEnvironment(); }
    QMap<QString, QString> getVariables() override;
    QStringList getLogFileSearchPaths() override { return { "logs" }; }
    bool canLaunch() const override;
    bool isContentBusy() const { return m_contentBusy; }
    void setContentBusy(bool busy) { m_contentBusy = busy; emit contentBusyChanged(busy); }
    void selectBuild(const QString& root);
    bool canEdit() const override { return true; }
    bool canExport() const override { return false; }
    void populateLaunchMenu(QMenu*) override {}
    QStringList verboseDescription(AuthSessionPtr, MinecraftTarget::Ptr) override;
    void updateRuntimeContext() override {}
   signals:
    void contentBusyChanged(bool busy);
    void horizonBuildChanged(const QString& root);
   private:
    bool m_contentBusy = false;
};

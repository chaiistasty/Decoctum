// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "HorizonLaunchSpec.h"
#include "LoggedProcess.h"
#include "launch/LaunchStep.h"

class HorizonInstance;
class HorizonLaunchStep : public LaunchStep {
    Q_OBJECT
   public:
    HorizonLaunchStep(LaunchTask* task, HorizonInstance* instance, HorizonLaunchSpec spec);
    void executeTask() override;
    void proceed() override;
    bool abort() override;
    bool canAbort() const override { return true; }

   private:
    void gameStateChanged(LoggedProcess::State state);
    HorizonInstance* m_instance;
    HorizonLaunchSpec m_spec;
    QProcess m_check;
    LoggedProcess m_game;
    bool m_checked = false;
    bool m_aborted = false;
};

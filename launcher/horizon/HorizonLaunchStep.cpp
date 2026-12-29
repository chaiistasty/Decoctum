// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonLaunchStep.h"
#include <QDir>
#include "HorizonInstance.h"
#include "launch/LaunchTask.h"

HorizonLaunchStep::HorizonLaunchStep(LaunchTask* task, HorizonInstance* instance, HorizonLaunchSpec spec)
    : LaunchStep(task), m_instance(instance), m_spec(std::move(spec))
{
    m_game.setDetachable(true);
    connect(&m_game, &LoggedProcess::log, this, &LaunchStep::logLines);
    connect(&m_game, &LoggedProcess::stateChanged, this, &HorizonLaunchStep::gameStateChanged);
    m_check.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_check, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            emitFailed(tr("Could not start Horizon's resource checker: %1").arg(m_check.errorString()));
    });
    connect(&m_check, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus status) {
        const auto output = QString::fromUtf8(m_check.readAll());
        if (!output.isEmpty())
            emit logLine(output, MessageLevel::Launcher);
        if (m_aborted || code != 0 || status != QProcess::NormalExit) {
            emitFailed(tr("Horizon resources are incomplete or preparation was cancelled. Prepare this build with horizon-prepare, then "
                          "retry.\n%1")
                           .arg(output));
            return;
        }
        m_checked = true;
        emit readyForLaunch();
    });
}

void HorizonLaunchStep::executeTask()
{
    const auto error = m_spec.validate();
    if (!error.isEmpty()) {
        emitFailed(error);
        return;
    }
    if (!QDir().mkpath(m_spec.gameDirectory)) {
        emitFailed(tr("Could not create the Horizon instance's game directory."));
        return;
    }
    emit logLine(tr("Checking Horizon resources. Local player: %1; no Microsoft session.").arg(m_spec.playerName), MessageLevel::Launcher);
    m_check.setWorkingDirectory(m_spec.gameDirectory);
    m_check.setProcessEnvironment(m_instance->createEnvironment());
    m_check.start(m_spec.preparer(), { "--check", "--root", m_spec.buildDirectory });
}

void HorizonLaunchStep::proceed()
{
    if (!m_checked || m_aborted)
        return;
    m_checked = false;
    m_game.setWorkingDirectory(m_spec.gameDirectory);
    m_game.setProcessEnvironment(m_instance->createLaunchEnvironment());
    m_game.start(m_spec.executable(), m_spec.arguments());
}

bool HorizonLaunchStep::abort()
{
    m_aborted = true;
    if (m_check.state() != QProcess::NotRunning)
        m_check.kill();
    else if (m_game.state() == LoggedProcess::Running || m_game.state() == LoggedProcess::Starting)
        m_game.kill();
    else
        emitFailed(tr("Horizon launch cancelled."));
    return true;
}

void HorizonLaunchStep::gameStateChanged(LoggedProcess::State state)
{
    switch (state) {
        case LoggedProcess::Running:
            m_parent->setPid(m_game.processId());
            m_instance->setMinecraftRunning(true);
            emit logLine(tr("Horizon running as local player %1 (process %2).").arg(m_spec.playerName).arg(m_game.processId()),
                         MessageLevel::Launcher);
            break;
        case LoggedProcess::Finished:
        case LoggedProcess::Crashed:
        case LoggedProcess::Aborted:
        case LoggedProcess::FailedToStart:
            m_parent->setPid(-1);
            m_instance->setMinecraftRunning(false);
            if (state == LoggedProcess::Finished && m_game.exitCode() == 0)
                emitSucceeded();
            else
                emitFailed(tr("Horizon exited with code %1: %2").arg(m_game.exitCode()).arg(m_game.errorString()));
            break;
        default:
            break;
    }
}

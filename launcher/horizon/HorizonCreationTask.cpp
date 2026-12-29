// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonCreationTask.h"
#include <QDir>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QtConcurrentRun>
#include "HorizonDistribution.h"
#include "HorizonInstance.h"
#include "settings/INISettingsObject.h"

void HorizonCreationTask::executeTask()
{
    m_auto = m_build.isEmpty();
    const auto game = QDir(m_stagingPath).absoluteFilePath("minecraft");
    HorizonLaunchSpec spec{ m_build, game, m_player, QProcess::splitCommand(m_arguments) };
    const auto error = m_auto ? spec.validateProfile() : spec.validate();
    if (!error.isEmpty())
        return emitFailed(error);
    if (!QDir().mkpath(game))
        return emitFailed(tr("Could not create the Horizon instance folder."));
    setAbortable(true);
    m_check.setWorkingDirectory(game);
    m_check.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_check, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (isRunning() && error == QProcess::FailedToStart)
            emitFailed(tr("Could not start Horizon's resource checker: %1").arg(m_check.errorString()));
    });
    connect(&m_check, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus status) {
        if (!isRunning())
            return;
        const auto output = QString::fromUtf8(m_check.readAll());
        setDetails(output);
        if (code == 1 && status == QProcess::NormalExit && m_auto && !m_prepared) {
            m_prepared = true;
            setStatus(tr("Preparing Minecraft 26.4.1 resources from your installation…"));
            QStringList args{ "--prepare", "--complete", "--root", m_build };
            if (!m_files.isEmpty()) {
                const QDir files(m_files);
                args << (files.exists("instances") || files.exists("mmc-pack.json") ? "--prism-dir" : "--minecraft-dir") << m_files;
            }
            if (!m_server.isEmpty())
                args << "--server-jar" << m_server;
            m_check.start(m_check.program(), args);
            return;
        }
        if (code != 0 || status != QProcess::NormalExit)
            return emitFailed(tr("Horizon needs your Minecraft files. For automatic setup select your 26.4.1 Prism instance or an official installation with its server JAR and Java 25.\n%1").arg(output.right(3000)));
        HorizonLaunchSpec spec{m_build, m_check.workingDirectory(), m_player, QProcess::splitCommand(m_arguments)};
        const auto error = spec.validate();
        if (!error.isEmpty())
            return emitFailed(error);
        if (m_collection && spec.minecraftVersion() == "26.4.1") {
            const auto problem = HorizonDistribution::installCollection(HorizonDistribution::bundledData(), spec.gameDirectory);
            if (!problem.isEmpty())
                return emitFailed(problem);
        }
        saveInstance();
    });
    if (!m_auto)
        return check();
    if (HorizonDistribution::release().name.isEmpty())
        return emitFailed(tr("There is no automatic Horizon build for this platform."));
    m_build = HorizonDistribution::managedRoot();
    if (!QDir().mkpath(QFileInfo(m_build).absolutePath()))
        return emitFailed(tr("Cannot create the Horizon installation directory."));
    m_lock = std::make_unique<QLockFile>(m_build + ".lock");
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock())
        return emitFailed(tr("Another Horizon installation is in progress. Try again when it finishes."));
    connect(this, &Task::finished, this, [this] { m_lock.reset(); });
    if (!QFileInfo::exists(m_build))
        return download();
    spec.buildDirectory = m_build;
    if (spec.minecraftVersion() != "26.4.1" || !QFileInfo(spec.preparer()).isExecutable() || !QFileInfo(spec.executable()).isExecutable())
        return emitFailed(tr("The managed Horizon folder is incomplete. Move it aside and retry: %1").arg(m_build));
    check();
}

void HorizonCreationTask::download()
{
    const auto pin = HorizonDistribution::release();
    setStatus(tr("Downloading Horizon 26.4.1…"));
    m_archive.setFileTemplate(m_build + "-XXXXXX");
    if (!m_archive.open())
        return emitFailed(m_archive.errorString());
    auto* network = new QNetworkAccessManager(this);
    QNetworkRequest request(QUrl("https://github.com/chaiistasty/Decoctum/releases/download/v0.3.0/" + pin.name));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(45000);
    m_reply = network->get(request);
    m_reply->setReadBufferSize(1024 * 1024);
    const auto drain = [this, pin]() -> bool {
        const auto bytes = m_reply->readAll();
        if (m_archive.size() + bytes.size() > pin.size || m_archive.write(bytes) != bytes.size())
            return false;
        setProgress(m_archive.size(), pin.size);
        return true;
    };
    connect(m_reply, &QNetworkReply::readyRead, this, [this, drain] {
        if (!drain())
            m_reply->abort();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, pin, drain] {
        if (!isRunning())
            return;
        const bool fallback = m_reply->error() != QNetworkReply::NoError || !drain() || m_archive.size() != pin.size || !m_archive.flush();
        m_archive.close();
        unpack(fallback);
    });
}

void HorizonCreationTask::unpack(bool bundled)
{
    setStatus(bundled ? tr("Verifying the bundled Horizon 26.4.1 fallback…") : tr("Verifying and installing Horizon 26.4.1…"));
    const auto pin = HorizonDistribution::release();
    const auto path = bundled ? HorizonDistribution::bundledData() + "/" + pin.name : m_archive.fileName();
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, bundled] {
        if (!isRunning())
            return;
        const auto error = watcher->result();
        if (error.isEmpty())
            return check();
        if (!bundled)
            return unpack(true);
        emitFailed(tr("Cannot install the pinned Horizon release. Check your connection or reinstall the full package. %1").arg(error));
    });
    watcher->setFuture(QtConcurrent::run(&HorizonDistribution::extract, path, m_build, pin));
}

void HorizonCreationTask::check()
{
    setStatus(tr("Checking Horizon resources…"));
    HorizonLaunchSpec spec;
    spec.buildDirectory = m_build;
    m_check.start(spec.preparer(), { "--check", "--root", m_build });
}

bool HorizonCreationTask::abort()
{
    if (m_reply && m_reply->isRunning()) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
    if (m_check.state() != QProcess::NotRunning)
        m_check.kill();
    return Task::abort();
}

void HorizonCreationTask::saveInstance()
{
    const auto root = QDir(m_stagingPath).absolutePath();
    auto settings = std::make_unique<INISettingsObject>(QDir(root).filePath("instance.cfg"));
    HorizonInstance instance(m_globalSettings, std::move(settings), root);
    {
        SettingsObject::Lock lock(instance.settings());
        instance.setName(name());
        instance.setIconKey(m_instIcon);
        instance.settings()->set("HorizonBuild", m_build);
        instance.settings()->set("OfflinePlayerName", m_player);
        instance.settings()->set("HorizonArguments", m_arguments);
    }
    emitSucceeded();
}

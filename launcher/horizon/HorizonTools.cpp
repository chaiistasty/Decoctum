// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonTools.h"
#include "HorizonInstance.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif

namespace {
bool unlinkedDirectoryPath(const QString& path)
{
    if (!QDir::isAbsolutePath(path))
        return false;
    auto cursor = QDir::cleanPath(path);
    for (;;) {
        const QFileInfo info(cursor);
        if (info.isSymLink() || (info.exists() && !info.isDir()))
            return false;
        const auto parent = info.absolutePath();
        if (parent == cursor)
            return true;
        cursor = parent;
    }
}
}

HorizonTools::HorizonTools(HorizonInstance* instance, QObject* parent) : QObject(parent), m_instance(instance)
{
#ifdef Q_OS_UNIX
    m_process.setChildProcessModifier([] { ::setpgid(0, 0); });
#endif
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        const auto bytes = m_process.readAllStandardError();
        m_log.write(bytes);
        m_log.flush();
        emit progress(QString::fromUtf8(bytes));
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_output += m_process.readAllStandardOutput();
        if (m_output.size() > 8 * 1024 * 1024) {
            cancel();
            emit progress(tr("Helper response exceeded the 8 MB limit.\n"));
        }
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &HorizonTools::finish);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && busy()) {
            const auto message = tr("Could not start Horizon tools: %1").arg(m_process.errorString());
            cleanup();
            emit failed(message);
        }
    });
}

HorizonTools::~HorizonTools()
{
    m_process.disconnect(this);
    cancel();
    if (m_process.state() != QProcess::NotRunning)
        m_process.waitForFinished(3000);
    if (busy()) {
        QFile::remove(m_requestPath);
        m_instance->setContentBusy(false);
    }
}

bool HorizonTools::start(const QString& action, QJsonObject arguments)
{
    if (busy())
        return false;
    if (m_instance->isContentBusy()) {
        emit failed(tr("Another Horizon operation is active for this instance. Wait for it to finish."));
        return false;
    }
    if (m_instance->isRunning()) {
        emit failed(tr("Close the game before managing its mods or resource packs."));
        return false;
    }
    auto bundledHelper = QCoreApplication::applicationDirPath() + "/decoctum-horizon-tools";
#ifdef Q_OS_WIN
    bundledHelper += ".exe";
#endif
    const auto helper = qEnvironmentVariable("DECOCTUM_HORIZON_TOOLS", bundledHelper);
    if (!QDir::isAbsolutePath(helper) || !QFileInfo(helper).isExecutable()) {
        emit failed(tr("Horizon tools are missing. Install the complete Decoctum build to manage native mods and packs."));
        return false;
    }
    const QDir managed(QDir(m_instance->gameRoot()).filePath(".decoctum"));
    const QStringList folders{"requests", "tmp", "cache", "launcher", "cargo", "rustup", "config", "data", "logs"};
    for (const auto& folder : folders)
        if (!unlinkedDirectoryPath(managed.filePath(folder))) {
            emit failed(tr("Horizon tools storage contains a linked path. Choose storage inside this instance."));
            return false;
        }
    for (const auto& folder : folders)
        if (!QDir().mkpath(managed.filePath(folder))) {
            emit failed(tr("Cannot create Horizon tools storage in this instance."));
            return false;
        }
    if (!managed.canonicalPath().startsWith(QDir(m_instance->gameRoot()).canonicalPath() + '/')) {
        emit failed(tr("Horizon tools storage must stay inside this instance."));
        return false;
    }
    arguments.insert("action", action);
    arguments.insert("home", m_instance->gameRoot());
    arguments.insert("base_build", m_instance->launchSpec().buildDirectory);
    const auto provenance = matchingProvenance(m_instance->launchSpec().buildDirectory, qEnvironmentVariable("DECOCTUM_BASE_PROVENANCE"));
    if (!provenance.isEmpty())
        arguments.insert("base_provenance", provenance);
    m_requestPath = managed.filePath("requests/" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
    QSaveFile file(m_requestPath);
    const auto bytes = QJsonDocument(arguments).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        m_requestPath.clear();
        emit failed(tr("Cannot write the Horizon tools request."));
        return false;
    }
    auto env = QProcessEnvironment::systemEnvironment();
    // Bootstrap provenance attests only the original resource base. Managed
    // rebuilds carry their own native-mods.json and must not inherit that pin.
    env.remove("DECOCTUM_BASE_PROVENANCE");
    env.insert("HORIZON_HOME", m_instance->gameRoot());
    env.insert("HORIZON_LAUNCHER_HOME", managed.filePath("launcher"));
    env.insert("HORIZON_LAUNCHER_NO_SELF_UPDATE", "1");
    env.insert("TMPDIR", managed.filePath("tmp") + '/');
#ifdef Q_OS_WIN
    env.insert("TEMP", managed.filePath("tmp"));
    env.insert("TMP", managed.filePath("tmp"));
#endif
    env.insert("XDG_CACHE_HOME", managed.filePath("cache"));
    env.insert("XDG_CONFIG_HOME", managed.filePath("config"));
    env.insert("XDG_DATA_HOME", managed.filePath("data"));
    env.insert("CARGO_HOME", managed.filePath("cargo"));
    env.insert("RUSTUP_HOME", managed.filePath("rustup"));
    env.insert("CARGO_BUILD_JOBS", "2");
    m_log.setFileName(managed.filePath("logs/" + QFileInfo(m_requestPath).completeBaseName() + ".log"));
    if (!m_log.open(QIODevice::WriteOnly)) {
        QFile::remove(m_requestPath);
        m_requestPath.clear();
        emit failed(tr("Cannot create a persistent Horizon tools log."));
        return false;
    }
    m_log.write(bytes + '\n');
    m_output.clear();
    m_cancelled = false;
    m_action = action;
    m_process.setProcessEnvironment(env);
    m_process.setWorkingDirectory(m_instance->gameRoot());
    m_instance->setContentBusy(true);
    emit busyChanged(true);
    m_process.start(helper, {"--request", m_requestPath});
    return true;
}

void HorizonTools::cancel()
{
    if (!busy())
        return;
    m_cancelled = true;
#ifdef Q_OS_UNIX
    if (m_process.processId() > 0)
        ::kill(-static_cast<pid_t>(m_process.processId()), SIGKILL);
#endif
    m_process.kill();
}

void HorizonTools::cleanup()
{
    QFile::remove(m_requestPath);
    m_requestPath.clear();
    m_log.close();
    m_instance->setContentBusy(false);
    emit busyChanged(false);
}

void HorizonTools::finish(int exitCode, QProcess::ExitStatus status)
{
    m_output += m_process.readAllStandardOutput();
    const auto tail = m_process.readAllStandardError();
    m_log.write(tail);
    m_log.write(m_output + '\n');
    emit progress(QString::fromUtf8(tail));
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(m_output, &parse);
    const auto result = document.object();
    const auto action = m_action;
    cleanup();
    if (m_cancelled)
        emit failed(tr("Cancelled. The selected game executable was preserved."));
    else if (parse.error != QJsonParseError::NoError || !document.isObject())
        emit failed(tr("Horizon tools returned an invalid response. Export the log for diagnosis."));
    else if (status != QProcess::NormalExit || exitCode != 0 || !result.value("ok").toBool())
        emit failed(result.value("error").toString(tr("Horizon tools failed (exit %1). See the log.").arg(exitCode)));
    else
        emit completed(action, result);
}

QString HorizonTools::activateBuild(HorizonInstance* instance, const QJsonObject& result)
{
    if (instance->isRunning())
        return tr("Close the game before selecting a new build.");
    if (!result.value("ok").toBool() || !result.value("left_out").isArray() || !result.value("left_out").toArray().isEmpty() ||
        !result.value("mod_ids").isArray())
        return tr("The build did not include every requested mod. The previous executable is still selected.");
    auto spec = instance->launchSpec();
    spec.buildDirectory = result.value("build_root").toString();
    const auto error = spec.validate();
    if (!error.isEmpty())
        return error;
    instance->selectBuild(spec.buildDirectory);
    return {};
}

QJsonArray HorizonTools::orderedResourcePacks(const QJsonArray& packs, const QJsonArray& order)
{
    QJsonArray result;
    QSet<QString> seen;
    for (const auto& id : order)
        for (const auto& item : packs) {
            const auto pack = item.toObject();
            if (pack.value("kind") == "resource" && pack.value("enabled").toBool() && pack.value("id") == id &&
                !seen.contains(id.toString())) {
                result.append(pack);
                seen.insert(id.toString());
            }
        }
    for (const auto& item : packs) {
        const auto pack = item.toObject();
        if (pack.value("kind") == "resource" && !seen.contains(pack.value("id").toString()))
            result.append(pack);
    }
    return result;
}

QJsonArray HorizonTools::enabledResourceOrder(const QJsonArray& packs)
{
    QJsonArray order;
    for (const auto& item : packs) {
        const auto pack = item.toObject();
        if (pack.value("kind") == "resource" && pack.value("enabled").toBool())
            order.append(pack.value("id"));
    }
    return order;
}

QString HorizonTools::matchingProvenance(const QString& build, const QString& provenance)
{
    QFile file(provenance);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024)
        return {};
    const auto original = QJsonDocument::fromJson(file.readAll()).object().value("base_build").toString();
    const auto actual = QFileInfo(build).canonicalFilePath();
    return !actual.isEmpty() && actual == QFileInfo(original).canonicalFilePath() ? provenance : QString();
}

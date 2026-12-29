// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonLaunchSpec.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {
QJsonObject readObject(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
QString program(const QString& directory, const QString& name)
{
#ifdef Q_OS_WIN
    return QDir(directory).filePath(name + ".exe");
#else
    return QDir(directory).filePath(name);
#endif
}
QString message(const char* text)
{
    return QCoreApplication::translate("Horizon", text);
}
}  // namespace

QString HorizonLaunchSpec::executable() const
{
    return program(buildDirectory, "horizon-client");
}
QString HorizonLaunchSpec::preparer() const
{
    return program(buildDirectory, "horizon-prepare");
}

QString HorizonLaunchSpec::minecraftVersion() const
{
    const auto version =
        readObject(QDir(buildDirectory).filePath("research-lock.json")).value("minecraft").toObject().value("version").toString();
    static const QRegularExpression safeVersion("^[A-Za-z0-9][A-Za-z0-9._+-]{0,79}$");
    return safeVersion.match(version).hasMatch() ? version : QString();
}

QString HorizonLaunchSpec::resourcesDirectory() const
{
    return QDir(buildDirectory).filePath(".local/horizon-client/" + minecraftVersion());
}

QString HorizonLaunchSpec::validateProfile() const
{
    static const QRegularExpression localName("^[A-Za-z0-9_]{3,16}$");
    if (!localName.match(playerName).hasMatch())
        return message("Use a local player name of 3–16 letters, digits or underscores.");
    if (!QDir::isAbsolutePath(gameDirectory))
        return message("The instance game directory must be an absolute path.");
    const QStringList protectedOptions = { "--session-file", "--session-stdin", "--name",       "--game-dir",
                                           "--gameDir",      "--home",          "--player-dir", "--resources" };
    for (const auto& argument : extraArguments) {
        for (const auto& option : protectedOptions) {
            if (argument == option || argument.startsWith(option + '='))
                return message("Player identity, authentication and data paths are managed by the instance; remove those extra arguments.");
        }
    }
    return {};
}

QString HorizonLaunchSpec::validate() const
{
    const auto invalid = validateProfile();
    if (!invalid.isEmpty())
        return invalid;
    if (!QDir::isAbsolutePath(buildDirectory) || !QFileInfo(executable()).isFile() || !QFileInfo(executable()).isExecutable())
        return message("Choose a Horizon build folder containing an executable horizon-client for this computer.");
    if (!QFileInfo(preparer()).isFile() || !QFileInfo(preparer()).isExecutable())
        return message("This build has no executable horizon-prepare. Select a complete Horizon release folder.");
    if (minecraftVersion().isEmpty())
        return message("This build has no valid Minecraft version in research-lock.json.");
    const auto resources = readObject(QDir(resourcesDirectory()).filePath("horizon-resources.json"));
    if (resources.value("minecraft").toString() != minecraftVersion())
        return message("Prepare this Horizon build's Minecraft resources first, then select its build folder again.");
    return {};
}

QStringList HorizonLaunchSpec::arguments() const
{
    return extraArguments +
           QStringList{ "--resources", resourcesDirectory(), "--game-dir", gameDirectory, "--home", gameDirectory, "--name", playerName };
}

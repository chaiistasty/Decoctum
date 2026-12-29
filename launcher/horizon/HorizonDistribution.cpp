// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonDistribution.h"
#include "HorizonLaunchSpec.h"
#include <archive.h>
#include <archive_entry.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <memory>
#include <QTemporaryDir>

namespace HorizonDistribution {
static QString tr(const char* message)
{
    return QCoreApplication::translate("HorizonDistribution", message);
}

// Horizon Nightly a397caeaceaf33013856fcc42e439022effa5edb. The nightly URL moves.
// Never execute a replacement release with a different SDK, even from the official host.
Release release()
{
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
    return { "horizon-macos-arm64.zip", "5d1ff2299911a4297689cad5cea3e6985f07ddc2004b3836b353e87c968b5b2d", 96750291 };
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_X86_64)
    return { "horizon-macos-x64.zip", "77aec91031389a33ba3dbaa751316a4e2735294ff17469eb5a2873a04c9e8b13", 105980718 };
#elif defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
    return { "horizon-windows-x64.zip", "7f2a87ff7325e0e13680756d8fd93fc0da670a6317a799b25c3edc36b9e9f9de", 109364205 };
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return { "horizon-linux-x86_64.tar.gz", "146cfccdf705c3d9e44ac57634900f94f570a2504811c11e98c233c864848cd2", 114260914 };
#else
    return {};
#endif
}

QString bundledData()
{
    QDir bin(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    return bin.absoluteFilePath("../Resources/decoctum-horizon");
#elif defined(Q_OS_WIN)
    return bin.absoluteFilePath("decoctum-horizon");
#else
    return bin.absoluteFilePath("../share/decoctum/horizon");
#endif
}

QString managedRoot()
{
    // Decoctum sets the working directory to the selected data root, including portable installs.
    return QDir::current().absoluteFilePath("engines/26.4.1-a397cae/" + release().name.section('.', 0, 0));
}

static bool verified(QFile& file, const Release& pin)
{
    if (!file.open(QIODevice::ReadOnly) || file.size() != pin.size)
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) && hash.result().toHex() == pin.sha256 && file.seek(0);
}

QString extract(const QString& archivePath, const QString& destination, const Release& pin)
{
    QFile file(archivePath);
    if (!verified(file, pin))
        return tr("Horizon download failed size or SHA-256 verification.");
    const auto parent = QFileInfo(destination).absolutePath();
    if (!QDir().mkpath(parent))
        return tr("Cannot create engine storage.");
    QTemporaryDir stage(parent + "/.install-XXXXXX");
    if (!stage.isValid())
        return stage.errorString();
    // Hash and unpack through the same open file. Never delegate paths or permissions to the archive.
    auto bytes = file.map(0, file.size());
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    archive_read_support_filter_gzip(reader.get());
    archive_read_support_format_zip(reader.get());
    archive_read_support_format_tar(reader.get());
    if (!bytes || archive_read_open_memory(reader.get(), bytes, file.size()) != ARCHIVE_OK)
        return tr("Cannot read the Horizon archive.");
    const auto prefix = pin.name.section('.', 0, 0) + '/';
    archive_entry* entry = nullptr;
    int result;
    while ((result = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        if (archive_entry_filetype(entry) == AE_IFDIR)
            continue;
        const auto path = QString::fromUtf8(archive_entry_pathname(entry));
        const auto name = path.mid(prefix.size());
        if (!path.startsWith(prefix) || name.isEmpty() || name.startsWith('/') || name.contains('\\') || name.contains(':') ||
            name.split('/').contains("..") || QDir::cleanPath(name) != name || archive_entry_filetype(entry) != AE_IFREG ||
            archive_entry_hardlink(entry) || archive_entry_symlink(entry))
            return tr("Invalid path or link in the Horizon archive.");
        QFile output(stage.filePath(name));
        if (!QDir().mkpath(QFileInfo(output).absolutePath()) || !output.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return tr("Cannot create a Horizon file. Check free space and permissions.");
        char buffer[65536];
        qint64 count;
        while ((count = archive_read_data(reader.get(), buffer, sizeof(buffer))) > 0)
            if (output.write(buffer, count) != count)
                return output.errorString();
        if (count < 0 || !output.flush())
            return tr("Could not extract a Horizon file.");
#ifndef Q_OS_WIN
        if ((name == "horizon-client" || name == "horizon-prepare" || name == "horizon-ctl" || name == "horizon-server") &&
            !output.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            return tr("Could not set Horizon executable permissions.");
#endif
    }
    HorizonLaunchSpec spec;
    spec.buildDirectory = stage.path();
    if (result != ARCHIVE_EOF || spec.minecraftVersion() != "26.4.1" || !QFileInfo(spec.preparer()).isExecutable() ||
        !QFileInfo(spec.executable()).isExecutable() || !QFileInfo(stage.filePath("horizon-wasm-std.wasm")).isFile())
        return tr("The extracted engine is incomplete or targets another version.");
    if (QFileInfo::exists(destination) || !QDir().rename(stage.path(), destination))
        return tr("Could not activate Horizon. Existing files were preserved.");
    stage.setAutoRemove(false);
    return {};
}

// Only used for a freshly staged instance. The instance task discards the whole stage on failure.
QString installCollection(const QString& folder, const QString& gameDirectory)
{
    QFile index(folder + "/collection.json");
    if (!index.open(QIODevice::ReadOnly) || index.size() > 128 * 1024)
        return tr("Missing Decoctum collection. Reinstall the full launcher package.");
    const auto root = QJsonDocument::fromJson(index.readAll()).object();
    const auto mods = root.value("mods").toArray();
    const QDir destination(gameDirectory + "/horizon-mods");
    if (root.value("sdk") != QStringLiteral("a397caeaceaf33013856fcc42e439022effa5edb") || mods.isEmpty() ||
        destination.exists() || QFileInfo::exists(gameDirectory + "/horizon-mods.txt") || !QDir().mkpath(destination.path()))
        return tr("Invalid collection or an existing mod folder. No existing mods were replaced.");
    QByteArray settings;
    static const QRegularExpression valid("^[a-z][a-z0-9_]{0,63}$");
    for (const auto& item : mods) {
        const auto mod = item.toObject();
        const QString id = mod.value("id").toString();
        const auto name = id + ".hmod";
        QFile package(folder + "/" + name);
        if (!valid.match(id).hasMatch() || !verified(package, {name, mod.value("sha256").toString().toLatin1(), mod.value("size").toInteger()}) ||
            !package.copy(destination.filePath(name)))
            return tr("Could not verify or install mod %1.").arg(id);
        settings += "mod." + id.toUtf8() + ":true\n";
    }
    QFile options(gameDirectory + "/horizon-mods.txt");
    if (!options.open(QIODevice::WriteOnly | QIODevice::NewOnly) || options.write(settings) != settings.size() || !options.flush())
        return tr("Could not enable the Decoctum collection.");
    return {};
}
}

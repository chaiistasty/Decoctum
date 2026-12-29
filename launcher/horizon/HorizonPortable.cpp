// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonPortable.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <memory>
#include <QSet>
#include <archive.h>
#include <archive_entry.h>
#include <toml++/toml.h>

namespace HorizonPortable {
static QString tr(const char* message)
{
    return QCoreApplication::translate("HorizonPortable", message);
}

static bool safeId(const QString& id)
{
    static const QRegularExpression safe("^[a-z][a-z0-9_]{0,63}$");
    return safe.match(id).hasMatch();
}

// Only inspect a bounded root manifest. Never extract third-party paths.
static QJsonObject metadata(const QString& path, bool pack)
{
    const QFileInfo file(path);
    if (!file.isFile() || file.isSymLink() || file.size() > (pack ? 1024LL : 64LL) * 1024 * 1024)
        return {};
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    archive_read_support_format_zip(reader.get());
    if (archive_read_open_filename_w(reader.get(), path.toStdWString().c_str(), 16384) != ARCHIVE_OK)
        return {};
    archive_entry* entry;
    while (archive_read_next_header(reader.get(), &entry) == ARCHIVE_OK) {
        if (QString::fromUtf8(archive_entry_pathname(entry)) != (pack ? "pack.mcmeta" : "horizon-mod.toml"))
            continue;
        const auto size = archive_entry_size(entry);
        if (archive_entry_filetype(entry) != AE_IFREG || size <= 0 || size > 128 * 1024)
            return {};
        QByteArray data(size, 0);
        if (archive_read_data(reader.get(), data.data(), size) != size)
            return {};
        if (pack) {
            if (!QJsonDocument::fromJson(data).object().value("pack").isObject())
                return {};
            return {{"id", "file/" + file.fileName()}, {"title", file.fileName()}, {"kind", "resource"}};
        }
#if TOML_EXCEPTIONS
        try {
#endif
            const auto manifest = toml::parse(data.toStdString());
#if !TOML_EXCEPTIONS
            if (!manifest)
                return {};
#endif
            auto value = [&](const char* key) { return QString::fromStdString(manifest[key].value_or(std::string{})); };
            const auto id = value("id");
            if (!safeId(id) || manifest["native"] || value("api") != "0.2")
                return {};
            return {{"id",id}, {"title",value("name")}, {"version",value("version")}, {"license",value("license")},
                    {"page",value("homepage")}, {"kind",manifest["wasm"] ? "WebAssembly" : "Content"}};
#if TOML_EXCEPTIONS
        } catch (const toml::parse_error&) {
            return {};
        }
#endif
    }
    return {};
}

static bool save(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QString manage(const QString& home, const QString& bundle, const QString& action, const QJsonObject& arguments, QJsonObject& result)
{
    const bool pack = action.startsWith("pack");
    QDir folder(home + (pack ? "/resourcepacks" : "/horizon-mods"));
    QFile config(home + (pack ? "/options.txt" : "/horizon-mods.txt"));
    if (QFileInfo(folder.path()).isSymLink() || QFileInfo(config).isSymLink() || !QDir().mkpath(folder.path()))
        return tr("The content folder or settings file is linked or inaccessible.");
    if (config.exists() && (!config.open(QIODevice::ReadOnly) || config.size() > 8 * 1024 * 1024))
        return tr("Cannot read the instance settings.");
    QStringList lines;
    if (config.isOpen()) {
        lines = QString::fromUtf8(config.readAll()).split('\n');
        config.close();
    }
    QJsonArray order;
    QSet<QString> enabled;
    for (const auto& line : lines) {
        if (pack && line.startsWith("resourcePacks:")) {
            const auto doc = QJsonDocument::fromJson(line.section(':',1).toUtf8());
            if (!doc.isArray())
                return tr("Invalid resource pack settings. Open the game to repair them.");
            order = doc.array();
        } else if (!pack && line.startsWith("mod.") && line.trimmed().endsWith(":true"))
            enabled.insert(line.section(':',0,0).mid(4));
    }
    QJsonArray entries;
    QMap<QString, QString> installed;
    for (const auto& file : folder.entryInfoList({pack ? "*.zip" : "*.hmod"}, QDir::Files | QDir::NoSymLinks)) {
        auto entry = metadata(file.absoluteFilePath(), pack);
        if (entry.isEmpty())
            continue;
        const auto key = entry.value("id").toString();
        if (installed.contains(key))
            return tr("Duplicate installed ID %1. Resolve the duplicate in the instance folder.").arg(key);
        installed[key] = file.absoluteFilePath();
        entry.insert("enabled", pack ? order.contains(key) : enabled.contains(key));
        entries.append(entry);
    }
    if (action == "mods-list" || action == "packs-list") {
        result.insert(pack ? "packs" : "mods", entries);
        result.insert("order", order);
        return {};
    }
    auto id = arguments.value("id").toString();
    if (action == "catalog" || action.endsWith("-install") || action == "mod-update") {
        auto source = arguments.value("path").toString();
        if (source.isEmpty()) {
            QFile index(bundle + "/collection.json");
            if (!index.open(QIODevice::ReadOnly) || index.size() > 128 * 1024)
                return tr("The Decoctum collection is missing.");
            const auto mods = QJsonDocument::fromJson(index.readAll()).object().value("mods").toArray();
            if (action == "catalog") {
                result.insert("mods", mods);
                return {};
            }
            for (const auto& item : mods) {
                const auto record = item.toObject();
                if (record.value("id") != id || !safeId(id))
                    continue;
                source = bundle + "/" + id + ".hmod";
                QFile file(source);
                QCryptographicHash hash(QCryptographicHash::Sha256);
                if (!file.open(QIODevice::ReadOnly) || file.size() != record.value("size").toInteger() ||
                    !hash.addData(&file) || hash.result().toHex() != record.value("sha256").toString().toLatin1())
                    return tr("This bundled package failed verification.");
            }
        }
        const auto entry = metadata(source, pack);
        if (entry.isEmpty() || (!id.isEmpty() && entry.value("id") != id))
            return tr("Choose a resource ZIP or Horizon API 0.2 content or WebAssembly .hmod. Native source mods require a separate SDK build.");
        id = entry.value("id").toString();
        if (action == "mod-update" && installed.contains(id)) {
            QFile src(source);
            if (!src.open(QIODevice::ReadOnly) || !save(installed[id],src.readAll()))
                return tr("Could not replace this mod.");
            return {};
        }
        const auto name = pack ? QFileInfo(source).fileName() : id + ".hmod";
        if (installed.contains(id) || !QFile::copy(source, folder.filePath(name)))
            return tr("This item already exists or could not be copied.");
        return {};
    }

    if (action == "pack-order") {
        const auto requested = arguments.value("order").toArray();
        QList<QJsonValue> before;
        for (const auto& value : order)
            if (installed.contains(value.toString()))
                before.append(value);
        if (before.size() != requested.size())
            return tr("Pack selection changed. Refresh before reordering.");
        int i = 0;
        for (int pos = 0; pos < order.size(); ++pos) {
            if (!installed.contains(order.at(pos).toString()))
                continue;
            const auto next = requested.at(i++);
            const auto existing = before.indexOf(next);
            if (existing < 0)
                return tr("Invalid pack order.");
            before.removeAt(existing);
            order.replace(pos, next);
        }
    } else {
        if (!installed.contains(id))
            return tr("This item is no longer installed.");
        const bool on = arguments.value("enabled").toBool();
        if (pack) {
            if (on && !order.contains(id))
                order.append(id);
            if (!on)
                for (int i = order.size() - 1; i >= 0; --i)
                    if (order.at(i) == id)
                        order.removeAt(i);
        } else {
            const auto prefix = "mod." + id + ":";
            lines.removeIf([&](const QString& line) { return line.startsWith(prefix); });
            lines.append(prefix + (on ? "true" : "false"));
        }
    }
    if (pack) {
        lines.removeIf([](const QString& line) { return line.startsWith("resourcePacks:"); });
        lines.append("resourcePacks:" + QString::fromUtf8(QJsonDocument(order).toJson(QJsonDocument::Compact)));
    }
    if (!save(config.fileName(), lines.join('\n').toUtf8()))
        return tr("Could not save content settings.");
    if (action.endsWith("-remove") && !QFile::remove(installed[id]))
        return tr("Could not remove the selected file.");
    return {};
}
}

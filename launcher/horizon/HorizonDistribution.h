// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QString>
#include <QByteArray>

namespace HorizonDistribution {
struct Release {
    QString name;
    QByteArray sha256;
    qint64 size;
};
Release release();
QString bundledData();
QString managedRoot();
QString extract(const QString& archivePath, const QString& destination, const Release& release);
QString installCollection(const QString& folder, const QString& gameDirectory);
}

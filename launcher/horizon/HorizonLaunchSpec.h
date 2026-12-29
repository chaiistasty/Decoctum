// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QString>
#include <QStringList>

// A local Horizon launch contains no Microsoft identity or session credentials.
struct HorizonLaunchSpec {
    QString buildDirectory;
    QString gameDirectory;
    QString playerName = "Player";
    QStringList extraArguments;

    QString executable() const;
    QString preparer() const;
    QString minecraftVersion() const;
    QString resourcesDirectory() const;
    QString validateProfile() const;
    QString validate() const;
    QStringList arguments() const;
};

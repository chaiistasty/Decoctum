// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QJsonObject>

namespace HorizonPortable {
QString manage(const QString& home, const QString& bundle, const QString& action, const QJsonObject& arguments, QJsonObject& result);
}

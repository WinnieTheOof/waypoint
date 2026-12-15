#pragma once

#include <QVariantMap>

namespace ResultTable {
QVariantMap normalize(const QVariantMap &table);
QString csv(const QVariantMap &table, const QString &sourceLabel);
QString markdown(const QVariantMap &table, const QString &sourceLabel);
}

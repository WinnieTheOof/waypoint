#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace ResultTable {
QVariantMap normalize(const QVariantMap &table);
QString csv(const QVariantMap &table, const QString &sourceLabel);
QString markdown(const QVariantMap &table, const QString &sourceLabel);
QString toHtmlFragment(const QVariantMap &table, const QString &sourceLabel = {});
QString toHtml(const QVariantMap &table, const QString &sourceLabel = {});
QVariantList buildSlides(const QString &title, const QString &body, const QVariantMap &table = {});
QString toSlidesHtml(const QString &title, const QString &body, const QVariantMap &table = {},
                     const QString &sourceLabel = {});
}

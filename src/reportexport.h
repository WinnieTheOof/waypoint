#pragma once

#include <QString>
#include <QVariantMap>

namespace ReportExport {
bool write(const QString &path, const QString &title, const QString &body, bool pdf);
bool writeHtml(const QString &path, const QString &title, const QString &body,
               const QVariantMap &table = {}, const QString &sourceLabel = {});
bool writeSlidesHtml(const QString &path, const QString &title, const QString &body,
                     const QVariantMap &table = {}, const QString &sourceLabel = {});
}

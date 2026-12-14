#pragma once

#include <QString>

namespace ReportExport {
bool write(const QString &path, const QString &title, const QString &body, bool pdf);
}

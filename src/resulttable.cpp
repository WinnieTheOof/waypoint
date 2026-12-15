#include "resulttable.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <cmath>

namespace {
QString csvCell(const QString &cell) {
    auto content = cell;
    qsizetype start = 0;
    while (start < content.size() && (content.at(start).isSpace()
            || content.at(start).category() == QChar::Other_Control || content.at(start).category() == QChar::Other_Format))
        ++start;
    bool numeric = false;
    const auto number = content.toDouble(&numeric);
    if (start < content.size() && QStringLiteral("=+-@").contains(content.at(start))
            && (!numeric || !std::isfinite(number)))
        content.prepend('\'');
    return '"' + content.replace('"', "\"\"") + '"';
}

QString markdownCell(const QString &cell) {
    auto content = cell.simplified();
    for (const QChar marker : QStringLiteral("\\|`*_{}[]<>()!~"))
        content.replace(marker, "\\" + QString(marker));
    return content;
}

bool hasSources(const QVariantList &rows) {
    for (const auto &row : rows)
        if (!row.toMap().value("url").toString().isEmpty())
            return true;
    return false;
}
}

QVariantMap ResultTable::normalize(const QVariantMap &table) {
    const auto input = QJsonObject::fromVariantMap(table);
    QStringList columns;
    for (const auto &column : input.value("columns").toArray()) {
        const auto label = column.toString().simplified().left(80);
        if (label.isEmpty() || columns.size() == 8)
            return {};
        columns.append(label);
    }
    if (columns.size() < 2)
        return {};

    QVariantList rows;
    for (const auto &value : input.value("rows").toArray()) {
        if (rows.size() == 40)
            break;
        const auto row = value.toObject();
        const auto items = row.value("cells").toArray();
        if (items.size() != columns.size())
            continue;
        QStringList cells;
        bool allText = true;
        for (const auto &item : items) {
            allText = allText && item.isString();
            cells.append(item.toString().trimmed().left(240));
        }
        if (!allText || cells.join("").isEmpty())
            continue;
        QUrl url(row.value("url").toString(), QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.toEncoded().size() > 2000
                || (url.scheme() != "https" && url.scheme() != "http"))
            url = QUrl();
        rows.append(QVariantMap{{"cells", cells}, {"url", url.toString(QUrl::FullyEncoded)}});
    }
    if (rows.isEmpty())
        return {};
    return {{"title", input.value("title").toString().simplified().left(160)},
        {"columns", columns}, {"rows", rows}, {"hasSources", hasSources(rows)}};
}

QString ResultTable::csv(const QVariantMap &table, const QString &sourceLabel) {
    const auto valid = normalize(table);
    if (valid.isEmpty())
        return {};
    const bool includeSources = valid.value("hasSources").toBool();
    const auto line = [](const QStringList &row) {
        QStringList cells;
        for (const auto &cell : row)
            cells.append(csvCell(cell));
        return cells.join(',') + "\r\n";
    };
    auto headers = valid.value("columns").toStringList();
    if (includeSources)
        headers.append(sourceLabel);
    auto text = line(headers);
    for (const auto &entry : valid.value("rows").toList()) {
        const auto row = entry.toMap();
        auto cells = row.value("cells").toStringList();
        if (includeSources)
            cells.append(row.value("url").toString());
        text += line(cells);
    }
    return text;
}

QString ResultTable::markdown(const QVariantMap &table, const QString &sourceLabel) {
    const auto valid = normalize(table);
    if (valid.isEmpty())
        return {};
    const bool includeSources = valid.value("hasSources").toBool();
    const auto line = [](const QStringList &cells) { return "| " + cells.join(" | ") + " |\n"; };
    QStringList headers;
    for (const auto &cell : valid.value("columns").toStringList())
        headers.append(markdownCell(cell));
    if (includeSources)
        headers.append(markdownCell(sourceLabel));
    QStringList separator;
    for (qsizetype i = 0; i < headers.size(); ++i)
        separator.append("---");
    const auto title = valid.value("title").toString();
    auto text = title.isEmpty() ? QString() : "## " + markdownCell(title) + "\n\n";
    text += line(headers) + line(separator);
    for (const auto &entry : valid.value("rows").toList()) {
        const auto row = entry.toMap();
        QStringList cells;
        for (const auto &cell : row.value("cells").toStringList())
            cells.append(markdownCell(cell));
        if (includeSources) {
            const auto url = row.value("url").toString();
            cells.append(url.isEmpty() ? QString() : "[" + markdownCell(sourceLabel) + "](<" + url + ">)");
        }
        text += line(cells);
    }
    return text;
}

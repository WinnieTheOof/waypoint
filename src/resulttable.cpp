#include "resulttable.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <algorithm>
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

bool parseNumericMetric(const QString &cell, double *outValue) {
    const QString text = cell.trimmed();
    if (text.isEmpty())
        return false;
    bool ok = false;
    const double plain = text.toDouble(&ok);
    if (ok && std::isfinite(plain)) {
        if (outValue)
            *outValue = plain;
        return true;
    }
    static const QRegularExpression re(QStringLiteral(
        "^(?:[$€£¥]\\s*)?([+-]?\\d{1,3}(?:,\\d{3})*(?:\\.\\d+)?|[+-]?\\d+(?:\\.\\d+)?)"
        "(?:\\s*(?:EUR|USD|GBP|CHF|SEK|DKK|NOK|GB|TB|MB|MHz|GHz|Wh|W|mm|cm|in|kg|g|Hz|%|ms|s))?$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch())
        return false;
    QString digits = m.captured(1);
    digits.remove(QLatin1Char(','));
    const double parsed = digits.toDouble(&ok);
    if (!ok || !std::isfinite(parsed))
        return false;
    if (outValue)
        *outValue = parsed;
    return true;
}

QString buildSvgBarChart(const QVariantMap &valid) {
    const QStringList columns = valid.value(QStringLiteral("columns")).toStringList();
    const QVariantList rows = valid.value(QStringLiteral("rows")).toList();
    if (columns.size() < 2 || rows.isEmpty())
        return {};

    int metricCol = -1;
    QList<double> values;
    for (int col = 1; col < columns.size(); ++col) {
        QList<double> colValues;
        bool allNumeric = true;
        for (const QVariant &entry : rows) {
            const QStringList cells = entry.toMap().value(QStringLiteral("cells")).toStringList();
            double val = 0.0;
            if (col >= cells.size() || !parseNumericMetric(cells.at(col), &val)) {
                allNumeric = false;
                break;
            }
            colValues.append(val);
        }
        if (allNumeric && !colValues.isEmpty()) {
            metricCol = col;
            values = colValues;
            break;
        }
    }
    if (metricCol < 0)
        return {};

    double lower = 0.0;
    double upper = 0.0;
    for (double v : values) {
        lower = std::min(lower, v);
        upper = std::max(upper, v);
    }
    const double span = (upper - lower) > 0.0 ? (upper - lower) : 1.0;

    const int rowHeight = 32;
    const int labelWidth = 170;
    const int barAreaWidth = 360;
    const int valueWidth = 90;
    const int svgWidth = labelWidth + barAreaWidth + valueWidth + 24;
    const int svgHeight = 36 + static_cast<int>(rows.size()) * rowHeight + 12;
    const double zeroX = labelWidth + (0.0 - lower) / span * barAreaWidth;

    QString svg;
    svg.reserve(2048);
    svg += QStringLiteral("<div class=\"wp-chart\"><svg viewBox=\"0 0 %1 %2\" width=\"100%\" role=\"img\" aria-label=\"%3\">")
               .arg(svgWidth)
               .arg(svgHeight)
               .arg(columns.at(metricCol).toHtmlEscaped());
    svg += QStringLiteral("<text x=\"8\" y=\"22\" class=\"wp-chart-title\">%1</text>")
               .arg(columns.at(metricCol).toHtmlEscaped());
    svg += QStringLiteral("<line x1=\"%1\" y1=\"32\" x2=\"%1\" y2=\"%2\" class=\"wp-chart-axis\"/>")
               .arg(zeroX, 0, 'f', 1)
               .arg(svgHeight - 8);

    for (int i = 0; i < rows.size(); ++i) {
        const QStringList cells = rows.at(i).toMap().value(QStringLiteral("cells")).toStringList();
        const QString label = cells.isEmpty() ? QString() : cells.at(0).left(28);
        const QString rawVal = metricCol < cells.size() ? cells.at(metricCol).left(18) : QString();
        const double val = values.at(i);
        const int y = 38 + i * rowHeight;
        const double barX = labelWidth + (std::min(val, 0.0) - lower) / span * barAreaWidth;
        const double barW = std::max(2.0, std::abs(val) / span * barAreaWidth);

        svg += QStringLiteral("<text x=\"8\" y=\"%1\" class=\"wp-chart-label\">%2</text>")
                   .arg(y + 15)
                   .arg(label.toHtmlEscaped());
        svg += QStringLiteral("<rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"16\" rx=\"4\" class=\"wp-chart-bar\"/>")
                   .arg(barX, 0, 'f', 1)
                   .arg(y + 3)
                   .arg(barW, 0, 'f', 1);
        svg += QStringLiteral("<text x=\"%1\" y=\"%2\" class=\"wp-chart-value\">%3</text>")
                   .arg(labelWidth + barAreaWidth + 10)
                   .arg(y + 15)
                   .arg(rawVal.toHtmlEscaped());
    }
    svg += QStringLiteral("</svg></div>");
    return svg;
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

QString ResultTable::toHtmlFragment(const QVariantMap &table, const QString &sourceLabel) {
    const QVariantMap valid = normalize(table);
    if (valid.isEmpty())
        return {};
    const QString srcLabel = sourceLabel.trimmed().isEmpty() ? QStringLiteral("Source") : sourceLabel.trimmed();
    const bool includeSources = valid.value(QStringLiteral("hasSources")).toBool();
    const QString title = valid.value(QStringLiteral("title")).toString();

    QString html;
    html.reserve(2048);
    html += QStringLiteral("<section class=\"wp-table-block\">");
    if (!title.isEmpty())
        html += QStringLiteral("<h2 class=\"wp-table-title\">%1</h2>").arg(title.toHtmlEscaped());
    html += QStringLiteral("<div class=\"wp-table-wrap\"><table class=\"wp-table\"><thead><tr>");
    for (const QString &col : valid.value(QStringLiteral("columns")).toStringList())
        html += QStringLiteral("<th>%1</th>").arg(col.toHtmlEscaped());
    if (includeSources)
        html += QStringLiteral("<th>%1</th>").arg(srcLabel.toHtmlEscaped());
    html += QStringLiteral("</tr></thead><tbody>");

    for (const QVariant &entry : valid.value(QStringLiteral("rows")).toList()) {
        const QVariantMap row = entry.toMap();
        html += QStringLiteral("<tr>");
        for (const QString &cell : row.value(QStringLiteral("cells")).toStringList())
            html += QStringLiteral("<td>%1</td>").arg(cell.toHtmlEscaped());
        if (includeSources) {
            const QString url = row.value(QStringLiteral("url")).toString();
            if (!url.isEmpty()) {
                html += QStringLiteral("<td><a href=\"%1\" rel=\"noopener noreferrer\">%2</a></td>")
                            .arg(url.toHtmlEscaped(), srcLabel.toHtmlEscaped());
            } else {
                html += QStringLiteral("<td>—</td>");
            }
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</tbody></table></div>");
    html += buildSvgBarChart(valid);
    html += QStringLiteral("</section>");
    return html;
}

QString ResultTable::toHtml(const QVariantMap &table, const QString &sourceLabel) {
    const QVariantMap valid = normalize(table);
    if (valid.isEmpty())
        return {};
    const QString title = valid.value(QStringLiteral("title")).toString().isEmpty()
        ? QStringLiteral("Comparison table")
        : valid.value(QStringLiteral("title")).toString();
    QString html;
    html += QStringLiteral("<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                           "<title>%1</title><style>"
                           "body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;color:#1f2937;background:#fff;max-width:960px;margin:2rem auto;padding:0 1.25rem;}"
                           ".wp-table-title{font-size:1.3rem;font-weight:600;margin:0 0 .8rem 0;}"
                           ".wp-table-wrap{overflow-x:auto;border:1px solid #d5dbe3;border-radius:8px;}"
                           "table.wp-table{width:100%;border-collapse:collapse;font-size:.92rem;}"
                           "table.wp-table th,table.wp-table td{padding:.6rem .8rem;text-align:left;border-bottom:1px solid #e6ebf1;}"
                           "table.wp-table thead th{background:#f4f6f9;font-weight:600;}"
                           "table.wp-table tbody tr:nth-child(even){background:#fafbfd;}"
                           "a{color:#174884;text-decoration:none;}"
                           ".wp-chart{margin:1.25rem 0 0 0;padding:.75rem;border:1px solid #d5dbe3;border-radius:8px;background:#fff;}"
                           ".wp-chart-title{font-size:13px;font-weight:600;fill:#1f2937;}"
                           ".wp-chart-label{font-size:12px;fill:#374151;}"
                           ".wp-chart-value{font-size:12px;font-weight:600;fill:#1f2937;}"
                           ".wp-chart-axis{stroke:#9ca3af;stroke-width:1;}"
                           ".wp-chart-bar{fill:#2563eb;}"
                           "</style></head><body>%2</body></html>")
                .arg(title.toHtmlEscaped(), toHtmlFragment(valid, sourceLabel));
    return html;
}

QVariantList ResultTable::buildSlides(const QString &title, const QString &body, const QVariantMap &table) {
    QVariantList slides;
    const QVariantMap validTable = normalize(table);
    QString deckTitle = title.simplified().left(160);
    if (deckTitle.isEmpty())
        deckTitle = validTable.value(QStringLiteral("title")).toString();
    if (deckTitle.isEmpty())
        deckTitle = QStringLiteral("Waypoint Presentation");

    QString normalizedBody = body;
    normalizedBody.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalizedBody.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    QString currentHeading = QStringLiteral("Overview");
    QStringList currentPoints;
    static const QRegularExpression bulletRe(QStringLiteral("^(?:[-*+]|\\d+[.)])\\s+(.+)$"));

    const auto flushSection = [&]() {
        if (currentPoints.isEmpty())
            return;
        for (qsizetype i = 0; i < currentPoints.size(); i += 5) {
            const QStringList chunk = currentPoints.mid(i, 5);
            slides.append(QVariantMap{
                {QStringLiteral("kind"), QStringLiteral("points")},
                {QStringLiteral("title"), i == 0 ? currentHeading : currentHeading + QStringLiteral(" (cont.)")},
                {QStringLiteral("points"), chunk}
            });
        }
        currentPoints.clear();
    };

    for (const QString &raw : normalizedBody.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QStringLiteral("```")) || line.startsWith(QLatin1Char('|')))
            continue;
        if (line.startsWith(QStringLiteral("#"))) {
            flushSection();
            QString heading = line;
            while (heading.startsWith(QLatin1Char('#')))
                heading.remove(0, 1);
            currentHeading = heading.trimmed().left(100);
            if (currentHeading.isEmpty())
                currentHeading = QStringLiteral("Summary");
            continue;
        }
        const QRegularExpressionMatch bm = bulletRe.match(line);
        if (bm.hasMatch())
            currentPoints.append(bm.captured(1).trimmed().left(280));
        else
            currentPoints.append(line.left(280));
    }
    flushSection();

    QVariantMap titleSlide{
        {QStringLiteral("kind"), QStringLiteral("title")},
        {QStringLiteral("title"), deckTitle},
        {QStringLiteral("subtitle"), QStringLiteral("Generated by Waypoint")}
    };
    slides.prepend(titleSlide);

    if (!validTable.isEmpty()) {
        slides.append(QVariantMap{
            {QStringLiteral("kind"), QStringLiteral("table")},
            {QStringLiteral("title"), validTable.value(QStringLiteral("title")).toString().isEmpty()
                 ? QStringLiteral("Comparison")
                 : validTable.value(QStringLiteral("title")).toString()},
            {QStringLiteral("table"), validTable}
        });
    }
    return slides;
}

QString ResultTable::toSlidesHtml(const QString &title, const QString &body, const QVariantMap &table,
                                  const QString &sourceLabel) {
    const QVariantList slides = buildSlides(title, body, table);
    if (slides.isEmpty())
        return {};
    const QString deckTitle = slides.first().toMap().value(QStringLiteral("title")).toString();

    QString slidesMarkup;
    for (int i = 0; i < slides.size(); ++i) {
        const QVariantMap slide = slides.at(i).toMap();
        const QString kind = slide.value(QStringLiteral("kind")).toString();
        const QString heading = slide.value(QStringLiteral("title")).toString();
        slidesMarkup += QStringLiteral("<section class=\"slide%1\" data-slide=\"%2\">")
                            .arg(i == 0 ? QStringLiteral(" active") : QString())
                            .arg(i);
        if (kind == QStringLiteral("title")) {
            slidesMarkup += QStringLiteral("<div class=\"hero\"><h1>%1</h1><p class=\"subtitle\">%2</p></div>")
                                .arg(heading.toHtmlEscaped(),
                                     slide.value(QStringLiteral("subtitle")).toString().toHtmlEscaped());
        } else if (kind == QStringLiteral("table")) {
            slidesMarkup += QStringLiteral("<h2>%1</h2>").arg(heading.toHtmlEscaped());
            slidesMarkup += toHtmlFragment(slide.value(QStringLiteral("table")).toMap(), sourceLabel);
        } else {
            slidesMarkup += QStringLiteral("<h2>%1</h2><ul class=\"points\">").arg(heading.toHtmlEscaped());
            for (const QString &pt : slide.value(QStringLiteral("points")).toStringList())
                slidesMarkup += QStringLiteral("<li>%1</li>").arg(pt.toHtmlEscaped());
            slidesMarkup += QStringLiteral("</ul>");
        }
        slidesMarkup += QStringLiteral("</section>");
    }

    QString html;
    html.reserve(4096 + slidesMarkup.size());
    html += QStringLiteral(
        "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>%1</title><style>"
        "*{box-sizing:border-box;}"
        "body{margin:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:#0f172a;color:#f8fafc;}"
        ".deck{min-height:100vh;display:flex;align-items:center;justify-content:center;padding:2rem 2rem 5rem 2rem;}"
        ".slide{display:none;width:100%;max-width:1040px;min-height:70vh;background:#ffffff;color:#0f172a;"
        "border-radius:16px;padding:3rem 3.5rem;box-shadow:0 24px 64px rgba(0,0,0,.35);}"
        ".slide.active{display:flex;flex-direction:column;justify-content:center;}"
        ".hero h1{font-size:2.6rem;margin:0 0 1rem 0;line-height:1.15;color:#0f172a;}"
        ".subtitle{font-size:1.15rem;color:#475569;margin:0;}"
        "h2{font-size:1.85rem;margin:0 0 1.25rem 0;color:#1e293b;border-bottom:2px solid #e2e8f0;padding-bottom:.6rem;}"
        ".points{font-size:1.22rem;line-height:1.65;margin:0;padding-left:1.5rem;}"
        ".points li{margin-bottom:.75rem;}"
        ".wp-table-title{display:none;}"
        ".wp-table-wrap{overflow-x:auto;border:1px solid #cbd5e1;border-radius:10px;}"
        "table.wp-table{width:100%;border-collapse:collapse;font-size:.98rem;}"
        "table.wp-table th,table.wp-table td{padding:.65rem .85rem;text-align:left;border-bottom:1px solid #e2e8f0;}"
        "table.wp-table thead th{background:#f1f5f9;font-weight:600;}"
        "table.wp-table tbody tr:nth-child(even){background:#f8fafc;}"
        "a{color:#1d4ed8;text-decoration:none;}"
        ".wp-chart{margin:1rem 0 0 0;padding:.75rem;border:1px solid #cbd5e1;border-radius:10px;background:#fff;}"
        ".wp-chart-title{font-size:13px;font-weight:600;fill:#0f172a;}"
        ".wp-chart-label{font-size:12px;fill:#334155;}"
        ".wp-chart-value{font-size:12px;font-weight:600;fill:#0f172a;}"
        ".wp-chart-axis{stroke:#94a3b8;stroke-width:1;}"
        ".wp-chart-bar{fill:#2563eb;}"
        ".nav{position:fixed;left:0;right:0;bottom:0;display:flex;align-items:center;justify-content:center;gap:1rem;"
        "padding:.85rem 1.25rem;background:rgba(15,23,42,.92);backdrop-filter:blur(8px);}"
        ".nav button{border:1px solid #334155;background:#1e293b;color:#f8fafc;border-radius:8px;padding:.45rem 1rem;"
        "font-size:.95rem;cursor:pointer;}"
        ".nav button:hover{background:#334155;}"
        ".counter{font-size:.95rem;color:#cbd5e1;min-width:4.5rem;text-align:center;}"
        "@media print{body{background:#fff;}.deck{display:block;padding:0;}.slide{display:block!important;box-shadow:none;page-break-after:always;}.nav{display:none;}}"
        "</style></head><body><main class=\"deck\">%2</main>"
        "<footer class=\"nav\"><button id=\"prev\" type=\"button\">Previous</button>"
        "<span class=\"counter\" id=\"counter\">1 / %3</span>"
        "<button id=\"next\" type=\"button\">Next</button></footer>"
        "<script>"
        "const slides=Array.from(document.querySelectorAll('.slide'));"
        "let idx=0;"
        "function show(n){idx=Math.max(0,Math.min(slides.length-1,n));"
        "slides.forEach((s,i)=>s.classList.toggle('active',i===idx));"
        "document.getElementById('counter').textContent=(idx+1)+' / '+slides.length;}"
        "document.getElementById('prev').addEventListener('click',()=>show(idx-1));"
        "document.getElementById('next').addEventListener('click',()=>show(idx+1));"
        "document.addEventListener('keydown',e=>{"
        "if(e.key==='ArrowRight'||e.key===' '||e.key==='PageDown')show(idx+1);"
        "else if(e.key==='ArrowLeft'||e.key==='PageUp')show(idx-1);"
        "else if(e.key==='Home')show(0);"
        "else if(e.key==='End')show(slides.length-1);});"
        "</script></body></html>")
        .arg(deckTitle.toHtmlEscaped(), slidesMarkup, QString::number(slides.size()));
    return html;
}

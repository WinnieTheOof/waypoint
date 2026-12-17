#include "reportexport.h"
#include "resulttable.h"

#include <QColor>
#include <QFont>
#include <QMarginsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringList>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <QUrl>
#include <QVariant>

namespace {
class ReportDocument : public QTextDocument {
protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

QString safeWebUrl(const QString &raw) {
    QUrl url(raw.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
            || url.toEncoded().size() > 2000
            || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) {
        return {};
    }
    return url.toString(QUrl::FullyEncoded);
}

QString formatInlineEscaped(const QString &text) {
    static const QRegularExpression linkRe(QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)\\)"));
    QString out;
    out.reserve(text.size() + 32);
    qsizetype lastPos = 0;
    auto it = linkRe.globalMatch(text);
    while (it.hasNext()) {
        const auto match = it.next();
        out += text.mid(lastPos, match.capturedStart() - lastPos).toHtmlEscaped();
        const QString label = match.captured(1);
        const QString href = safeWebUrl(match.captured(2));
        if (!href.isEmpty()) {
            out += QStringLiteral("<a href=\"%1\" rel=\"noopener noreferrer\">%2</a>")
                       .arg(href.toHtmlEscaped(), label.toHtmlEscaped());
        } else {
            out += match.captured(0).toHtmlEscaped();
        }
        lastPos = match.capturedEnd();
    }
    out += text.mid(lastPos).toHtmlEscaped();
    return out;
}

QString renderSafeMarkdownBody(const QString &body) {
    QString normalized = body;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    const QStringList lines = normalized.split(QLatin1Char('\n'));
    QString html;
    html.reserve(normalized.size() + 256);

    bool inList = false;
    bool inCode = false;
    QStringList paragraphLines;
    QStringList codeLines;

    const auto flushParagraph = [&]() {
        if (paragraphLines.isEmpty())
            return;
        html += QStringLiteral("<p>%1</p>").arg(formatInlineEscaped(paragraphLines.join(QLatin1Char(' '))));
        paragraphLines.clear();
    };
    const auto closeList = [&]() {
        if (inList) {
            html += QStringLiteral("</ul>");
            inList = false;
        }
    };

    static const QRegularExpression bulletRe(QStringLiteral("^(?:[-*+]|\\d+[.)])\\s+(.+)$"));

    for (const QString &rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.startsWith(QStringLiteral("```"))) {
            flushParagraph();
            closeList();
            if (!inCode) {
                inCode = true;
                codeLines.clear();
            } else {
                html += QStringLiteral("<pre><code>%1</code></pre>")
                            .arg(codeLines.join(QLatin1Char('\n')).toHtmlEscaped());
                inCode = false;
                codeLines.clear();
            }
            continue;
        }
        if (inCode) {
            codeLines.append(rawLine);
            continue;
        }
        if (trimmed.isEmpty()) {
            flushParagraph();
            closeList();
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("### "))) {
            flushParagraph();
            closeList();
            html += QStringLiteral("<h3>%1</h3>").arg(formatInlineEscaped(trimmed.mid(4).trimmed()));
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("## ")) || trimmed.startsWith(QStringLiteral("# "))) {
            flushParagraph();
            closeList();
            const qsizetype offset = trimmed.startsWith(QStringLiteral("## ")) ? 3 : 2;
            html += QStringLiteral("<h2>%1</h2>").arg(formatInlineEscaped(trimmed.mid(offset).trimmed()));
            continue;
        }
        const auto match = bulletRe.match(trimmed);
        if (match.hasMatch()) {
            flushParagraph();
            if (!inList) {
                html += QStringLiteral("<ul>");
                inList = true;
            }
            html += QStringLiteral("<li>%1</li>").arg(formatInlineEscaped(match.captured(1).trimmed()));
            continue;
        }
        closeList();
        paragraphLines.append(trimmed);
    }

    if (inCode) {
        html += QStringLiteral("<pre><code>%1</code></pre>")
                    .arg(codeLines.join(QLatin1Char('\n')).toHtmlEscaped());
    }
    flushParagraph();
    closeList();
    return html;
}

bool writeUtf8Atomically(const QString &path, const QString &content) {
    if (path.trimmed().isEmpty() || content.isEmpty())
        return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = content.toUtf8();
    if (file.write(bytes) != bytes.size())
        return false;
    return file.pos() > 0 && file.commit();
}
}

bool ReportExport::write(const QString &path, const QString &title, const QString &body, bool pdf) {
    if (body.trimmed().isEmpty())
        return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;

    const auto heading = title.simplified().left(200);
    const auto markdown = QStringLiteral("# ") + heading + QStringLiteral("\n\n") + body + QStringLiteral("\n");
    if (pdf) {
        QPdfWriter writer(&file);
        writer.setTitle(heading);
        writer.setCreator(QStringLiteral("Waypoint"));
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(), QPageLayout::Millimeter);
        writer.setResolution(96);

        ReportDocument document;
        auto font = document.defaultFont();
        font.setPointSizeF(10.5);
        document.setDefaultFont(font);
        auto layout = document.defaultTextOption();
        layout.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        document.setDefaultTextOption(layout);
        const auto features = QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)
            | QTextDocument::MarkdownNoHTML;
        document.setMarkdown(markdown, features);

        QList<QTextCursor> links;
        for (auto block = document.begin(); block.isValid(); block = block.next()) {
            for (auto fragment = block.begin(); !fragment.atEnd(); ++fragment) {
                const auto text = fragment.fragment();
                if (!text.charFormat().isAnchor())
                    continue;
                QTextCursor link(&document);
                link.setPosition(text.position());
                link.setPosition(text.position() + text.length(), QTextCursor::KeepAnchor);
                links.append(link);
            }
        }
        QTextCharFormat ink;
        ink.setForeground(QColor(QStringLiteral("#174884")));
        for (auto &link : links)
            link.mergeCharFormat(ink);
        document.print(&writer);
    } else {
        const auto text = markdown.toUtf8();
        if (file.write(text) != text.size())
            return false;
    }
    return file.pos() > 0 && file.commit();
}

bool ReportExport::writeHtml(const QString &path, const QString &title, const QString &body,
                             const QVariantMap &table, const QString &sourceLabel) {
    if (path.trimmed().isEmpty())
        return false;
    const QVariantMap validTable = ResultTable::normalize(table);
    if (body.trimmed().isEmpty() && validTable.isEmpty())
        return false;

    QString heading = title.simplified().left(200);
    if (heading.isEmpty())
        heading = validTable.value(QStringLiteral("title")).toString();
    if (heading.isEmpty())
        heading = QStringLiteral("Report");

    QString html;
    html.reserve(2048 + body.size() * 2);
    html += QStringLiteral("<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                           "<title>%1</title><style>"
                           "body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;"
                           "color:#1f2937;background:#ffffff;max-width:960px;margin:2rem auto;padding:0 1.25rem;line-height:1.6;}"
                           "h1{font-size:1.75rem;margin:0 0 1rem 0;line-height:1.25;border-bottom:1px solid #e5e7eb;padding-bottom:.5rem;}"
                           "h2{font-size:1.3rem;margin:1.5rem 0 .6rem 0;}"
                           "h3{font-size:1.08rem;margin:1.2rem 0 .45rem 0;}"
                           "p{margin:.65rem 0;}"
                           "ul{margin:.65rem 0 .9rem 1.3rem;padding:0;}"
                           "li{margin-bottom:.3rem;}"
                           "pre{background:#f4f6f9;border:1px solid #e2e8f0;border-radius:6px;padding:.75rem 1rem;overflow-x:auto;}"
                           "code{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:.9rem;}"
                           "a{color:#174884;text-decoration:none;}"
                           "a:hover{text-decoration:underline;}"
                           ".wp-table-block{margin:1.5rem 0;}"
                           ".wp-table-title{font-size:1.15rem;font-weight:600;margin:0 0 .65rem 0;}"
                           ".wp-table-wrap{overflow-x:auto;border:1px solid #d5dbe3;border-radius:8px;}"
                           "table.wp-table{width:100%;border-collapse:collapse;font-size:.92rem;}"
                           "table.wp-table th,table.wp-table td{padding:.55rem .75rem;text-align:left;border-bottom:1px solid #e6ebf1;}"
                           "table.wp-table thead th{background:#f4f6f9;font-weight:600;}"
                           "table.wp-table tbody tr:nth-child(even){background:#fafbfd;}"
                           ".wp-chart{margin:1rem 0 0 0;padding:.75rem;border:1px solid #d5dbe3;border-radius:8px;background:#fff;}"
                           ".wp-chart-title{font-size:13px;font-weight:600;fill:#1f2937;}"
                           ".wp-chart-label{font-size:12px;fill:#374151;}"
                           ".wp-chart-value{font-size:12px;font-weight:600;fill:#1f2937;}"
                           ".wp-chart-axis{stroke:#9ca3af;stroke-width:1;}"
                           ".wp-chart-bar{fill:#2563eb;}"
                           "@media print{body{margin:0;max-width:none;}}"
                           "</style></head><body><article><h1>%1</h1>")
                .arg(heading.toHtmlEscaped());
    if (!body.trimmed().isEmpty())
        html += renderSafeMarkdownBody(body);
    if (!validTable.isEmpty())
        html += ResultTable::toHtmlFragment(validTable, sourceLabel);
    html += QStringLiteral("</article></body></html>");

    return writeUtf8Atomically(path, html);
}

bool ReportExport::writeSlidesHtml(const QString &path, const QString &title, const QString &body,
                                   const QVariantMap &table, const QString &sourceLabel) {
    if (path.trimmed().isEmpty())
        return false;
    const QVariantMap validTable = ResultTable::normalize(table);
    if (body.trimmed().isEmpty() && validTable.isEmpty())
        return false;

    const QString slidesHtml = ResultTable::toSlidesHtml(title, body, validTable, sourceLabel);
    if (slidesHtml.isEmpty())
        return false;
    return writeUtf8Atomically(path, slidesHtml);
}

#include "reportexport.h"

#include <QColor>
#include <QFont>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextBlock>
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
}

bool ReportExport::write(const QString &path, const QString &title, const QString &body, bool pdf) {
    if (body.trimmed().isEmpty())
        return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;

    const auto heading = title.simplified().left(200);
    const auto markdown = "# " + heading + "\n\n" + body + "\n";
    if (pdf) {
        QPdfWriter writer(&file);
        writer.setTitle(heading);
        writer.setCreator("Waypoint");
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
        ink.setForeground(QColor("#174884"));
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

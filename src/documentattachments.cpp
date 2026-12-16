#include "documentattachments.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QStringList>
#include <utility>

namespace {
constexpr qsizetype maxTextBytes = 16004;
constexpr qsizetype maxMarkupBytes = 65536;
constexpr qsizetype maxSingleExcerptChars = 4000;
constexpr qint64 maxPdfBytes = 32 * 1024 * 1024;
constexpr qsizetype maxFolderFiles = 12;
constexpr qsizetype maxFolderChars = 12000;
constexpr int maxFolderDepth = 6;
constexpr int maxVisitedEntries = 2000;

QString fileKindForSuffix(const QString &suffix) {
    const auto ext = suffix.toLower();
    if (ext == "pdf")
        return QStringLiteral("pdf");
    if (ext == "html" || ext == "htm")
        return QStringLiteral("html");
    if (ext == "rtf")
        return QStringLiteral("rtf");
    static const QSet<QString> textExtensions{
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("log"),
        QStringLiteral("csv"), QStringLiteral("tsv"), QStringLiteral("json"),
        QStringLiteral("yaml"), QStringLiteral("yml"), QStringLiteral("org"),
        QStringLiteral("rst"), QStringLiteral("tex"), QStringLiteral("ini"),
        QStringLiteral("toml")
    };
    if (textExtensions.contains(ext))
        return QStringLiteral("text");
    static const QSet<QString> codeExtensions{
        QStringLiteral("xml"), QStringLiteral("css"), QStringLiteral("js"),
        QStringLiteral("mjs"), QStringLiteral("ts"), QStringLiteral("tsx"),
        QStringLiteral("jsx"), QStringLiteral("py"), QStringLiteral("cpp"),
        QStringLiteral("cc"), QStringLiteral("c"), QStringLiteral("h"),
        QStringLiteral("hpp"), QStringLiteral("rs"), QStringLiteral("go"),
        QStringLiteral("sh"), QStringLiteral("qml"), QStringLiteral("sql")
    };
    if (codeExtensions.contains(ext))
        return QStringLiteral("code");
    return {};
}

void trimIncompleteUtf8Tail(QByteArray &bytes) {
    if (bytes.isEmpty())
        return;
    const qsizetype size = bytes.size();
    const qsizetype maxBack = qMin<qsizetype>(size, 4);
    for (qsizetype back = 1; back <= maxBack; ++back) {
        const auto byte = static_cast<unsigned char>(bytes.at(size - back));
        if ((byte & 0x80) == 0)
            return;
        if ((byte & 0xC0) == 0xC0) {
            qsizetype expected = 1;
            if ((byte & 0xE0) == 0xC0)
                expected = 2;
            else if ((byte & 0xF0) == 0xE0)
                expected = 3;
            else if ((byte & 0xF8) == 0xF0)
                expected = 4;
            if (back < expected)
                bytes.chop(back);
            return;
        }
    }
}

bool looksBinary(const QByteArray &bytes) {
    for (char raw : bytes) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch == 0)
            return true;
        if (ch < 0x20 && ch != '\t' && ch != '\n' && ch != '\v' && ch != '\f' && ch != '\r')
            return true;
    }
    return false;
}

QString normalizeExtractedLines(const QString &input) {
    QString normalized = input;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList rawLines = normalized.split(QLatin1Char('\n'));
    QStringList lines;
    bool previousBlank = true;
    static const QRegularExpression horizontalSpace(QStringLiteral("[ \\t\\f\\v]+"));
    for (const QString &raw : rawLines) {
        QString line = raw;
        line.replace(horizontalSpace, QStringLiteral(" "));
        line = line.trimmed();
        if (line.isEmpty()) {
            if (!previousBlank) {
                lines.append(QString());
                previousBlank = true;
            }
            continue;
        }
        lines.append(line);
        previousBlank = false;
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines.join(QLatin1Char('\n'));
}

QString decodeHtmlEntities(const QString &input) {
    QString out;
    out.reserve(input.size());
    static const QRegularExpression numericEntity(QStringLiteral("&#(?:x([0-9A-Fa-f]{1,6})|([0-9]{1,7}));"));
    qsizetype lastPos = 0;
    auto it = numericEntity.globalMatch(input);
    while (it.hasNext()) {
        const auto match = it.next();
        out.append(input.mid(lastPos, match.capturedStart() - lastPos));
        bool ok = false;
        const uint codePoint = !match.captured(1).isEmpty()
            ? match.captured(1).toUInt(&ok, 16)
            : match.captured(2).toUInt(&ok, 10);
        if (ok && codePoint > 0 && codePoint <= 0x10FFFF) {
            const char32_t cp = static_cast<char32_t>(codePoint);
            out.append(QString::fromUcs4(&cp, 1));
        } else {
            out.append(match.captured(0));
        }
        lastPos = match.capturedEnd();
    }
    out.append(input.mid(lastPos));

    out.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<"), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&gt;"), QStringLiteral(">"), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&quot;"), QStringLiteral("\""), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&apos;"), QStringLiteral("'"), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&ndash;"), QStringLiteral("\u2013"), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&mdash;"), QStringLiteral("\u2014"), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&hellip;"), QStringLiteral("\u2026"), Qt::CaseInsensitive);
    out.replace(QStringLiteral("&amp;"), QStringLiteral("&"), Qt::CaseInsensitive);
    return out;
}

QString extractHtmlText(const QString &html) {
    QString text = html;
    static const QRegularExpression commentRe(
        QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression scriptRe(
        QStringLiteral("<script\\b[^>]*>.*?</script>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression styleRe(
        QStringLiteral("<style\\b[^>]*>.*?</style>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression noscriptRe(
        QStringLiteral("<noscript\\b[^>]*>.*?</noscript>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression svgRe(
        QStringLiteral("<svg\\b[^>]*>.*?</svg>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression blockTagRe(
        QStringLiteral("</?(?:p|div|li|tr|h[1-6]|blockquote|pre|section|article|header|footer|nav|main|aside|dt|dd|ul|ol|table|thead|tbody|tfoot|br|hr)\\b[^>]*>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression cellTagRe(
        QStringLiteral("</?(?:td|th)\\b[^>]*>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression anyTagRe(QStringLiteral("<[^>]*>"));

    text.remove(commentRe);
    text.remove(scriptRe);
    text.remove(styleRe);
    text.remove(noscriptRe);
    text.remove(svgRe);
    text.replace(blockTagRe, QStringLiteral("\n"));
    text.replace(cellTagRe, QStringLiteral(" "));
    text.remove(anyTagRe);
    return normalizeExtractedLines(decodeHtmlEntities(text));
}

QChar decodeRtfByte(int value) {
    switch (value) {
    case 0x85: return QChar(0x2026);
    case 0x91:
    case 0x92: return QLatin1Char('\'');
    case 0x93:
    case 0x94: return QLatin1Char('"');
    case 0x96: return QChar(0x2013);
    case 0x97: return QChar(0x2014);
    case 0xA0: return QLatin1Char(' ');
    default: return QChar(value);
    }
}

QString extractRtfText(const QString &rtf) {
    const QString trimmed = rtf.trimmed();
    if (!trimmed.startsWith(QStringLiteral("{\\rtf")))
        return {};

    static const QSet<QString> skipDestinations{
        QStringLiteral("fonttbl"), QStringLiteral("colortbl"), QStringLiteral("stylesheet"),
        QStringLiteral("info"), QStringLiteral("pict"), QStringLiteral("object"),
        QStringLiteral("header"), QStringLiteral("footer"), QStringLiteral("headerl"),
        QStringLiteral("headerr"), QStringLiteral("headerf"), QStringLiteral("footerl"),
        QStringLiteral("footerr"), QStringLiteral("footerf"), QStringLiteral("footnote"),
        QStringLiteral("listtable"), QStringLiteral("listoverridetable"), QStringLiteral("revtbl"),
        QStringLiteral("rsidtbl"), QStringLiteral("generator"), QStringLiteral("mmathPr"),
        QStringLiteral("fldinst"), QStringLiteral("datafield"), QStringLiteral("themedata"),
        QStringLiteral("colorschememapping"), QStringLiteral("latentstyles"),
        QStringLiteral("datastore"), QStringLiteral("xmlnstbl")
    };

    struct GroupState {
        int uc = 1;
        bool skip = false;
    };

    QList<GroupState> stack{GroupState{}};
    QString out;
    out.reserve(trimmed.size());

    const qsizetype len = trimmed.size();
    qsizetype i = 0;
    while (i < len) {
        const QChar ch = trimmed.at(i);
        if (ch == QLatin1Char('{')) {
            if (stack.size() < 128)
                stack.append(stack.last());
            ++i;
            continue;
        }
        if (ch == QLatin1Char('}')) {
            if (stack.size() > 1)
                stack.removeLast();
            ++i;
            continue;
        }
        if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n')) {
            ++i;
            continue;
        }
        if (ch != QLatin1Char('\\')) {
            if (!stack.last().skip)
                out.append(ch);
            ++i;
            continue;
        }

        ++i;
        if (i >= len)
            break;
        const QChar esc = trimmed.at(i);
        if (esc == QLatin1Char('\\') || esc == QLatin1Char('{') || esc == QLatin1Char('}')) {
            if (!stack.last().skip)
                out.append(esc);
            ++i;
            continue;
        }
        if (esc == QLatin1Char('*')) {
            stack.last().skip = true;
            ++i;
            continue;
        }
        if (esc == QLatin1Char('~')) {
            if (!stack.last().skip)
                out.append(QLatin1Char(' '));
            ++i;
            continue;
        }
        if (esc == QLatin1Char('_')) {
            if (!stack.last().skip)
                out.append(QLatin1Char('-'));
            ++i;
            continue;
        }
        if (esc == QLatin1Char('-')) {
            ++i;
            continue;
        }
        if (esc == QLatin1Char('\n') || esc == QLatin1Char('\r')) {
            if (!stack.last().skip)
                out.append(QLatin1Char('\n'));
            ++i;
            continue;
        }
        if (esc == QLatin1Char('\'')) {
            if (i + 2 < len) {
                bool ok = false;
                const int byteVal = trimmed.mid(i + 1, 2).toInt(&ok, 16);
                if (ok && byteVal > 0 && !stack.last().skip)
                    out.append(decodeRtfByte(byteVal));
                i += 3;
            } else {
                ++i;
            }
            continue;
        }
        if (!esc.isLetter()) {
            ++i;
            continue;
        }

        const qsizetype wordStart = i;
        while (i < len && trimmed.at(i).isLetter())
            ++i;
        const QString word = trimmed.mid(wordStart, i - wordStart);

        bool hasParam = false;
        int param = 0;
        if (i < len && (trimmed.at(i) == QLatin1Char('-') || trimmed.at(i).isDigit())) {
            const qsizetype numStart = i;
            if (trimmed.at(i) == QLatin1Char('-'))
                ++i;
            while (i < len && trimmed.at(i).isDigit())
                ++i;
            if (i > numStart + (trimmed.at(numStart) == QLatin1Char('-') ? 1 : 0))
                param = trimmed.mid(numStart, i - numStart).toInt(&hasParam);
        }
        if (i < len && trimmed.at(i) == QLatin1Char(' '))
            ++i;

        if (skipDestinations.contains(word)) {
            stack.last().skip = true;
            continue;
        }
        if (word == QLatin1String("uc") && hasParam && param >= 0) {
            stack.last().uc = qMin(param, 16);
            continue;
        }
        if (stack.last().skip)
            continue;
        if (word == QLatin1String("par") || word == QLatin1String("line")) {
            out.append(QLatin1Char('\n'));
        } else if (word == QLatin1String("tab")) {
            out.append(QLatin1Char('\t'));
        } else if (word == QLatin1String("emdash")) {
            out.append(QChar(0x2014));
        } else if (word == QLatin1String("endash")) {
            out.append(QChar(0x2013));
        } else if (word == QLatin1String("lquote") || word == QLatin1String("rquote")) {
            out.append(QLatin1Char('\''));
        } else if (word == QLatin1String("ldblquote") || word == QLatin1String("rdblquote")) {
            out.append(QLatin1Char('"'));
        } else if (word == QLatin1String("u") && hasParam) {
            const int code = param < 0 ? param + 65536 : param;
            if (code > 0 && code <= 0xFFFF)
                out.append(QChar(static_cast<char16_t>(code)));
            int skipped = 0;
            while (skipped < stack.last().uc && i < len) {
                const QChar next = trimmed.at(i);
                if (next == QLatin1Char('{') || next == QLatin1Char('}'))
                    break;
                if (next == QLatin1Char('\\') && i + 3 < len && trimmed.at(i + 1) == QLatin1Char('\''))
                    i += 4;
                else
                    ++i;
                ++skipped;
            }
        }
    }
    return normalizeExtractedLines(out);
}

QVariantMap readTextBasedFile(const QFileInfo &info, const QString &kind, qsizetype maxChars) {
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not read %1.").arg(info.fileName())}};
    const qsizetype readLimit = (kind == QLatin1String("html") || kind == QLatin1String("rtf"))
        ? maxMarkupBytes
        : maxTextBytes;
    QByteArray bytes = file.read(readLimit);
    const bool fileTruncated = !file.atEnd();
    if (file.error() != QFileDevice::NoError || looksBinary(bytes))
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not read UTF-8 text from %1.").arg(info.fileName())}};
    if (fileTruncated)
        trimIncompleteUtf8Tail(bytes);
    auto decode = QStringDecoder(QStringDecoder::Utf8);
    const QString decoded = decode(bytes);
    if (decode.hasError() || decoded.contains(QChar::Null))
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not read UTF-8 text from %1.").arg(info.fileName())}};

    QString extractedText = decoded;
    if (kind == QLatin1String("html"))
        extractedText = extractHtmlText(decoded);
    else if (kind == QLatin1String("rtf"))
        extractedText = extractRtfText(decoded);

    if (extractedText.trimmed().isEmpty())
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not read UTF-8 text from %1.").arg(info.fileName())}};

    const QString title = info.fileName().left(200);
    const QString excerpt = extractedText.left(maxChars);
    const bool truncated = extractedText.size() > maxChars || fileTruncated;
    return {
        {"ok", true},
        {"kind", kind},
        {"title", title},
        {"name", title},
        {"path", info.absoluteFilePath()},
        {"text", excerpt},
        {"excerpt", excerpt},
        {"truncated", truncated}
    };
}

QVariantMap readPdfSync(const QFileInfo &info) {
    if (!info.isAbsolute() || !info.isFile() || !info.isReadable() || info.size() > maxPdfBytes)
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not read %1. Use a readable PDF up to 32 MB.").arg(info.fileName())}};
    const auto extractor = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
    if (extractor.isEmpty())
        return {{"ok", false}, {"error", DocumentAttachments::tr("PDF attachments need pdftotext from Poppler.")}};

    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(extractor, {QStringLiteral("-f"), QStringLiteral("1"), QStringLiteral("-l"), QStringLiteral("12"),
                              QStringLiteral("-enc"), QStringLiteral("UTF-8"), QStringLiteral("-nopgbrk"),
                              info.absoluteFilePath(), QStringLiteral("-")});
    if (!process.waitForStarted(2000))
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not extract readable text from %1.").arg(info.fileName())}};
    if (!process.waitForFinished(8000)) {
        process.kill();
        process.waitForFinished(1000);
        return {{"ok", false}, {"error", DocumentAttachments::tr("Reading %1 timed out.").arg(info.fileName())}};
    }
    QByteArray raw = process.readAllStandardOutput();
    const bool capped = raw.size() > maxTextBytes;
    if (capped) {
        raw.truncate(maxTextBytes);
        trimIncompleteUtf8Tail(raw);
    }
    const bool succeeded = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    auto decode = QStringDecoder(QStringDecoder::Utf8);
    const QString text = QString(decode(raw)).trimmed();
    if ((!succeeded && !capped) || decode.hasError() || text.isEmpty())
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not extract readable text from %1.").arg(info.fileName())}};

    const QString title = info.fileName().left(200);
    const QString excerpt = text.left(maxSingleExcerptChars);
    return {
        {"ok", true},
        {"kind", QStringLiteral("pdf")},
        {"title", title},
        {"name", title},
        {"path", info.absoluteFilePath()},
        {"text", excerpt},
        {"excerpt", excerpt},
        {"truncated", true}
    };
}
}

DocumentAttachments::DocumentAttachments(const Workspace &workspace, QObject *parent)
    : QObject(parent) {
    Q_UNUSED(workspace);
    pdf.setStandardErrorFile(QProcess::nullDevice());
    timeout.setSingleShot(true);
    timeout.setInterval(8000);
    connect(&timeout, &QTimer::timeout, this, [this] {
        timedOut = true;
        pdf.kill();
    });
    connect(&pdf, &QProcess::readyReadStandardOutput, this, &DocumentAttachments::readPdfOutput);
    connect(&pdf, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finishPdf(code == 0 && status == QProcess::NormalExit);
    });
    connect(&pdf, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishPdf(false);
    });
}

QVariantMap DocumentAttachments::readFile(const QUrl &url) {
    if (!url.isLocalFile() || !url.host().isEmpty())
        return {{"ok", false}, {"error", tr("Choose a local text document.")}};
    const QFileInfo info(url.toLocalFile());
    const QString kind = fileKindForSuffix(info.suffix());
    if (!info.isAbsolute() || !info.isFile() || kind.isEmpty())
        return {{"ok", false}, {"error", tr("Could not attach %1. Use a UTF-8 text document.").arg(info.fileName())}};
    if (kind == QLatin1String("pdf"))
        return readPdfSync(info);
    return readTextBasedFile(info, kind, maxSingleExcerptChars);
}

QVariantMap DocumentAttachments::readFolder(const QUrl &folderUrl) {
    if (!folderUrl.isLocalFile() || !folderUrl.host().isEmpty())
        return {{"ok", false}, {"kind", QStringLiteral("folder")}, {"name", QString()}, {"path", QString()},
                {"fileCount", 0}, {"truncated", false}, {"excerpt", QString()}, {"files", QVariantList{}},
                {"error", tr("Choose a local folder.")}};

    const QFileInfo dirInfo(folderUrl.toLocalFile());
    const QString dirName = dirInfo.fileName().isEmpty() ? dirInfo.absoluteFilePath() : dirInfo.fileName();
    if (!dirInfo.isAbsolute() || !dirInfo.exists() || !dirInfo.isDir() || !dirInfo.isReadable())
        return {{"ok", false}, {"kind", QStringLiteral("folder")}, {"name", dirName.left(200)},
                {"path", dirInfo.absoluteFilePath()}, {"fileCount", 0}, {"truncated", false},
                {"excerpt", QString()}, {"files", QVariantList{}},
                {"error", tr("Could not read folder %1.").arg(dirName)}};

    const QString canonicalRoot = dirInfo.canonicalFilePath();
    if (canonicalRoot.isEmpty())
        return {{"ok", false}, {"kind", QStringLiteral("folder")}, {"name", dirName.left(200)},
                {"path", dirInfo.absoluteFilePath()}, {"fileCount", 0}, {"truncated", false},
                {"excerpt", QString()}, {"files", QVariantList{}},
                {"error", tr("Could not read folder %1.").arg(dirName)}};

    const QString rootPrefix = canonicalRoot.endsWith(QLatin1Char('/'))
        ? canonicalRoot
        : canonicalRoot + QLatin1Char('/');
    const QDir rootDir(canonicalRoot);

    QList<QPair<QString, int>> queue{{canonicalRoot, 0}};
    QSet<QString> visitedDirs{canonicalRoot};
    QSet<QString> visitedFiles;
    QVariantList files;
    QString combined;
    bool truncated = false;
    bool stop = false;
    int visitedEntries = 0;

    while (!queue.isEmpty() && !stop && visitedEntries < maxVisitedEntries) {
        const auto current = queue.takeFirst();
        const QDir dir(current.first);
        const auto entries = dir.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable,
            QDir::Name | QDir::DirsLast);
        for (const QFileInfo &entry : entries) {
            if (++visitedEntries > maxVisitedEntries) {
                truncated = true;
                stop = true;
                break;
            }
            const QString name = entry.fileName();
            if (name.startsWith(QLatin1Char('.')))
                continue;

            const QString canonical = entry.canonicalFilePath();
            if (canonical.isEmpty())
                continue;
            if (canonical != canonicalRoot && !canonical.startsWith(rootPrefix))
                continue;

            if (entry.isDir()) {
                if (name == QLatin1String("node_modules") || name == QLatin1String(".git"))
                    continue;
                if (current.second < maxFolderDepth && !visitedDirs.contains(canonical)) {
                    visitedDirs.insert(canonical);
                    queue.append({canonical, current.second + 1});
                }
                continue;
            }
            if (!entry.isFile() || visitedFiles.contains(canonical))
                continue;
            visitedFiles.insert(canonical);

            const QString kind = fileKindForSuffix(entry.suffix());
            if (kind.isEmpty() || kind == QLatin1String("pdf"))
                continue;

            const QVariantMap extractedFile = readTextBasedFile(entry, kind, maxSingleExcerptChars);
            if (!extractedFile.value(QStringLiteral("ok")).toBool())
                continue;

            if (files.size() >= maxFolderFiles) {
                truncated = true;
                stop = true;
                break;
            }

            const QString relativePath = rootDir.relativeFilePath(canonical);
            const QString separator = combined.isEmpty() ? QString() : QStringLiteral("\n\n");
            const QString header = QStringLiteral("### %1\n").arg(relativePath);
            const qsizetype remaining = maxFolderChars - combined.size() - separator.size() - header.size();
            if (remaining <= 0) {
                truncated = true;
                stop = true;
                break;
            }

            const QString fileText = extractedFile.value(QStringLiteral("excerpt")).toString();
            const QString snippet = fileText.left(remaining);
            const bool fileTruncated = extractedFile.value(QStringLiteral("truncated")).toBool()
                || snippet.size() < fileText.size();
            if (fileTruncated)
                truncated = true;

            combined.append(separator);
            combined.append(header);
            combined.append(snippet);
            files.append(QVariantMap{
                {"name", relativePath},
                {"path", entry.absoluteFilePath()},
                {"kind", kind},
                {"size", static_cast<int>(snippet.size())},
                {"truncated", fileTruncated}
            });
            if (combined.size() >= maxFolderChars) {
                truncated = true;
                stop = true;
                break;
            }
        }
    }

    if (files.isEmpty())
        return {{"ok", false}, {"kind", QStringLiteral("folder")}, {"name", dirName.left(200)},
                {"path", dirInfo.absoluteFilePath()}, {"fileCount", 0}, {"truncated", false},
                {"excerpt", QString()}, {"files", QVariantList{}},
                {"error", tr("No readable text files found in %1.").arg(dirName)}};

    return {
        {"ok", true},
        {"kind", QStringLiteral("folder")},
        {"name", dirName.left(200)},
        {"title", dirName.left(200)},
        {"path", dirInfo.absoluteFilePath()},
        {"fileCount", static_cast<int>(files.size())},
        {"truncated", truncated},
        {"excerpt", combined},
        {"text", combined},
        {"files", files},
        {"error", QString()}
    };
}

bool DocumentAttachments::read(const QVariantList &urls) {
    if (reading || urls.isEmpty())
        return false;
    if (urls.size() > 4)
        results.append(QVariantMap{{"error", tr("Only the first four documents were read.")}});
    for (const auto &url : urls.sliced(0, qMin<qsizetype>(urls.size(), 4)))
        pending.append(url.toUrl());
    cancelled = false;
    reading = true;
    emit busyChanged();
    QTimer::singleShot(0, this, &DocumentAttachments::readNext);
    return true;
}

void DocumentAttachments::cancel() {
    if (!reading)
        return;
    cancelled = true;
    pending.clear();
    results.clear();
    timeout.stop();
    if (pdf.state() != QProcess::NotRunning)
        pdf.kill();
    else
        finishBatch();
}

void DocumentAttachments::readNext() {
    if (!reading || pdf.state() != QProcess::NotRunning)
        return;
    while (!pending.isEmpty()) {
        const auto url = pending.takeFirst();
        const QFileInfo file(url.toLocalFile());
        if (!url.isLocalFile() || !url.host().isEmpty() || file.suffix().compare("pdf", Qt::CaseInsensitive) != 0) {
            addResult(url, readFile(url));
            continue;
        }
        if (!file.isAbsolute() || !file.isFile() || !file.isReadable() || file.size() > maxPdfBytes) {
            addResult(url, {{"error", tr("Could not read %1. Use a readable PDF up to 32 MB.").arg(file.fileName())}});
            continue;
        }
        const auto extractor = QStandardPaths::findExecutable("pdftotext");
        if (extractor.isEmpty()) {
            addResult(url, {{"error", tr("PDF attachments need pdftotext from Poppler.")}});
            continue;
        }
        pdfUrl = url;
        extracted.clear();
        capped = false;
        timedOut = false;
        timeout.start();
        pdf.start(extractor, {"-f", "1", "-l", "12", "-enc", "UTF-8", "-nopgbrk", file.absoluteFilePath(), "-"});
        return;
    }
    finishBatch();
}

void DocumentAttachments::readPdfOutput() {
    const auto bytes = pdf.readAllStandardOutput();
    const auto remaining = maxTextBytes - extracted.size();
    extracted.append(bytes.first(qMin(remaining, bytes.size())));
    if (bytes.size() > remaining) {
        capped = true;
        if (pdf.state() != QProcess::NotRunning)
            pdf.kill();
    }
}

void DocumentAttachments::finishPdf(bool succeeded) {
    timeout.stop();
    if (!reading)
        return;
    if (cancelled) {
        finishBatch();
        return;
    }
    readPdfOutput();
    const auto title = QFileInfo(pdfUrl.toLocalFile()).fileName();
    auto decode = QStringDecoder(QStringDecoder::Utf8);
    const QString text = QString(decode(extracted)).trimmed();
    if (timedOut)
        addResult(pdfUrl, {{"error", tr("Reading %1 timed out.").arg(title)}});
    else if ((!succeeded && !capped) || decode.hasError() || text.isEmpty())
        addResult(pdfUrl, {{"error", tr("Could not extract readable text from %1.").arg(title)}});
    else
        addResult(pdfUrl, {{"title", title.left(200)}, {"text", text.left(4000)}, {"truncated", true}});
    QTimer::singleShot(0, this, &DocumentAttachments::readNext);
}

void DocumentAttachments::addResult(const QUrl &url, QVariantMap result) {
    result["url"] = url;
    results.append(result);
}

void DocumentAttachments::finishBatch() {
    const auto output = std::exchange(results, QVariantList{});
    const bool notify = !cancelled;
    reading = false;
    emit busyChanged();
    if (notify)
        emit finished(output);
}

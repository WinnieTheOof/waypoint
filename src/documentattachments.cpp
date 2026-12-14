#include "documentattachments.h"
#include "workspace.h"

#include <QFileInfo>
#include <QStandardPaths>
#include <QStringDecoder>
#include <utility>

namespace {
constexpr qsizetype maxTextBytes = 16004;
constexpr qint64 maxPdfBytes = 32 * 1024 * 1024;
}

DocumentAttachments::DocumentAttachments(const Workspace &workspace, QObject *parent)
    : QObject(parent), workspace(workspace) {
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
            addResult(url, workspace.documentExcerpt(url));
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

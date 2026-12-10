#include "backend.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <unistd.h>
#include <cstdio>

namespace {
void sendReply(const QString &answer, const QUrl &proposal = {}) {
    const QJsonObject reply{{"answer", answer}, {"open_url", proposal.toString()}};
    const auto bytes = QJsonDocument(reply).toJson(QJsonDocument::Compact);
    const quint32 size = bytes.size();
    if (std::fwrite(&size, sizeof(size), 1, stdout) == 1) {
        std::fwrite(bytes.constData(), 1, size, stdout);
        std::fflush(stdout);
    }
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    quint32 size = 0;
    if (std::fread(&size, sizeof(size), 1, stdin) != 1 || size == 0 || size > 200000)
        return 1;
    QByteArray bytes(size, Qt::Uninitialized);
    if (std::fread(bytes.data(), 1, size, stdin) != size)
        return 1;

    const auto request = QJsonDocument::fromJson(bytes).object();
    const auto question = request.value("question").toString().trimmed();
    if (question.isEmpty()) {
        sendReply(QStringLiteral("Enter a question for Codex."));
        return 0;
    }

    Backend backend;
    QSocketNotifier browserInput(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&browserInput, &QSocketNotifier::activated, &app, [&] {
        // This host handles one request. Input becoming readable again means
        // Chromium closed the port or sent an unexpected second request.
        browserInput.setEnabled(false);
        backend.stop();
        app.quit();
    });
    QObject::connect(&backend, &Backend::changed, &app, [&] {
        if (backend.busy() || backend.answer().isEmpty())
            return;
        sendReply(backend.answer(), backend.proposal());
        app.quit();
    }, Qt::QueuedConnection);
    backend.ask(question, QUrl(request.value("page").toString()), request.value("content").toString());
    return app.exec();
}

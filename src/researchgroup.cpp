#include "researchgroup.h"
#include "agentprovider.h"
#include "codexcatalog.h"

#include <QJsonArray>
#include <QJsonObject>

ResearchGroup::ResearchGroup(QObject *parent) : QObject(parent) {
    elapsedTimer.setInterval(1000);
    connect(&elapsedTimer, &QTimer::timeout, this, [this] {
        if (!busy()) {
            elapsedTimer.stop();
            elapsedSecs = 0;
            emit changed();
            return;
        }
        ++elapsedSecs;
        emit changed();
    });
    connect(&primary, &Backend::changed, this, &ResearchGroup::changed);
    connect(&independent, &Backend::changed, this, &ResearchGroup::changed);
    connect(&primary, &Backend::tokenUsage, this, &ResearchGroup::tokenUsage);
    connect(&independent, &Backend::tokenUsage, this, &ResearchGroup::tokenUsage);
    connect(&primary, &Backend::completed, this, [this] {
        primaryDone = true;
        finishIfReady();
    });
    connect(&independent, &Backend::completed, this, [this] {
        independentDone = true;
        finishIfReady();
    });
}

void ResearchGroup::start(const QString &question, const QString &previousTurns, const QString &instructions,
                          const QString &chatId, const QVariantMap &modelOptions) {
    if (busy() || question.trimmed().isEmpty())
        return;
    running = true;
    primaryDone = independentDone = false;
    elapsedSecs = 0;
    elapsedTimer.start();
    emit changed();
    const auto normalized = normalizeModelOptions(modelOptions);
    const QString provider = modelOptions.value(QStringLiteral("provider")).toString().trimmed();
    const auto buildRequest = [&](const QString &prompt) {
        QJsonObject request{
            {"question", prompt},
            {"previous_turns", previousTurns},
            {"user_instructions", instructions},
            {"usage_chat", chatId},
            {"research", true}
        };
        if (!provider.isEmpty())
            request["provider"] = provider;
        if (normalized.contains("model"))
            request["model"] = normalized.value("model").toString();
        if (normalized.contains("effort"))
            request["effort"] = normalized.value("effort").toString();
        return request;
    };
    primary.askWithContext(buildRequest(
        QStringLiteral("Find first-party evidence and original sources for this research task. "
                       "Report direct links and information unavailable to the public. "
                       "Run at most 2-3 focused searches and return concise findings promptly.\n\n") + question));
    independent.askWithContext(buildRequest(
        QStringLiteral("Check independent sources for this research task. Look for discrepancies, "
                       "coverage gaps and relevant alternatives. Give direct links. "
                       "Run at most 2-3 focused searches and return concise findings promptly.\n\n") + question));
}

QString ResearchGroup::activity() const {
    if (!busy())
        return {};
    const auto workerSummary = [](const Backend &worker, bool done) {
        if (done)
            return worker.succeeded() ? tr("Done") : tr("Failed");
        QString status = worker.activity().trimmed();
        while (status.endsWith(QChar(0x2026)) || status.endsWith(QLatin1Char('.')))
            status.chop(1);
        status = status.trimmed();
        return status.isEmpty() ? tr("Working") : status;
    };
    return tr("Primary: %1 · Independent: %2")
        .arg(workerSummary(primary, primaryDone), workerSummary(independent, independentDone));
}

void ResearchGroup::stop() {
    running = false;
    elapsedTimer.stop();
    elapsedSecs = 0;
    primary.stop();
    independent.stop();
    emit changed();
}

void ResearchGroup::finishIfReady() {
    emit changed();
    if (!running || !primaryDone || !independentDone)
        return;
    running = false;
    elapsedTimer.stop();
    elapsedSecs = 0;
    emit changed();
    if (!primary.succeeded() && !independent.succeeded()) {
        emit failed(tr("Both research workers failed. %1").arg(primary.answer()));
        return;
    }
    const auto report = [](const Backend &worker, const QString &name) {
        return QJsonObject{{"name", name}, {"text", worker.answer().left(6500)}, {"completed", worker.succeeded()}};
    };
    emit ready(QJsonArray{report(primary, QStringLiteral("Primary sources")),
                          report(independent, QStringLiteral("Independent sources"))});
}

#include "researchgroup.h"

#include <QJsonArray>

ResearchGroup::ResearchGroup(QObject *parent) : QObject(parent) {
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
                          const QString &chatId) {
    if (busy() || question.trimmed().isEmpty())
        return;
    running = true;
    primaryDone = independentDone = false;
    emit changed();
    primary.askWithContext({
        {"question", "Find first-party evidence and original sources for this research task. "
                     "Report direct links and information unavailable to the public.\n\n" + question},
        {"previous_turns", previousTurns},
        {"user_instructions", instructions},
        {"usage_chat", chatId},
        {"research", true}
    });
    independent.askWithContext({
        {"question", "Check independent sources for this research task. Look for discrepancies, "
                     "coverage gaps and relevant alternatives. Give direct links.\n\n" + question},
        {"previous_turns", previousTurns},
        {"user_instructions", instructions},
        {"usage_chat", chatId},
        {"research", true}
    });
}

void ResearchGroup::stop() {
    running = false;
    primary.stop();
    independent.stop();
    emit changed();
}

void ResearchGroup::finishIfReady() {
    emit changed();
    if (!running || !primaryDone || !independentDone)
        return;
    running = false;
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

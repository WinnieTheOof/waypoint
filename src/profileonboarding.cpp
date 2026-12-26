#include "profileonboarding.h"

#include "agentprovider.h"
#include "modelprefs.h"
#include "workspace.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

namespace {
constexpr const char *kStarterHeader = "Starter profile";
constexpr int kMaxMemoryChars = 4000;
}

ProfileOnboarding::ProfileOnboarding(Workspace &workspace, AgentProviderRegistry *providers,
                                     ModelPrefs *modelPrefs, bool privateMode, QObject *parent)
    : QObject(parent),
      m_workspace(workspace),
      m_providers(providers),
      m_modelPrefs(modelPrefs),
      m_privateMode(privateMode) {
    connect(&m_backend, &Backend::changed, this, &ProfileOnboarding::changed);
    connect(&m_backend, &Backend::completed, this, &ProfileOnboarding::handleDraftCompleted);
    connect(&m_backend, &Backend::tokenUsage, this, &ProfileOnboarding::tokenUsage);
    if (m_providers)
        connect(m_providers, &AgentProviderRegistry::changed, this, &ProfileOnboarding::changed);
}

QVariantList ProfileOnboarding::questions() const {
    return {
        QVariantMap{
            {QStringLiteral("id"), QStringLiteral("name")},
            {QStringLiteral("title"), tr("What would you like Waypoint to call you?")},
            {QStringLiteral("helper"), tr("Optional. Used so replies feel more personal.")},
            {QStringLiteral("placeholder"), tr("e.g., Alex, Sam, or leave blank to skip")},
            {QStringLiteral("label"), tr("Preferred name")},
        },
        QVariantMap{
            {QStringLiteral("id"), QStringLiteral("focus")},
            {QStringLiteral("title"), tr("What are you working on, and what would you like help with most often?")},
            {QStringLiteral("helper"), tr("Share a project, role, or the kinds of tasks you do most.")},
            {QStringLiteral("placeholder"), tr("e.g., Software engineering, research, comparing products, writing specs")},
            {QStringLiteral("label"), tr("Current focus")},
        },
        QVariantMap{
            {QStringLiteral("id"), QStringLiteral("style")},
            {QStringLiteral("title"), tr("How do you like answers presented?")},
            {QStringLiteral("helper"), tr("For example, brief bullets, detailed explanations, or links to sources.")},
            {QStringLiteral("placeholder"), tr("e.g., Brief bullets with source links, or step-by-step explanations")},
            {QStringLiteral("label"), tr("Answer style")},
        },
        QVariantMap{
            {QStringLiteral("id"), QStringLiteral("boundaries")},
            {QStringLiteral("title"), tr("Is there anything you’d like Waypoint to ask about before acting?")},
            {QStringLiteral("helper"), tr("Note any guardrails you prefer for browser tasks or research.")},
            {QStringLiteral("placeholder"), tr("e.g., Ask before opening new tabs, submitting forms, or changing files")},
            {QStringLiteral("label"), tr("Ask before acting")},
        },
    };
}

bool ProfileOnboarding::hasAnyAnswer() const {
    for (auto it = m_answers.constBegin(); it != m_answers.constEnd(); ++it) {
        if (!it.value().toString().trimmed().isEmpty())
            return true;
    }
    return false;
}

QString ProfileOnboarding::activeProviderId() const {
    if (m_providers && !m_providers->activeProvider().isEmpty())
        return m_providers->activeProvider();
    return AgentProvider::defaultProviderId();
}

QString ProfileOnboarding::activeProviderName() const {
    return AgentProvider::displayName(activeProviderId());
}

QString ProfileOnboarding::mergedPreview() const {
    return mergeProfileNotes(m_existingNotes, m_draftItems);
}

bool ProfileOnboarding::hasIncludedItems() const {
    for (const QVariant &entry : m_draftItems) {
        const QVariantMap item = entry.toMap();
        if (item.value(QStringLiteral("included"), true).toBool()
            && !item.value(QStringLiteral("value")).toString().trimmed().isEmpty()) {
            return true;
        }
    }
    return false;
}

void ProfileOnboarding::resetSession(const QString &nextPhase) {
    if (m_backend.busy())
        m_backend.stop();
    m_phase = nextPhase;
    m_currentStep = 0;
    m_answers.clear();
    m_existingNotes = m_privateMode ? QString() : m_workspace.memory(QString()).trimmed();
    const auto parts = splitExistingNotes(m_existingNotes);
    m_preservedExistingNotes = parts.first;
    m_previousStarterProfile = parts.second;
    m_draftedWithProvider.clear();
    m_summary.clear();
    m_draftItems.clear();
    m_errorMessage.clear();
    m_nextItemId = 1;
    emit changed();
}

bool ProfileOnboarding::beginOffer() {
    if (m_privateMode)
        return false;
    resetSession(QStringLiteral("offer"));
    return true;
}

bool ProfileOnboarding::beginInterview() {
    if (m_privateMode)
        return false;
    resetSession(QStringLiteral("questions"));
    return true;
}

void ProfileOnboarding::setAnswer(const QString &questionId, const QString &text) {
    if (m_privateMode || questionId.isEmpty())
        return;
    const QString bounded = text.left(600);
    if (m_answers.value(questionId).toString() == bounded)
        return;
    if (bounded.trimmed().isEmpty())
        m_answers.remove(questionId);
    else
        m_answers.insert(questionId, bounded);
    m_errorMessage.clear();
    emit changed();
}

QString ProfileOnboarding::answerFor(const QString &questionId) const {
    return m_answers.value(questionId).toString();
}

void ProfileOnboarding::nextStep() {
    if (m_privateMode || m_phase != QStringLiteral("questions"))
        return;
    const int count = questions().size();
    if (m_currentStep + 1 < count) {
        ++m_currentStep;
        m_errorMessage.clear();
        emit changed();
        return;
    }
    if (hasAnyAnswer()) {
        m_phase = QStringLiteral("disclosure");
        m_errorMessage.clear();
        emit changed();
    } else {
        m_errorMessage = tr("Answer at least one question, or cancel to keep your memory unchanged.");
        emit changed();
    }
}

void ProfileOnboarding::skipCurrentStep() {
    if (m_privateMode || m_phase != QStringLiteral("questions"))
        return;
    const QVariantList list = questions();
    if (m_currentStep >= 0 && m_currentStep < list.size()) {
        const QString id = list.at(m_currentStep).toMap().value(QStringLiteral("id")).toString();
        m_answers.remove(id);
    }
    if (m_currentStep + 1 < list.size()) {
        ++m_currentStep;
        m_errorMessage.clear();
        emit changed();
        return;
    }
    if (hasAnyAnswer()) {
        m_phase = QStringLiteral("disclosure");
        m_errorMessage.clear();
        emit changed();
    } else {
        cancel();
    }
}

void ProfileOnboarding::previousStep() {
    if (m_privateMode)
        return;
    m_errorMessage.clear();
    if (m_phase == QStringLiteral("preview") || m_phase == QStringLiteral("disclosure")) {
        m_phase = QStringLiteral("questions");
        emit changed();
        return;
    }
    if (m_phase == QStringLiteral("questions") && m_currentStep > 0) {
        --m_currentStep;
        emit changed();
    }
}

void ProfileOnboarding::finishEarly() {
    if (m_privateMode || m_phase != QStringLiteral("questions"))
        return;
    if (!hasAnyAnswer()) {
        m_errorMessage = tr("Answer at least one question before drafting your starter profile.");
        emit changed();
        return;
    }
    m_phase = QStringLiteral("disclosure");
    m_errorMessage.clear();
    emit changed();
}

QVariantList ProfileOnboarding::buildFallbackUserItems() const {
    QVariantList items;
    int id = 1;
    for (const QVariant &entry : questions()) {
        const QVariantMap q = entry.toMap();
        const QString qid = q.value(QStringLiteral("id")).toString();
        const QString val = m_answers.value(qid).toString().simplified();
        if (val.isEmpty())
            continue;
        items.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("item-%1").arg(id++)},
            {QStringLiteral("label"), q.value(QStringLiteral("label")).toString()},
            {QStringLiteral("value"), val},
            {QStringLiteral("source"), QStringLiteral("user")},
            {QStringLiteral("included"), true},
        });
    }
    return items;
}

bool ProfileOnboarding::requestDraft() {
    if (m_privateMode || !hasAnyAnswer() || m_backend.busy())
        return false;

    QJsonArray answerList;
    for (const QVariant &entry : questions()) {
        const QVariantMap q = entry.toMap();
        const QString qid = q.value(QStringLiteral("id")).toString();
        const QString val = m_answers.value(qid).toString().trimmed();
        if (val.isEmpty())
            continue;
        answerList.append(QJsonObject{
            {QStringLiteral("id"), qid},
            {QStringLiteral("label"), q.value(QStringLiteral("label")).toString()},
            {QStringLiteral("answer"), val},
        });
    }
    if (answerList.isEmpty())
        return false;

    const QString providerId = activeProviderId();
    QJsonObject request{
        {QStringLiteral("question"), QStringLiteral("Draft starter profile from onboarding answers")},
        {QStringLiteral("browser_role"), QStringLiteral("onboarding")},
        {QStringLiteral("onboarding_answers"), answerList},
        {QStringLiteral("provider"), providerId},
        {QStringLiteral("usage_category"), QStringLiteral("chat")},
    };
    if (!m_existingNotes.isEmpty())
        request.insert(QStringLiteral("existing_profile"), m_existingNotes);

    if (m_modelPrefs) {
        const QVariantMap opts = m_modelPrefs->effectiveOptionsForProvider(QString(), providerId);
        if (!opts.value(QStringLiteral("model")).toString().isEmpty())
            request.insert(QStringLiteral("model"), opts.value(QStringLiteral("model")).toString());
        if (!opts.value(QStringLiteral("effort")).toString().isEmpty())
            request.insert(QStringLiteral("effort"), opts.value(QStringLiteral("effort")).toString());
    }

    m_errorMessage.clear();
    m_phase = QStringLiteral("drafting");
    emit changed();
    m_backend.askWithContext(request);
    return true;
}

void ProfileOnboarding::buildLocalPreview() {
    if (m_privateMode || !hasAnyAnswer())
        return;
    m_draftItems = buildFallbackUserItems();
    m_nextItemId = m_draftItems.size() + 1;
    m_draftedWithProvider.clear();
    m_summary = tr("Drafted directly from your answers.");
    m_errorMessage.clear();
    m_phase = QStringLiteral("preview");
    emit changed();
}

void ProfileOnboarding::handleDraftCompleted() {
    if (m_phase != QStringLiteral("drafting"))
        return;

    if (!m_backend.succeeded()) {
        m_errorMessage = m_backend.answer().isEmpty()
            ? tr("Could not draft your starter profile. Try again or review your answers directly.")
            : m_backend.answer();
        m_phase = QStringLiteral("disclosure");
        emit changed();
        return;
    }

    const QVariantMap draft = m_backend.onboardingDraft();
    QVariantList items;
    int id = 1;
    for (const QVariant &entry : draft.value(QStringLiteral("facts")).toList()) {
        const QVariantMap row = entry.toMap();
        const QString value = row.value(QStringLiteral("value")).toString().simplified();
        if (value.isEmpty())
            continue;
        items.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("item-%1").arg(id++)},
            {QStringLiteral("label"), row.value(QStringLiteral("label")).toString().simplified()},
            {QStringLiteral("value"), value},
            {QStringLiteral("source"), QStringLiteral("user")},
            {QStringLiteral("included"), true},
        });
    }
    if (items.isEmpty()) {
        items = buildFallbackUserItems();
        id = items.size() + 1;
    }
    for (const QVariant &entry : draft.value(QStringLiteral("suggestions")).toList()) {
        const QVariantMap row = entry.toMap();
        const QString value = row.value(QStringLiteral("value")).toString().simplified();
        if (value.isEmpty())
            continue;
        items.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("item-%1").arg(id++)},
            {QStringLiteral("label"), row.value(QStringLiteral("label")).toString().simplified()},
            {QStringLiteral("value"), value},
            {QStringLiteral("source"), QStringLiteral("suggestion")},
            {QStringLiteral("included"), true},
        });
    }

    m_draftItems = items;
    m_nextItemId = id;
    m_draftedWithProvider = AgentProvider::displayName(m_backend.provider());
    m_summary = draft.value(QStringLiteral("answer")).toString().trimmed();
    m_errorMessage.clear();
    m_phase = QStringLiteral("preview");
    emit changed();
}

void ProfileOnboarding::updateItemValue(const QString &id, const QString &value) {
    if (m_privateMode)
        return;
    for (qsizetype i = 0; i < m_draftItems.size(); ++i) {
        QVariantMap item = m_draftItems.at(i).toMap();
        if (item.value(QStringLiteral("id")).toString() == id) {
            const QString bounded = value.left(400);
            if (item.value(QStringLiteral("value")).toString() == bounded)
                return;
            item[QStringLiteral("value")] = bounded;
            m_draftItems[i] = item;
            emit changed();
            return;
        }
    }
}

void ProfileOnboarding::setItemIncluded(const QString &id, bool included) {
    if (m_privateMode)
        return;
    for (qsizetype i = 0; i < m_draftItems.size(); ++i) {
        QVariantMap item = m_draftItems.at(i).toMap();
        if (item.value(QStringLiteral("id")).toString() == id) {
            if (item.value(QStringLiteral("included"), true).toBool() == included)
                return;
            item[QStringLiteral("included")] = included;
            m_draftItems[i] = item;
            emit changed();
            return;
        }
    }
}

void ProfileOnboarding::removeItem(const QString &id) {
    if (m_privateMode)
        return;
    for (qsizetype i = 0; i < m_draftItems.size(); ++i) {
        if (m_draftItems.at(i).toMap().value(QStringLiteral("id")).toString() == id) {
            m_draftItems.removeAt(i);
            emit changed();
            return;
        }
    }
}

bool ProfileOnboarding::confirmSave() {
    if (m_privateMode || !hasIncludedItems())
        return false;
    const QString starterBlock = formatStarterProfileBlock(m_draftItems);
    if (starterBlock.isEmpty())
        return false;
    const auto existingParts = splitExistingNotes(m_existingNotes);
    const QString unrelated = existingParts.first;
    const qsizetype requiredSize = unrelated.isEmpty()
        ? starterBlock.size()
        : unrelated.size() + 2 + starterBlock.size();
    if (requiredSize > kMaxMemoryChars) {
        m_errorMessage = tr("Existing profile notes are too long to fit the starter profile under the 4,000-character limit. Shorten your notes in Memory or remove some items first.");
        emit changed();
        return false;
    }
    const QString merged = mergeProfileNotes(m_existingNotes, m_draftItems);
    if (merged.trimmed().isEmpty())
        return false;
    if (!m_workspace.saveMemory(QString(), merged)) {
        m_errorMessage = tr("Could not save profile memory.");
        emit changed();
        return false;
    }
    m_phase = QStringLiteral("idle");
    m_answers.clear();
    m_draftItems.clear();
    m_summary.clear();
    m_errorMessage.clear();
    m_existingNotes = merged;
    const auto parts = splitExistingNotes(m_existingNotes);
    m_preservedExistingNotes = parts.first;
    m_previousStarterProfile = parts.second;
    emit changed();
    emit saved(merged);
    return true;
}

void ProfileOnboarding::cancel() {
    if (m_backend.busy())
        m_backend.stop();
    const bool wasActive = m_phase != QStringLiteral("idle");
    m_phase = QStringLiteral("idle");
    m_currentStep = 0;
    m_answers.clear();
    m_draftItems.clear();
    m_draftedWithProvider.clear();
    m_summary.clear();
    m_errorMessage.clear();
    emit changed();
    if (wasActive)
        emit dismissed();
}

QString ProfileOnboarding::formatStarterProfileBlock(const QVariantList &items) {
    QStringList lines;
    for (const QVariant &entry : items) {
        const QVariantMap item = entry.toMap();
        if (!item.value(QStringLiteral("included"), true).toBool())
            continue;
        const QString value = item.value(QStringLiteral("value")).toString().simplified();
        if (value.isEmpty())
            continue;
        const QString label = item.value(QStringLiteral("label")).toString().simplified();
        if (label.isEmpty())
            lines.append(QStringLiteral("- %1").arg(value));
        else
            lines.append(QStringLiteral("- %1: %2").arg(label, value));
    }
    if (lines.isEmpty())
        return {};
    lines.prepend(QString::fromLatin1(kStarterHeader));
    lines.append(QStringLiteral("End starter profile"));
    return lines.join(QLatin1Char('\n'));
}

QPair<QString, QString> ProfileOnboarding::splitExistingNotes(const QString &existingText) {
    const QString trimmed = existingText.trimmed();
    if (trimmed.isEmpty())
        return {{}, {}};

    const QStringList lines = trimmed.split(QLatin1Char('\n'));
    qsizetype headerIndex = -1;
    qsizetype footerIndex = -1;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (lines.at(i).trimmed().compare(QLatin1String(kStarterHeader), Qt::CaseInsensitive) != 0)
            continue;
        for (qsizetype j = i + 1; j < lines.size(); ++j) {
            if (lines.at(j).trimmed().compare(QStringLiteral("End starter profile"), Qt::CaseInsensitive) == 0) {
                headerIndex = i;
                footerIndex = j;
                break;
            }
        }
        if (headerIndex >= 0)
            break;
    }
    if (headerIndex < 0)
        return {trimmed, {}};

    const qsizetype endIndex = footerIndex + 1;

    const QString previousBlock = lines.mid(headerIndex, endIndex - headerIndex).join(QLatin1Char('\n')).trimmed();
    QStringList unrelatedParts;
    const QString before = lines.mid(0, headerIndex).join(QLatin1Char('\n')).trimmed();
    if (!before.isEmpty())
        unrelatedParts.append(before);
    const QString after = lines.mid(endIndex).join(QLatin1Char('\n')).trimmed();
    if (!after.isEmpty())
        unrelatedParts.append(after);

    return {unrelatedParts.join(QStringLiteral("\n\n")), previousBlock};
}

QString ProfileOnboarding::mergeProfileNotes(const QString &existingText, const QVariantList &items) {
    const auto parts = splitExistingNotes(existingText);
    const QString unrelated = parts.first;
    const QString starterBlock = formatStarterProfileBlock(items);
    if (starterBlock.isEmpty())
        return unrelated.left(kMaxMemoryChars);
    if (unrelated.isEmpty())
        return starterBlock.left(kMaxMemoryChars);
    const QString combined = unrelated + QStringLiteral("\n\n") + starterBlock;
    if (combined.size() <= kMaxMemoryChars)
        return combined;
    // Always preserve unrelated notes verbatim when approaching the 4000-char limit.
    const int remaining = kMaxMemoryChars - unrelated.size() - 2;
    if (remaining <= 0)
        return unrelated.left(kMaxMemoryChars);
    return unrelated + QStringLiteral("\n\n") + starterBlock.left(remaining).trimmed();
}

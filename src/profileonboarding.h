#pragma once

#include "backend.h"

#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class AgentProviderRegistry;
class ModelPrefs;
class Workspace;

class ProfileOnboarding : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)
    Q_PROPERTY(QVariantList questions READ questions CONSTANT)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(int currentStep READ currentStep NOTIFY changed)
    Q_PROPERTY(QVariantMap answers READ answers NOTIFY changed)
    Q_PROPERTY(bool hasAnyAnswer READ hasAnyAnswer NOTIFY changed)
    Q_PROPERTY(bool isRerun READ isRerun NOTIFY changed)
    Q_PROPERTY(QString existingNotes READ existingNotes NOTIFY changed)
    Q_PROPERTY(QString preservedExistingNotes READ preservedExistingNotes NOTIFY changed)
    Q_PROPERTY(QString previousStarterProfile READ previousStarterProfile NOTIFY changed)
    Q_PROPERTY(QString activeProviderId READ activeProviderId NOTIFY changed)
    Q_PROPERTY(QString activeProviderName READ activeProviderName NOTIFY changed)
    Q_PROPERTY(QString draftedWithProvider READ draftedWithProvider NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList draftItems READ draftItems NOTIFY changed)
    Q_PROPERTY(QString mergedPreview READ mergedPreview NOTIFY changed)
    Q_PROPERTY(bool hasIncludedItems READ hasIncludedItems NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(int elapsedSeconds READ elapsedSeconds NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)

public:
    explicit ProfileOnboarding(Workspace &workspace, AgentProviderRegistry *providers = nullptr,
                               ModelPrefs *modelPrefs = nullptr, bool privateMode = false,
                               QObject *parent = nullptr);

    bool available() const { return !m_privateMode; }
    bool privateMode() const { return m_privateMode; }
    QVariantList questions() const;
    QString phase() const { return m_phase; }
    int currentStep() const { return m_currentStep; }
    QVariantMap answers() const { return m_answers; }
    bool hasAnyAnswer() const;
    bool isRerun() const { return !m_existingNotes.trimmed().isEmpty(); }
    QString existingNotes() const { return m_existingNotes; }
    QString preservedExistingNotes() const { return m_preservedExistingNotes; }
    QString previousStarterProfile() const { return m_previousStarterProfile; }
    QString activeProviderId() const;
    QString activeProviderName() const;
    QString draftedWithProvider() const { return m_draftedWithProvider; }
    QString summary() const { return m_summary; }
    QVariantList draftItems() const { return m_draftItems; }
    QString mergedPreview() const;
    bool hasIncludedItems() const;
    bool busy() const { return m_backend.busy(); }
    QString activity() const { return m_backend.activity(); }
    int elapsedSeconds() const { return m_backend.elapsedSeconds(); }
    QString errorMessage() const { return m_errorMessage; }

    Q_INVOKABLE bool beginOffer();
    Q_INVOKABLE bool beginInterview();
    Q_INVOKABLE void setAnswer(const QString &questionId, const QString &text);
    Q_INVOKABLE QString answerFor(const QString &questionId) const;
    Q_INVOKABLE void nextStep();
    Q_INVOKABLE void skipCurrentStep();
    Q_INVOKABLE void previousStep();
    Q_INVOKABLE void finishEarly();
    Q_INVOKABLE bool requestDraft();
    Q_INVOKABLE void buildLocalPreview();
    Q_INVOKABLE void updateItemValue(const QString &id, const QString &value);
    Q_INVOKABLE void setItemIncluded(const QString &id, bool included);
    Q_INVOKABLE void removeItem(const QString &id);
    Q_INVOKABLE bool confirmSave();
    Q_INVOKABLE void cancel();

    static QString formatStarterProfileBlock(const QVariantList &items);
    static QPair<QString, QString> splitExistingNotes(const QString &existingText);
    static QString mergeProfileNotes(const QString &existingText, const QVariantList &items);

signals:
    void changed();
    void saved(const QString &profileText);
    void dismissed();
    void tokenUsage(const QString &category, const QString &chatId, const QVariantMap &usage);

private:
    void resetSession(const QString &nextPhase);
    QVariantList buildFallbackUserItems() const;
    void handleDraftCompleted();

    Workspace &m_workspace;
    QPointer<AgentProviderRegistry> m_providers;
    QPointer<ModelPrefs> m_modelPrefs;
    bool m_privateMode = false;
    Backend m_backend;

    QString m_phase = QStringLiteral("idle");
    int m_currentStep = 0;
    QVariantMap m_answers;
    QString m_existingNotes;
    QString m_preservedExistingNotes;
    QString m_previousStarterProfile;
    QString m_draftedWithProvider;
    QString m_summary;
    QVariantList m_draftItems;
    QString m_errorMessage;
    int m_nextItemId = 1;
};

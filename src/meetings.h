#pragma once

#include "backend.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QProcess>
#include <QSettings>
#include <QTimer>
#include <QUrl>

#ifdef Q_OS_MACOS
#include "mac/microphone.h"
#endif

class AgentProviderRegistry;
class ModelPrefs;
class Workspace;

class Meetings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY changed)
    Q_PROPERTY(QStringList transcriptMatches READ transcriptMatches NOTIFY transcriptSearchChanged)
    Q_PROPERTY(bool searchingTranscripts READ searchingTranscripts NOTIFY transcriptSearchChanged)
    Q_PROPERTY(bool autoTranscribe READ autoTranscribe WRITE setAutoTranscribe NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString modelPath READ modelPath WRITE setModelPath NOTIFY changed)
    Q_PROPERTY(QString activeId READ activeId NOTIFY changed)
    Q_PROPERTY(bool captureActive READ captureActive NOTIFY changed)
    Q_PROPERTY(int elapsed READ elapsed NOTIFY elapsedChanged)

public:
    Meetings(Workspace &workspace, const QString &directory, bool enabled, QObject *parent = nullptr);
    void setProviderRegistry(AgentProviderRegistry *registry) { m_providers = registry; }
    void setModelPrefs(ModelPrefs *prefs) { m_modelPrefs = prefs; }
    QVariantList entries() const { return records; }
    QVariantList devices() const { return audioDevices; }
    QString state() const { return phase; }
    QString notice() const { return message; }
    QString modelPath() const;
    void setModelPath(const QString &path);
    bool autoTranscribe() const;
    void setAutoTranscribe(bool value);
    QVariantList tasks() const { return followUps; }
    Q_INVOKABLE bool addTask(const QString &text);
    Q_INVOKABLE void setTaskDone(const QString &id, bool done);
    Q_INVOKABLE void removeTask(const QString &id);
    QString activeId() const { return selected; }
    bool captureActive() const;
    int elapsed() const;

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void start(const QString &title, const QString &microphone, const QString &monitor);
    Q_INVOKABLE void startDictation(const QString &microphone);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void finishRecording();
    Q_INVOKABLE void discardRecording();
    Q_INVOKABLE void importAudio(const QUrl &file, const QString &title);
    Q_INVOKABLE void importPath(const QString &path, const QString &title);
    Q_INVOKABLE void recover(const QString &id);
    Q_INVOKABLE void transcribe(const QString &id, const QString &language, const QString &terms);
    Q_INVOKABLE QString transcript(const QString &id) const;
    Q_INVOKABLE void searchTranscripts(const QString &query);
    QStringList transcriptMatches() const { return matchedIds; }
    bool searchingTranscripts() const { return searchDelay.isActive() || search.isRunning(); }
    Q_INVOKABLE void play(const QString &id) const;
    Q_INVOKABLE void summarize(const QString &id);
    Q_INVOKABLE void cancelWork();
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void reset();

signals:
    void changed();
    void transcriptSearchChanged();
    void elapsedChanged();
    void dictated(const QString &words);
    void firstTranscript(const QString &id, const QString &title, const QString &text);
    void taskAdded(const QString &id, const QString &text);

private:
#ifdef Q_OS_MACOS
    MacMicrophone::RecorderPtr microphoneRecorder;
#endif
    Workspace &workspace;
    AgentProviderRegistry *m_providers = nullptr;
    ModelPrefs *m_modelPrefs = nullptr;
    QString root;
    QSettings settings;
    QProcess process;
    QProcess enumerate;
    Backend summaryBackend;
    QTimer clock;
    QTimer stopTimeout;
    QElapsedTimer segmentClock;
    QVariantList records;
    QVariantList followUps;
    QTimer searchDelay;
    QFutureWatcher<QStringList> search;
    QString searchQuery;
    QStringList matchedIds;
    void refreshSearch();
    void scanTranscripts();
    void saveTranscriptDetails(const QString &text);
    QVariantList audioDevices;
    QString selected;
    QString phase = "idle";
    QString message;
    QStringList captureSources;
    QStringList parts;
    QString partFile;
    QString dictationId;
    QString pendingStop;
    int elapsedSeconds = 0;
    bool enabled;
    bool cancelled = false;
    bool mergingSummary = false;
    QStringList summaryParts;
    QJsonArray summaryNotes;

    qsizetype indexOf(const QString &id) const;
    QString directoryFor(const QString &id) const;
    bool createRecord(const QString &title);
    void updateRecord(const QString &key, const QVariant &value);
    void saveRecords();
    void setPhase(const QString &next, const QString &status);
    void startPart();
    void stopPart(const QString &next);
    void combineParts();
    void finishSavedAudio();
    void mediaFinished(int code, QProcess::ExitStatus exit);
    void startMedia(const QString &program, const QStringList &arguments);
    void continueSummary();
    QJsonObject buildSummaryRequest(const QString &question, const QString &content, const QJsonArray &sources = {}) const;
};

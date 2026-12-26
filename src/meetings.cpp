#include "meetings.h"

#include "agentprovider.h"
#include "modelprefs.h"
#include "workspace.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QPromise>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUuid>
#include <utility>
#include <algorithm>

namespace {
bool writeFile(const QString &path, const QByteArray &contents) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
}

QString privateSpeechPath(const QString &name) {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("speech/" + name);
}

bool hasAudio(const QString &path) {
#ifdef Q_OS_MACOS
    return QFileInfo::exists(path) && MacMicrophone::hasSamples(path);
#else
    // All Waypoint recordings are PCM wave files. A header alone is not a recording.
    return QFileInfo(path).size() > 128;
#endif
}

QString readTranscript(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink())
        return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(2000000)) : QString();
}
}

Meetings::Meetings(Workspace &store, const QString &directory, bool active, QObject *parent)
    : QObject(parent), workspace(store), root(directory),
      settings(QDir(directory).filePath("meetings.ini"), QSettings::IniFormat), enabled(active) {
    searchDelay.setSingleShot(true);
    searchDelay.setInterval(200);
    connect(&searchDelay, &QTimer::timeout, this, &Meetings::scanTranscripts);
    connect(&search, &QFutureWatcher<QStringList>::finished, this, [this] {
        if (search.isCanceled())
            return;
        matchedIds = search.result();
        emit transcriptSearchChanged();
    });
    clock.setInterval(1000);
    stopTimeout.setSingleShot(true);
    stopTimeout.setInterval(4500);
    connect(&clock, &QTimer::timeout, this, &Meetings::elapsedChanged);
#ifdef Q_OS_MACOS
    connect(&clock, &QTimer::timeout, this, [this] {
        if (phase == "recording" && microphoneRecorder && !MacMicrophone::isRecording(*microphoneRecorder))
            finishRecording();
    });
#endif
    connect(&stopTimeout, &QTimer::timeout, &process, &QProcess::terminate);
    connect(&process, &QProcess::finished, this, &Meetings::mediaFinished);
    connect(&process, &QProcess::started, this, [this] {
        if (phase == "starting") {
            segmentClock.start();
            clock.start();
            setPhase("recording", tr("Recording audio locally."));
        } else if (phase == "stopping") {
            process.write("q\n");
        }
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            stopTimeout.stop();
            clock.stop();
            if (captureActive() && !parts.isEmpty()) {
                setPhase("paused", tr("Could not resume FFmpeg. Save the recorded sections or try again."));
                return;
            }
            if (phase != "transcribing")
                updateRecord("state", "interrupted");
            dictationId.clear();
            setPhase("idle", tr("Could not start %1. Check that it is installed.").arg(process.program()));
        }
    });
    connect(&enumerate, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (status != QProcess::NormalExit || code != 0) {
            message = tr("Could not list audio devices. Check the PipeWire or PulseAudio session.");
            emit changed();
            return;
        }
        audioDevices.clear();
        const auto sources = QJsonDocument::fromJson(enumerate.readAllStandardOutput()).array();
        for (const auto &source : sources) {
            const auto row = source.toObject();
            const auto name = row.value("name").toString();
            if (!name.isEmpty())
                audioDevices.append(QVariantMap{
                    {"name", name}, {"description", row.value("description").toString(name)},
                    {"monitor", name.endsWith(".monitor") || row.value("monitor_of_sink").isString()}
                });
        }
        emit changed();
    });
    connect(&enumerate, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            message = tr("Could not start pactl to list audio devices.");
            emit changed();
        }
    });

    connect(&summaryBackend, &Backend::completed, this, [this] {
        if (phase != "summarizing")
            return;
        if (!summaryBackend.succeeded()) {
            setPhase("idle", summaryBackend.answer());
            return;
        }
        if (!mergingSummary && (!summaryParts.isEmpty() || !summaryNotes.isEmpty())) {
            summaryNotes.append(summaryBackend.answer().left(1000));
            continueSummary();
            return;
        }
        const auto answer = summaryBackend.answer();
        updateRecord("summary", answer);
        workspace.saveMeetingReport(selected, records[indexOf(selected)].toMap().value("title").toString(), answer);
        setPhase("idle", tr("Meeting notes saved to Reports."));
    });

    if (enabled) {
        connect(&summaryBackend, &Backend::tokenUsage, this, [this](const QString &, const QString &, const QVariantMap &usage) {
            workspace.recordTokenUsage("meeting", {}, usage);
        });
        records = settings.value("records").toList();
        followUps = settings.value("tasks").toList();
        bool repaired = false;
        for (auto &entry : records) {
            auto record = entry.toMap();
            if (record.value("state") == "capturing") {
                record["state"] = hasAudio(QDir(directoryFor(record.value("id").toString())).filePath("audio.wav"))
                    ? "saved" : "interrupted";
                entry = record;
                repaired = true;
            }
        }
        if (repaired)
            saveRecords();
    }
}

QString Meetings::modelPath() const {
    const auto bundled = privateSpeechPath("model.bin");
    return settings.value("model", QFileInfo::exists(bundled) ? bundled : QString()).toString();
}

void Meetings::setModelPath(const QString &path) {
    if (!enabled)
        return;
    settings.setValue("model", path.trimmed());
    emit changed();
}

bool Meetings::autoTranscribe() const {
    return enabled && settings.value("autoTranscribe", true).toBool();
}

void Meetings::setAutoTranscribe(bool value) {
    if (!enabled || value == autoTranscribe())
        return;
    settings.setValue("autoTranscribe", value);
    settings.sync();
    emit changed();
}

static QVariantMap makeTask(const QString &text, const QString &meetingId = {}) {
    return {{"id", QUuid::createUuid().toString(QUuid::Id128)}, {"text", text},
            {"meetingId", meetingId}, {"done", false}};
}

bool Meetings::addTask(const QString &text) {
    const auto title = text.simplified();
    if (!enabled || title.isEmpty() || title.size() > 240)
        return false;
    const auto task = makeTask(title);
    followUps.prepend(task);
    saveRecords();
    if (settings.status() == QSettings::NoError)
        emit taskAdded(task.value("id").toString(), title);
    return true;
}

void Meetings::setTaskDone(const QString &id, bool done) {
    if (!enabled || id.isEmpty())
        return;
    for (auto &entry : followUps) {
        auto task = entry.toMap();
        if (task.value("id") != id)
            continue;
        task["done"] = done;
        entry = task;
        saveRecords();
        return;
    }
}

void Meetings::removeTask(const QString &id) {
    if (enabled && !id.isEmpty() && followUps.removeIf([&](const QVariant &v) {
            return v.toMap().value("id") == id;
        }))
        saveRecords();
}

// Short extractive notes stay on the device. Quote explicit commitments rather
// than guessing an owner or date, and keep ordinary discussion out of the queue.
void Meetings::saveTranscriptDetails(const QString &text) {
    const auto index = indexOf(selected);
    if (index < 0)
        return;
    auto row = records[index].toMap();
    const bool first = row.value("state") != "transcribed";
    row["state"] = "transcribed";
    if (selected == dictationId)
        row["dictation"] = true;
    if (!row.value("dictation").toBool()) {
        static const QRegularExpression boundaries(R"((?<=[.!?])\s+|[\r\n]+)");
        static const QRegularExpression action(
            R"(\b(action items?|to[- ]do|follow[- ]up|owns the|responsible for|please (send|share|review|check|book|update)|(?:i|we)['’]ll|[\p{L}]+ (?:will|must|need to|needs to|agreed to) (?!not\b|be\b)|tehtävä|toimenpide|minä hoidan|lähetän|sovittiin että|jag ska|vi ska|att göra)\b)",
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        static const QRegularExpression important(
            R"(\b(decision|decided|agreed|approved|deadline|due|blocked|next steps?|launch|sovittiin|päätös|päätettiin|määräaika|beslut|beslutade|överens)\b)",
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        static const QRegularExpression filler(
            R"(^(?:thanks?(?: you)?(?: everyone)?|can you hear me|good morning|hello everyone|kiitos|tack)[.!]*$)",
            QRegularExpression::CaseInsensitiveOption);
        QStringList decisions, context, actions;
        const QStringList labels{tr("Microphone: "), tr("Desktop audio: "), tr("Mixed audio: ")};
        for (const auto &part : text.split(boundaries, Qt::SkipEmptyParts)) {
            auto line = part.simplified();
            for (const auto &label : labels)
                if (line.startsWith(label))
                    line.remove(0, label.size());
            if (line.size() < 8 || line.startsWith('[') || line.endsWith('?') || filler.match(line).hasMatch())
                continue;
            const bool actionable = line.size() <= 240 && action.match(line).hasMatch();
            auto &list = actionable ? actions : important.match(line).hasMatch() ? decisions : context;
            if (list.size() < (actionable ? 8 : 3)) {
                if (!actionable && line.size() > 180)
                    line = line.left(177).trimmed() + "…";
                if (!list.contains(line, Qt::CaseInsensitive))
                    list.append(line);
            }
            if (actions.size() == 8 && decisions.size() == 3)
                break;
        }
        const auto points = decisions + context;
        row["keyPoints"] = (points.isEmpty() ? actions : points).mid(0, 3);
        // Keep completion and dismissal choices on a repeat transcription.
        const auto previous = row.value("suggestions").toStringList();
        followUps.removeIf([&](const QVariant &v) {
            const auto task = v.toMap();
            return task.value("meetingId") == selected && !actions.contains(task.value("text").toString());
        });
        for (auto it = actions.crbegin(); it != actions.crend(); ++it)
            if (!previous.contains(*it))
                followUps.prepend(makeTask(*it, selected));
        row["suggestions"] = actions;
    }
    records[index] = row;
    saveRecords();
    if (!searchQuery.isEmpty())
        refreshSearch();
    if (first && !row.value("dictation").toBool() && settings.status() == QSettings::NoError)
        emit firstTranscript(row.value("id").toString(), row.value("title").toString(), text);
}

bool Meetings::captureActive() const {
    return phase == "starting" || phase == "recording" || phase == "paused" ||
        phase == "stopping" || phase == "saving";
}

int Meetings::elapsed() const {
    return elapsedSeconds + (phase == "recording" && segmentClock.isValid() ? int(segmentClock.elapsed() / 1000) : 0);
}

qsizetype Meetings::indexOf(const QString &id) const {
    for (qsizetype index = 0; index < records.size(); ++index)
        if (!id.isEmpty() && records[index].toMap().value("id") == id)
            return index;
    return -1;
}

QString Meetings::directoryFor(const QString &id) const {
    return QDir(root).filePath(id);
}

void Meetings::setPhase(const QString &next, const QString &status) {
    phase = next;
    message = status;
    emit changed();
    emit elapsedChanged();
}

bool Meetings::createRecord(const QString &title) {
    if (!enabled || phase != "idle" || process.state() != QProcess::NotRunning || summaryBackend.busy())
        return false;
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    if (!QDir().mkpath(directoryFor(id))) {
        setPhase("idle", tr("Could not create the meeting directory."));
        return false;
    }
    selected = id;
    elapsedSeconds = 0;
    parts.clear();
    records.prepend(QVariantMap{
        {"id", id}, {"title", title.trimmed().isEmpty() ? tr("Meeting") : title.simplified().left(160)},
        {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"state", "capturing"}
    });
    saveRecords();
    return true;
}

void Meetings::updateRecord(const QString &key, const QVariant &value) {
    const auto index = indexOf(selected);
    if (index < 0)
        return;
    auto record = records[index].toMap();
    record.insert(key, value);
    records[index] = record;
    saveRecords();
}

void Meetings::saveRecords() {
    settings.setValue("records", records);
    settings.setValue("tasks", followUps);
    settings.sync();
    emit changed();
}

void Meetings::refreshDevices() {
    if (!enabled || enumerate.state() != QProcess::NotRunning)
        return;
#ifdef Q_OS_MACOS
    audioDevices = {QVariantMap{{"name", "default"}, {"description", tr("Default microphone")}, {"monitor", false}}};
    emit changed();
#else
    enumerate.start("pactl", {"-f", "json", "list", "sources"});
#endif
}

void Meetings::start(const QString &title, const QString &microphone, const QString &monitor) {
    if (!enabled || phase != "idle")
        return;
#ifdef Q_OS_MACOS
    if (microphone != "default" || !monitor.isEmpty()) {
        setPhase("idle", tr("Choose the default microphone. System audio capture is unavailable on macOS."));
        return;
    }
    if (!createRecord(title))
        return;
    updateRecord("channels", 1);
    setPhase("starting", tr("Waiting for microphone access…"));
    MacMicrophone::requestPermission([guard = QPointer<Meetings>(this), id = selected](bool granted) {
        if (!guard || guard->phase != "starting" || guard->selected != id)
            return;
        auto &meeting = *guard;
        if (granted)
            meeting.microphoneRecorder = MacMicrophone::open(QDir(meeting.directoryFor(id)).filePath("audio.wav"));
        if (!meeting.microphoneRecorder) {
            meeting.discardRecording();
            meeting.setPhase("idle", granted ? tr("Could not start the default microphone.")
                : tr("Microphone access is blocked. Allow Waypoint in System Settings → Privacy & Security → Microphone."));
            return;
        }
        meeting.segmentClock.start();
        meeting.clock.start();
        meeting.setPhase("recording", tr("Recording the microphone locally."));
    });
#else
    QStringList sources;
    for (const auto &choice : {microphone, monitor}) {
        if (choice.isEmpty() || sources.contains(choice))
            continue;
        const auto found = std::find_if(audioDevices.begin(), audioDevices.end(), [&](const QVariant &entry) {
            return entry.toMap().value("name").toString() == choice;
        });
        if (found == audioDevices.end()) {
            setPhase("idle", tr("Refresh the audio devices and select an available source."));
            return;
        }
        sources.append(choice);
    }
    if (sources.isEmpty()) {
        setPhase("idle", tr("Choose a microphone or desktop audio device."));
        return;
    }
    if (createRecord(title)) {
        captureSources = sources;
        updateRecord("channels", captureSources.size());
        startPart();
    }
#endif
}

void Meetings::startDictation(const QString &microphone) {
    if (!enabled || phase != "idle")
        return;
    if (microphone.isEmpty()) {
        setPhase("idle", tr("Choose a microphone for dictation."));
        return;
    }
    start(tr("Dictation"), microphone, "");
    if (phase == "starting")
        dictationId = selected;
}

void Meetings::startPart() {
    partFile = QString("part-%1.wav").arg(parts.size(), 4, 10, QLatin1Char('0'));
    QStringList arguments{"-hide_banner", "-loglevel", "error", "-y", "-stdin"};
    for (const auto &source : captureSources)
        arguments << "-f" << "pulse" << "-i" << source;
    if (captureSources.size() == 2)
        arguments << "-filter_complex"
                  << "[0:a]aresample=16000,aformat=channel_layouts=mono[mic];"
                     "[1:a]aresample=16000,aformat=channel_layouts=mono[desktop];"
                     "[mic][desktop]amerge=inputs=2[mix]"
                  << "-map" << "[mix]";
    arguments << "-vn" << "-ac" << QString::number(captureSources.size()) << "-ar" << "16000"
              << "-c:a" << "pcm_s16le" << partFile;
    pendingStop.clear();
    setPhase("starting", tr("Opening the audio devices…"));
    startMedia("ffmpeg", arguments);
}

void Meetings::pause() {
    if (phase != "recording")
        return;
#ifdef Q_OS_MACOS
    MacMicrophone::pause(*microphoneRecorder);
    clock.stop();
    elapsedSeconds += int(segmentClock.elapsed() / 1000);
    segmentClock.invalidate();
    setPhase("paused", tr("Recording paused."));
#else
    stopPart("pause");
#endif
}

void Meetings::resume() {
    if (phase != "paused")
        return;
#ifdef Q_OS_MACOS
    if (microphoneRecorder) {
        if (MacMicrophone::resume(*microphoneRecorder)) {
            segmentClock.start();
            clock.start();
            setPhase("recording", tr("Recording the microphone locally."));
        } else {
            setPhase("paused", tr("Could not resume the microphone. Save the captured audio or try again."));
        }
        return;
    }
    combineParts();
#else
    startPart();
#endif
}

void Meetings::finishRecording() {
#ifdef Q_OS_MACOS
    if (phase == "starting") {
        discardRecording();
        return;
    }
    if (microphoneRecorder) {
        microphoneRecorder.reset();
        clock.stop();
        if (segmentClock.isValid())
            elapsedSeconds += int(segmentClock.elapsed() / 1000);
        segmentClock.invalidate();
        if (hasAudio(QDir(directoryFor(selected)).filePath("audio.wav"))) {
            updateRecord("state", "saved");
            finishSavedAudio();
        } else {
            dictationId.clear();
            updateRecord("state", "interrupted");
            setPhase("idle", tr("No audio was captured."));
        }
        return;
    }
#endif
    if (phase == "recording" || phase == "starting")
        stopPart("finish");
    else if (phase == "paused")
        combineParts();
}

void Meetings::discardRecording() {
#ifdef Q_OS_MACOS
    if (phase == "starting" || microphoneRecorder) {
        microphoneRecorder.reset();
        clock.stop();
        segmentClock.invalidate();
        const auto id = selected;
        setPhase("idle", "");
        remove(id);
        return;
    }
#endif
    if (phase == "recording" || phase == "starting") {
        stopPart("discard");
    } else if (phase == "paused") {
        const auto id = selected;
        setPhase("idle", "");
        remove(id);
    }
}

void Meetings::stopPart(const QString &next) {
    pendingStop = next;
    setPhase("stopping", tr("Closing the audio segment…"));
    if (process.state() == QProcess::Running)
        process.write("q\n");
    stopTimeout.start();
}

void Meetings::combineParts() {
    if (parts.isEmpty()) {
        updateRecord("state", "interrupted");
        setPhase("idle", tr("No audio was captured."));
        return;
    }
    QByteArray list;
    for (const auto &part : parts)
        list += "file '" + part.toUtf8() + "'\n";
    if (!writeFile(QDir(directoryFor(selected)).filePath("parts.txt"), list)) {
        setPhase("paused", tr("Could not save the combined audio. The recorded sections are still available."));
        return;
    }
    setPhase("saving", tr("Saving the recording…"));
    startMedia("ffmpeg", {"-hide_banner", "-loglevel", "error", "-y", "-f", "concat", "-safe", "1",
                          "-i", "parts.txt", "-c", "copy", "audio.wav"});
}

void Meetings::importPath(const QString &path, const QString &title) {
    importAudio(path.startsWith("file:") ? QUrl(path) : QUrl::fromLocalFile(path.trimmed()), title);
}

void Meetings::recover(const QString &id) {
    if (!enabled || phase != "idle" || indexOf(id) < 0)
        return;
    const auto directory = QDir(directoryFor(id));
    QStringList available;
    for (const auto &name : directory.entryList({"part-*.wav"}, QDir::Files, QDir::Name))
        if (QRegularExpression("^part-[0-9]+[.]wav$").match(name).hasMatch() && hasAudio(directory.filePath(name)))
            available.append(name);
    if (available.isEmpty()) {
        setPhase("idle", tr("No recorded sections were found."));
        return;
    }
    selected = id;
    parts = available;
    combineParts();
}

void Meetings::importAudio(const QUrl &file, const QString &title) {
    if (!enabled || phase != "idle")
        return;
    const QFileInfo original(file.toLocalFile());
    if (!file.isLocalFile() || !original.isFile() || !original.isReadable()) {
        setPhase("idle", tr("Choose a readable local audio file."));
        return;
    }
    if (!createRecord(title.trimmed().isEmpty() ? original.completeBaseName() : title))
        return;
    setPhase("importing", tr("Importing audio…"));
    startMedia("ffmpeg", {"-hide_banner", "-loglevel", "error", "-y", "-nostdin", "-protocol_whitelist", "file,pipe",
                          "-i", original.absoluteFilePath(), "-vn", "-ac", "1", "-ar", "16000", "-c:a", "pcm_s16le",
                          "audio.wav"});
}

void Meetings::finishSavedAudio() {
    const bool dictate = !dictationId.isEmpty() && dictationId == selected;
    const bool automatic = phase != "importing" && autoTranscribe();
    if (dictate || (automatic && !modelPath().isEmpty())) {
        // Transition directly to local speech processing. Imports remain manual.
        phase = "idle";
        transcribe(selected, "auto", "");
        if (phase != "transcribing")
            dictationId.clear();
    } else {
        setPhase("idle", automatic ? tr("Audio saved. Choose a model in Speech settings to transcribe locally.")
                                   : tr("Audio saved locally."));
    }
}

void Meetings::startMedia(const QString &program, const QStringList &arguments) {
    cancelled = false;
    process.setWorkingDirectory(directoryFor(selected));
    process.setStandardOutputFile(QProcess::nullDevice());
    process.start(program, arguments);
}

void Meetings::mediaFinished(int code, QProcess::ExitStatus exit) {
    stopTimeout.stop();
    const auto directory = QDir(directoryFor(selected));
    const auto details = QString::fromLocal8Bit(process.readAllStandardError()).trimmed().right(500);
    const bool success = exit == QProcess::NormalExit && code == 0;
    if (phase == "recording" || phase == "stopping" || phase == "starting") {
        clock.stop();
        if (segmentClock.isValid())
            elapsedSeconds += int(segmentClock.restart() / 1000);
        segmentClock.invalidate();
        if (hasAudio(directory.filePath(partFile)))
            parts.append(partFile);
        if (pendingStop == "finish")
            combineParts();
        else if (pendingStop == "discard") {
            const auto id = selected;
            setPhase("idle", "");
            remove(id);
        } else if (pendingStop == "pause" || !parts.isEmpty())
            setPhase("paused", pendingStop == "pause" ? tr("Recording paused.")
                : tr("Capture ended. The recorded sections can still be saved."));
        else {
            updateRecord("state", "interrupted");
            setPhase("idle", details.isEmpty() ? tr("No audio was captured. Check the selected devices.") : details);
        }
        return;
    }

    if (phase == "saving" || phase == "importing") {
        if (!success || !hasAudio(directory.filePath("audio.wav"))) {
            if (phase == "saving")
                setPhase("paused", tr("Could not combine the recording. The recorded sections are still available."));
            else {
                updateRecord("state", "interrupted");
                setPhase("idle", cancelled ? tr("Audio import stopped.") : tr("Could not import the audio file."));
            }
            return;
        }
        updateRecord("state", "saved");
        for (const auto &part : std::as_const(parts))
            QFile::remove(directory.filePath(part));
        QFile::remove(directory.filePath("parts.txt"));
        parts.clear();
        finishSavedAudio();
        return;
    }

    if (phase == "transcribing") {
        QFile result(directory.filePath("draft-transcript.txt"));
        if (!success || !result.open(QIODevice::ReadOnly)) {
            dictationId.clear();
            setPhase("idle", cancelled ? tr("Transcription stopped.")
                : tr("Local transcription failed. %1").arg(details));
            return;
        }
        auto text = QString::fromUtf8(result.read(2000000)).trimmed();
        result.close();
        QFile::remove(result.fileName());
        if (records.value(indexOf(selected)).toMap().value("channels").toInt() == 2) {
            text.replace("(speaker 0)", tr("Microphone: "));
            text.replace("(speaker 1)", tr("Desktop audio: "));
            text.replace("(speaker ?)", tr("Mixed audio: "));
        }
        if (text.isEmpty() || !writeFile(directory.filePath("transcript.txt"), text.toUtf8())) {
            dictationId.clear();
            setPhase("idle", tr("The speech engine returned no usable transcript."));
            return;
        }
        saveTranscriptDetails(text);
        setPhase("idle", tr("Transcript ready."));
        if (!dictationId.isEmpty() && dictationId == selected) {
            dictationId.clear();
            emit dictated(text);
        }
    }
}

void Meetings::transcribe(const QString &id, const QString &language, const QString &terms) {
    const auto directory = QDir(directoryFor(id));
    if (!enabled || phase != "idle" || indexOf(id) < 0 || !hasAudio(directory.filePath("audio.wav")))
        return;
    const auto model = QFileInfo(modelPath());
    if (!model.isFile() || !model.isReadable()) {
        setPhase("idle", tr("Choose a readable whisper.cpp model file first."));
        return;
    }
    const auto bundled = privateSpeechPath("whisper-cli");
    const auto engine = qEnvironmentVariable("WAYPOINT_WHISPER_CLI",
        QFileInfo(bundled).isExecutable() ? bundled : QStringLiteral("whisper-cli"));
    if (QStandardPaths::findExecutable(engine).isEmpty()) {
        setPhase("idle", tr("Install whisper-cli or set WAYPOINT_WHISPER_CLI to its executable."));
        return;
    }
    const auto chosenLanguage = QRegularExpression("^(auto|[a-z]{2,3})$").match(language).hasMatch()
        ? language : QStringLiteral("auto");
    selected = id;
    QFile::remove(directory.filePath("draft-transcript.txt"));
    QStringList arguments{"-m", model.absoluteFilePath(), "-f", "audio.wav", "-l", chosenLanguage,
                          "-otxt", "-of", "draft-transcript", "-np"};
    if (records[indexOf(id)].toMap().value("channels").toInt() == 2)
        arguments << "--diarize";
    if (!terms.trimmed().isEmpty())
        arguments << "--prompt" << terms.left(400);
    setPhase("transcribing", tr("Transcribing locally…"));
    startMedia(engine, arguments);
}

QString Meetings::transcript(const QString &id) const {
    if (!enabled || indexOf(id) < 0 || !QRegularExpression("^[a-zA-Z0-9_-]+$").match(id).hasMatch())
        return {};
    return readTranscript(QDir(directoryFor(id)).filePath("transcript.txt"));
}

void Meetings::searchTranscripts(const QString &query) {
    const auto next = enabled ? query.trimmed() : QString();
    if (next == searchQuery)
        return;
    searchQuery = next;
    refreshSearch();
}

void Meetings::refreshSearch() {
    searchDelay.stop();
    search.cancel();
    search.setFuture({});
    matchedIds.clear();
    if (!searchQuery.isEmpty() && !records.isEmpty())
        searchDelay.start();
    emit transcriptSearchChanged();
}

void Meetings::scanTranscripts() {
    QList<QPair<QString, QString>> files;
    static const QRegularExpression validId("^[a-zA-Z0-9_-]+$");
    for (const auto &value : std::as_const(records)) {
        const auto row = value.toMap();
        const auto id = row.value("id").toString();
        if (row.value("state") == "transcribed" && !row.value("dictation").toBool() && validId.match(id).hasMatch())
            files.append({id, QDir(directoryFor(id)).filePath("transcript.txt")});
    }

    // The worker never touches the profile object. Read one file at a time and
    // return IDs only, so changing a query or closing the pane drops old results.
    QPromise<QStringList> promise;
    promise.start();
    search.setFuture(promise.future());
    QThreadPool::globalInstance()->start([files, query = searchQuery, promise = std::move(promise)]() mutable {
        QStringList results;
        for (const auto &[id, path] : files) {
            if (promise.isCanceled())
                break;
            if (readTranscript(path).contains(query, Qt::CaseInsensitive))
                results.append(id);
        }
        promise.addResult(std::move(results));
        promise.finish();
    });
}

void Meetings::play(const QString &id) const {
    if (indexOf(id) >= 0) {
        const auto path = QDir(directoryFor(id)).filePath("audio.wav");
        if (hasAudio(path))
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

QJsonObject Meetings::buildSummaryRequest(const QString &question, const QString &content, const QJsonArray &sources) const {
    const QString providerId = m_providers ? m_providers->activeProvider() : AgentProvider::defaultProviderId();
    const QVariantMap prefs = m_modelPrefs ? m_modelPrefs->defaultsForProvider(providerId) : QVariantMap{};
    QJsonObject req{
        {QStringLiteral("question"), question},
        {QStringLiteral("provider"), providerId},
        {QStringLiteral("model"), prefs.value(QStringLiteral("model")).toString()},
        {QStringLiteral("effort"), prefs.value(QStringLiteral("effort")).toString()},
    };
    if (!content.isEmpty())
        req.insert(QStringLiteral("content"), content);
    if (!sources.isEmpty())
        req.insert(QStringLiteral("sources"), sources);
    return req;
}

void Meetings::summarize(const QString &id) {
    if (!enabled || phase != "idle" || summaryBackend.busy())
        return;
    const auto text = transcript(id);
    if (text.isEmpty())
        return;
    if (text.size() > 260000) {
        setPhase("idle", tr("This transcript is too large for one summary. Use an excerpt in the companion."));
        return;
    }
    selected = id;
    summaryParts.clear();
    summaryNotes = {};
    mergingSummary = false;
    const QString providerId = m_providers ? m_providers->activeProvider() : AgentProvider::defaultProviderId();
    setPhase("summarizing", tr("Preparing meeting notes with %1…").arg(AgentProvider::displayName(providerId)));
    if (text.size() <= 12000) {
        summaryBackend.askWithContext(buildSummaryRequest(
            QStringLiteral("Write meeting notes with a short summary, decisions, open questions and action items. "
                           "Include owners or deadlines only if stated. Use only the transcript."),
            text));
        return;
    }
    qsizetype offset = 0;
    while (offset < text.size()) {
        auto length = std::min<qsizetype>(11000, text.size() - offset);
        if (offset + length < text.size()) {
            const auto newline = text.lastIndexOf('\n', offset + length);
            if (newline > offset + 5000)
                length = newline - offset + 1;
        }
        summaryParts.append(text.mid(offset, length));
        offset += length;
    }
    continueSummary();
}

void Meetings::continueSummary() {
    if (!summaryParts.isEmpty()) {
        summaryBackend.askWithContext(buildSummaryRequest(
            QStringLiteral("Extract key decisions, action items, explicitly stated owners and dates, and open "
                           "questions from this part of a meeting transcript. Keep under 250 words."),
            summaryParts.takeFirst()));
        return;
    }
    mergingSummary = true;
    summaryBackend.askWithContext(buildSummaryRequest(
        QStringLiteral("Combine these ordered notes from one meeting into a summary, decisions, "
                       "open questions and action items. Do not invent owners or deadlines."),
        {}, summaryNotes));
}

void Meetings::cancelWork() {
    if (phase == "summarizing") {
        setPhase("idle", tr("Meeting summary stopped."));
        summaryBackend.stop();
    } else if (phase == "importing" || phase == "transcribing") {
        cancelled = true;
        process.kill();
    }
}


void Meetings::remove(const QString &id) {
    const auto index = indexOf(id);
    if (!enabled || phase != "idle" || index < 0 ||
        !QRegularExpression("^[0-9a-f]{32}$").match(id).hasMatch())
        return;
    const auto path = directoryFor(id);
    if (QFileInfo(path).isSymLink() || (QFileInfo::exists(path) && !QDir(path).removeRecursively())) {
        setPhase("idle", tr("Could not remove the meeting files."));
        return;
    }
    records.removeAt(index);
    followUps.removeIf([&](const QVariant &task) { return task.toMap().value("meetingId") == id; });
    if (selected == id)
        selected.clear();
    if (dictationId == id)
        dictationId.clear();
    workspace.removeMeetingReport(id);
    saveRecords();
    if (!searchQuery.isEmpty())
        refreshSearch();
    setPhase("idle", tr("Meeting removed."));
}

void Meetings::reset() {
#ifdef Q_OS_MACOS
    microphoneRecorder.reset();
    segmentClock.invalidate();
#endif
    cancelWork();
    stopTimeout.stop();
    clock.stop();
    if (process.state() != QProcess::NotRunning) {
        cancelled = true;
        process.kill();
    }
    summaryBackend.stop();
    records.clear();
    followUps.clear();
    searchTranscripts({});
    selected.clear();
    parts.clear();
    partFile.clear();
    dictationId.clear();
    pendingStop.clear();
    elapsedSeconds = 0;
    cancelled = false;
    mergingSummary = false;
    summaryParts.clear();
    summaryNotes = QJsonArray();
    phase = "idle";
    message.clear();
    if (enabled) {
        const QString path = settings.fileName();
        settings.clear();
        settings.sync();
        if (!path.isEmpty())
            QFile::remove(path);
        if (!root.isEmpty() && QFileInfo::exists(root) && !QFileInfo(root).isSymLink())
            QDir(root).removeRecursively();
    }
    emit changed();
    emit elapsedChanged();
}

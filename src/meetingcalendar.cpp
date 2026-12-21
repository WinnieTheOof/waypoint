#include "meetingcalendar.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QPromise>
#include <QSet>
#include <QThreadPool>
#include <QTimeZone>
#include <algorithm>

namespace {
constexpr int maxBytes = 2 * 1024 * 1024;
constexpr int maxEvents = 5000;

struct Appointment {
    QString uid, title, rule;
    QDateTime start, original;
    QSet<qint64> excluded;
    bool cancelled = false;
    bool unsupported = false;
    int sequence = 0;
};

QDateTime dateTime(const QString &value, const QStringList &params = {}) {
    const bool utc = value.endsWith('Z');
    if (value.size() != (utc ? 16 : 15) || value[8] != 'T')
        return {};
    auto zone = utc ? QTimeZone::utc() : QTimeZone::systemTimeZone();
    for (const auto &param : params) {
        if (param.startsWith("TZID=", Qt::CaseInsensitive)) {
            if (utc)
                return {};
            zone = QTimeZone(param.mid(5).remove('"').toUtf8());
        }
    }
    if (!zone.isValid())
        return {};
    return QDateTime(QDate::fromString(value.left(8), "yyyyMMdd"),
                     QTime::fromString(value.mid(9, 6), "HHmmss"), zone);
}

QString summary(const QString &value) {
    QString result;
    for (qsizetype i = 0; i < value.size() && result.size() < 240; ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            ++i;
            result += value[i].toLower() == 'n' ? QChar(' ') : value[i];
        } else {
            result += value[i];
        }
    }
    return result.simplified();
}

void readProperty(Appointment &entry, const QString &line) {
    const auto colon = line.indexOf(':');
    if (colon < 1)
        return;
    auto params = line.left(colon).split(';');
    const auto key = params.takeFirst().toUpper();
    const auto value = line.mid(colon + 1);
    if (key == "UID")
        entry.uid = value.left(1024);
    else if (key == "SUMMARY")
        entry.title = summary(value);
    else if (key == "DTSTART")
        entry.start = dateTime(value, params);
    else if (key == "STATUS")
        entry.cancelled = value.toUpper() == "CANCELLED";
    else if (key == "SEQUENCE")
        entry.sequence = value.toInt();
    else if (key == "RRULE") {
        entry.unsupported |= !entry.rule.isEmpty();
        entry.rule = value.toUpper();
    } else if (key == "RECURRENCE-ID") {
        entry.original = dateTime(value, params);
        entry.unsupported |= !entry.original.isValid() || line.contains("RANGE=", Qt::CaseInsensitive);
    } else if (key == "EXDATE") {
        for (const auto &item : value.split(',')) {
            const auto time = dateTime(item, params);
            entry.unsupported |= !time.isValid();
            entry.excluded.insert(time.toMSecsSinceEpoch());
        }
    } else if (key == "RDATE" || key == "EXRULE") {
        entry.unsupported = true;
    }
}

// A week of timed meetings, including common daily and weekly series. A rule
// outside this subset is skipped as a unit rather than inventing occurrences.
bool expand(const Appointment &entry, const QDateTime &now, const QDateTime &end, QVariantList &rows) {
    if (entry.cancelled)
        return true;
    if (entry.unsupported || !entry.start.isValid() || entry.title.isEmpty())
        return false;
    if (entry.start >= end)
        return true;
    const auto add = [&](const QDateTime &start) {
        const auto ms = start.toMSecsSinceEpoch();
        if (!start.isValid() || start <= now || start >= end || entry.excluded.contains(ms))
            return;
        const auto identity = entry.uid.toUtf8() + '\0' + QByteArray::number(ms) + '\0' + entry.title.toUtf8();
        const auto id = QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex();
        rows.append(QVariantMap{{"id", QString::fromLatin1(id)}, {"title", entry.title},
                                {"start", ms}, {"due", now.secsTo(start) <= 900}});
    };
    if (entry.rule.isEmpty()) {
        add(entry.start);
        return true;
    }
    QMap<QString, QString> parts;
    const QStringList supported{"FREQ", "INTERVAL", "BYDAY", "UNTIL", "COUNT", "WKST"};
    for (const auto &part : entry.rule.split(';')) {
        const auto key = part.section('=', 0, 0);
        const auto value = part.section('=', 1);
        if (!supported.contains(key) || parts.contains(key) || value.isEmpty())
            return false;
        parts.insert(key, value);
    }
    const bool weekly = parts.value("FREQ") == "WEEKLY";
    const auto interval = parts.value("INTERVAL", "1").toInt();
    const auto count = parts.value("COUNT", "2147483647").toInt();
    const auto untilText = parts.value("UNTIL");
    const auto until = dateTime(untilText, untilText.endsWith('Z') ? QStringList{}
        : QStringList{"TZID=" + QString::fromUtf8(entry.start.timeZone().id())});
    if ((!weekly && parts.value("FREQ") != "DAILY") || interval < 1 || count < 1
        || parts.value("WKST", "MO") != "MO" || (!weekly && parts.contains("BYDAY"))
        || (parts.contains("UNTIL") && (!until.isValid() || parts.contains("COUNT"))))
        return false;
    const auto first = entry.start.date();
    const int weekday = first.dayOfWeek();
    QSet<int> weekdays{weekday};
    if (parts.contains("BYDAY")) {
        const QStringList names{"MO", "TU", "WE", "TH", "FR", "SA", "SU"};
        weekdays.clear();
        for (const auto &name : parts.value("BYDAY").split(','))
            weekdays.insert(int(names.indexOf(name)) + 1);
        if (weekdays.contains(0) || !weekdays.contains(weekday))
            return false;
    }
    // Jump to this week's dates without walking the history of an old series.
    const auto zone = entry.start.timeZone();
    const auto last = end.toTimeZone(zone).date();
    for (auto date = std::max(first, now.toTimeZone(zone).date()); date <= last; date = date.addDays(1)) {
        const auto days = first.daysTo(date);
        const auto period = weekly ? (days + weekday - 1) / 7 : days;
        if (period % interval || (weekly && !weekdays.contains(date.dayOfWeek())))
            continue;
        qint64 position = period / interval;
        if (weekly) {
            position *= weekdays.size();
            for (int day : weekdays)
                position += int(day < date.dayOfWeek()) - int(day < weekday);
        }
        const QDateTime start(date, entry.start.time(), zone);
        if (position < count && (!until.isValid() || start <= until))
            add(start);
    }
    return true;
}
}

QVariantMap MeetingCalendar::read(const QString &path, const QDateTime &now) {
    const QFileInfo info(path);
    QFile file(path);
    if (info.suffix().toLower() != "ics" || !info.isFile() || info.isSymLink() || info.size() > maxBytes
        || !file.open(QIODevice::ReadOnly))
        return {};
    auto data = file.read(maxBytes + 1);
    if (data.size() > maxBytes || file.error() != QFileDevice::NoError)
        return {};
    // Unfold bytes before decoding, as the line break may split a UTF-8 character.
    data.replace("\r\n", "\n").replace("\n ", "").replace("\n\t", "");
    const auto lines = QString::fromUtf8(data).trimmed().split('\n');
    if (lines.first().toUpper() != "BEGIN:VCALENDAR" || lines.last().toUpper() != "END:VCALENDAR")
        return {};

    QMap<QPair<QString, qint64>, Appointment> items;
    Appointment current;
    bool inside = false;
    int nested = 0, skipped = 0;
    for (const auto &line : lines) {
        if (line.compare("BEGIN:VEVENT", Qt::CaseInsensitive) == 0) {
            if (inside)
                return {};
            current = {};
            inside = true;
        } else if (line.compare("END:VEVENT", Qt::CaseInsensitive) == 0) {
            if (!inside || nested || items.size() >= maxEvents)
                return {};
            inside = false;
            if (current.uid.isEmpty()) {
                ++skipped;
                continue;
            }
            const auto key = qMakePair(current.uid, current.original.isValid() ? current.original.toMSecsSinceEpoch() : -1LL);
            const auto existing = items.constFind(key);
            if (existing == items.cend() || existing->sequence <= current.sequence)
                items.insert(key, current);
        } else if (inside) {
            if (line.startsWith("BEGIN:", Qt::CaseInsensitive))
                ++nested;
            else if (line.startsWith("END:", Qt::CaseInsensitive))
                --nested;
            else if (!nested)
                readProperty(current, line);
        }
    }
    if (inside)
        return {};
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (it->original.isValid()) {
            auto master = items.find({it->uid, -1});
            if (master != items.end()) {
                master->excluded.insert(it->original.toMSecsSinceEpoch());
                if (master->cancelled)
                    it->cancelled = true;
            }
        }
    }
    QVariantList rows;
    const auto end = now.addDays(7);
    for (const auto &item : std::as_const(items)) {
        if (!expand(item, now, end, rows))
            ++skipped;
    }
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("start").toLongLong() < b.toMap().value("start").toLongLong();
    });
    if (rows.size() > 200) {
        skipped += int(rows.size() - 200);
        rows.resize(200);
    }
    return {{"events", rows}, {"skipped", skipped}};
}

MeetingCalendar::MeetingCalendar(const QString &settingsPath, bool active, QObject *parent)
    : QObject(parent), settings(settingsPath, QSettings::IniFormat), enabled(active) {
    timer.setInterval(60000);
    connect(&timer, &QTimer::timeout, this, &MeetingCalendar::refresh);
    connect(&reader, &QFutureWatcher<QVariantMap>::finished, this, [this] {
        if (!loading || reader.isCanceled())
            return;
        loading = false;
        const auto result = reader.result();
        failure = result.isEmpty() ? tr("Could not read the calendar. Choose a local .ics file up to 2 MB.") : QString();
        schedule = result.value("events").toList();
        omitted = result.value("skipped").toInt();
        if (!failure.isEmpty())
            candidate.clear();
        publish();
    });
    if (enabled) {
        path = settings.value("path").toString();
        if (connected()) {
            timer.start();
            refresh();
        }
    }
}

QString MeetingCalendar::fileName() const {
    return QFileInfo(connected() ? path : candidate).fileName();
}

void MeetingCalendar::preview(const QUrl &file) {
    if (!enabled || connected() || loading || previewing())
        return;
    if (!file.isLocalFile() || !file.host().isEmpty()) {
        failure = tr("Choose a local calendar file.");
        emit changed();
        return;
    }
    candidate = file.toLocalFile();
    refresh();
}

bool MeetingCalendar::confirm() {
    if (!enabled || candidate.isEmpty() || loading || !failure.isEmpty())
        return false;
    settings.setValue("path", candidate);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        failure = tr("Could not save this calendar connection.");
        emit changed();
        return false;
    }
    path = candidate;
    candidate.clear();
    timer.start();
    refresh();
    return true;
}

void MeetingCalendar::refresh() {
    if (!enabled || loading || (!connected() && !previewing()))
        return;
    loading = true;
    const auto file = connected() ? path : candidate;
    QPromise<QVariantMap> promise;
    promise.start();
    reader.setFuture(promise.future());
    QThreadPool::globalInstance()->start([file, promise = std::move(promise)]() mutable {
        promise.addResult(MeetingCalendar::read(file, QDateTime::currentDateTime()));
        promise.finish();
    });
    emit changed();
}

QVariantMap MeetingCalendar::reminder() const {
    if (!connected())
        return {};
    const auto dismissed = settings.value("dismissed").toStringList();
    for (const auto &value : schedule) {
        const auto row = value.toMap();
        if (row.value("due").toBool() && !dismissed.contains(row.value("id").toString()))
            return row;
    }
    return {};
}

void MeetingCalendar::publish() {
    emit changed();
    if (!connected() || !failure.isEmpty())
        return;
    const auto previous = settings.value("announced").toStringList();
    const auto hidden = settings.value("dismissed").toStringList();
    QStringList active, dismissed;
    QVariantList arrivals;
    for (const auto &value : std::as_const(schedule)) {
        const auto row = value.toMap();
        if (!row.value("due").toBool())
            continue;
        const auto id = row.value("id").toString();
        active.append(id);
        if (hidden.contains(id))
            dismissed.append(id);
        if (!previous.contains(id))
            arrivals.append(row);
    }
    if (active == previous && dismissed == hidden)
        return;
    settings.setValue("announced", active);
    settings.setValue("dismissed", dismissed);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return;
    for (const auto &item : std::as_const(arrivals)) {
        const auto row = item.toMap();
        emit approaching(row.value("id").toString(), row.value("title").toString());
    }
}

void MeetingCalendar::dismiss(const QString &id) {
    if (!enabled || id.isEmpty() || reminder().value("id") != id)
        return;
    auto dismissed = settings.value("dismissed").toStringList();
    dismissed.append(id);
    settings.setValue("dismissed", dismissed);
    settings.sync();
    emit changed();
}

void MeetingCalendar::reset() {
    if (!enabled)
        return;
    timer.stop();
    reader.cancel();
    reader.setFuture({});
    loading = false;
    settings.clear();
    settings.sync();
    path.clear();
    candidate.clear();
    schedule.clear();
    failure.clear();
    omitted = 0;
    emit changed();
}

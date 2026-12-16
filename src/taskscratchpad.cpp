#include "taskscratchpad.h"
#include "resulttable.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <QTime>
#include <QUrlQuery>
#include <QUuid>

namespace {

constexpr int kMaxItemsPerChat = 100;
constexpr int kMaxFieldsPerItem = 16;

QString storageKeyFor(const QString &chatKey) {
    return QStringLiteral("scratchpad/") + QString::fromLatin1(chatKey.toUtf8().toHex());
}

QString formatIcsDate(int y, int m, int d) {
    return QStringLiteral("%1%2%3")
        .arg(y, 4, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(d, 2, 10, QLatin1Char('0'));
}

QString formatIcsDateTime(int y, int m, int d, int hh, int mm) {
    return QStringLiteral("%1T%2%3")
        .arg(formatIcsDate(y, m, d))
        .arg(hh, 2, 10, QLatin1Char('0'))
        .arg(mm, 2, 10, QLatin1Char('0')) + QStringLiteral("00");
}

bool isCalendarEventItem(const QVariantMap &item) {
    if (item.value(QStringLiteral("category")).toString() == QStringLiteral("event"))
        return true;
    const QVariantMap fields = item.value(QStringLiteral("fields")).toMap();
    return !fields.value(QStringLiteral("date")).toString().trimmed().isEmpty();
}

} // namespace

TaskScratchpad::TaskScratchpad(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), m_privateMode(privateMode || profileDirectory.trimmed().isEmpty()) {
    if (!m_privateMode) {
        m_settings = std::make_unique<QSettings>(
            QDir(profileDirectory).filePath(QStringLiteral("scratchpad.ini")), QSettings::IniFormat);
    }
}

QString TaskScratchpad::normalizeChatKey(const QString &chatId) {
    const QString trimmed = chatId.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("active") : trimmed.left(120);
}

QString TaskScratchpad::normalizeCategory(const QString &category, const QVariantMap &fields) {
    const QString lowered = category.trimmed().toLower();
    if (lowered == QStringLiteral("deal") || lowered == QStringLiteral("event") || lowered == QStringLiteral("item"))
        return lowered;
    if (fields.contains(QStringLiteral("date")) || fields.contains(QStringLiteral("startTime")))
        return QStringLiteral("event");
    if (fields.contains(QStringLiteral("price")) || fields.contains(QStringLiteral("specs")))
        return QStringLiteral("deal");
    return QStringLiteral("item");
}

QString TaskScratchpad::sanitizeWebUrl(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 2048)
        return {};
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty())
        return {};
    if (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http"))
        return {};
    return url.toString();
}

QVariantMap TaskScratchpad::sanitizeFields(const QVariantMap &rawFields) {
    QVariantMap clean;
    int count = 0;
    for (auto it = rawFields.constBegin(); it != rawFields.constEnd() && count < kMaxFieldsPerItem; ++it) {
        const QString key = it.key().simplified().left(48);
        const QString val = it.value().toString().simplified().left(400);
        if (key.isEmpty() || val.isEmpty())
            continue;
        clean.insert(key, val);
        ++count;
    }
    return clean;
}

QString TaskScratchpad::escapeIcsText(const QString &text) {
    QString out = text;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    out.replace(QLatin1Char(';'), QStringLiteral("\\;"));
    out.replace(QLatin1Char(','), QStringLiteral("\\,"));
    out.replace(QStringLiteral("\r\n"), QStringLiteral("\\n"));
    out.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    out.replace(QLatin1Char('\r'), QStringLiteral("\\n"));
    return out;
}

bool TaskScratchpad::parseIsoDate(const QString &dateStr, int *year, int *month, int *day) {
    static const QRegularExpression re(QStringLiteral("^(\\d{4})-(\\d{2})-(\\d{2})$"));
    const QRegularExpressionMatch m = re.match(dateStr.trimmed());
    if (!m.hasMatch())
        return false;
    const int y = m.captured(1).toInt();
    const int mo = m.captured(2).toInt();
    const int d = m.captured(3).toInt();
    if (!QDate::isValid(y, mo, d))
        return false;
    *year = y;
    *month = mo;
    *day = d;
    return true;
}

bool TaskScratchpad::parseTimeHm(const QString &timeStr, int *hour, int *minute) {
    static const QRegularExpression re(QStringLiteral("^(\\d{1,2}):(\\d{2})(?::\\d{2})?$"));
    const QRegularExpressionMatch m = re.match(timeStr.trimmed());
    if (!m.hasMatch())
        return false;
    const int h = m.captured(1).toInt();
    const int mi = m.captured(2).toInt();
    if (!QTime::isValid(h, mi, 0))
        return false;
    *hour = h;
    *minute = mi;
    return true;
}

QVariantList TaskScratchpad::loadItems(const QString &key) const {
    if (m_privateMode || !m_settings)
        return m_memoryItems.value(key);
    return m_settings->value(storageKeyFor(key)).toList();
}

void TaskScratchpad::saveItems(const QString &key, const QVariantList &items) {
    if (m_privateMode || !m_settings) {
        if (items.isEmpty())
            m_memoryItems.remove(key);
        else
            m_memoryItems.insert(key, items);
        emit changed();
        return;
    }
    const QString skey = storageKeyFor(key);
    if (items.isEmpty())
        m_settings->remove(skey);
    else
        m_settings->setValue(skey, items);
    m_settings->sync();
    emit changed();
}

QVariantMap TaskScratchpad::addOrUpdateItem(const QString &chatId, const QVariantMap &item) {
    const QString title = item.value(QStringLiteral("title")).toString().simplified().left(200);
    if (title.isEmpty()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), tr("Collected items require a title.")},
        };
    }

    const QString key = normalizeChatKey(chatId);
    const QString url = sanitizeWebUrl(item.value(QStringLiteral("url")).toString());
    const QVariantMap fields = sanitizeFields(item.value(QStringLiteral("fields")).toMap());
    const QString category = normalizeCategory(item.value(QStringLiteral("category")).toString(), fields);
    const QString nowIso = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);

    QVariantList items = loadItems(key);
    qsizetype existingIdx = -1;
    const QString eventDate = fields.value(QStringLiteral("date")).toString();
    const QString eventStart = fields.value(QStringLiteral("startTime")).toString();

    for (qsizetype i = 0; i < items.size(); ++i) {
        const QVariantMap existing = items.at(i).toMap();
        const QString existingTitle = existing.value(QStringLiteral("title")).toString();
        const QString existingUrl = existing.value(QStringLiteral("url")).toString();
        const QString existingCat = existing.value(QStringLiteral("category")).toString();
        const QVariantMap existingFields = existing.value(QStringLiteral("fields")).toMap();

        const bool sameTitleAndUrl = existingCat == category
            && existingTitle.compare(title, Qt::CaseInsensitive) == 0
            && existingUrl == url;
        const bool sameEventSlot = category == QStringLiteral("event") && existingCat == QStringLiteral("event")
            && existingTitle.compare(title, Qt::CaseInsensitive) == 0
            && !eventDate.isEmpty()
            && existingFields.value(QStringLiteral("date")).toString() == eventDate
            && existingFields.value(QStringLiteral("startTime")).toString() == eventStart;
        if (sameTitleAndUrl || sameEventSlot) {
            existingIdx = i;
            break;
        }
    }

    bool updated = false;
    QString id;
    if (existingIdx >= 0) {
        QVariantMap merged = items.at(existingIdx).toMap();
        id = merged.value(QStringLiteral("id")).toString();
        QVariantMap mergedFields = merged.value(QStringLiteral("fields")).toMap();
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
            mergedFields.insert(it.key(), it.value());
        merged.insert(QStringLiteral("title"), title);
        merged.insert(QStringLiteral("category"), category);
        if (!url.isEmpty())
            merged.insert(QStringLiteral("url"), url);
        merged.insert(QStringLiteral("fields"), mergedFields);
        merged.insert(QStringLiteral("updatedAt"), nowIso);
        items[existingIdx] = merged;
        updated = true;
    } else {
        if (items.size() >= kMaxItemsPerChat) {
            return {
                {QStringLiteral("ok"), false},
                {QStringLiteral("error"), tr("Maximum collected items reached for this chat.")},
            };
        }
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        items.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("title"), title},
            {QStringLiteral("category"), category},
            {QStringLiteral("url"), url},
            {QStringLiteral("fields"), fields},
            {QStringLiteral("updatedAt"), nowIso},
        });
    }

    saveItems(key, items);
    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("id"), id},
        {QStringLiteral("title"), title},
        {QStringLiteral("category"), category},
        {QStringLiteral("updated"), updated},
        {QStringLiteral("count"), static_cast<int>(items.size())},
        {QStringLiteral("error"), QString()},
    };
}

QVariantMap TaskScratchpad::addItemFromJson(const QString &chatId, const QString &jsonText) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonText.trimmed().toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), tr("Collected item payload must be a valid JSON object.")},
        };
    }
    return addOrUpdateItem(chatId, doc.object().toVariantMap());
}

QVariantList TaskScratchpad::itemsForChat(const QString &chatId) const {
    return loadItems(normalizeChatKey(chatId));
}

int TaskScratchpad::itemCount(const QString &chatId) const {
    return static_cast<int>(itemsForChat(chatId).size());
}

int TaskScratchpad::eventCount(const QString &chatId) const {
    int count = 0;
    for (const QVariant &entry : itemsForChat(chatId)) {
        if (isCalendarEventItem(entry.toMap()))
            ++count;
    }
    return count;
}

bool TaskScratchpad::removeItem(const QString &chatId, const QString &itemId) {
    if (itemId.trimmed().isEmpty())
        return false;
    const QString key = normalizeChatKey(chatId);
    QVariantList items = loadItems(key);
    const qsizetype before = items.size();
    items.removeIf([&itemId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == itemId;
    });
    if (items.size() == before)
        return false;
    saveItems(key, items);
    return true;
}

void TaskScratchpad::clearChat(const QString &chatId) {
    saveItems(normalizeChatKey(chatId), {});
}

QVariantList TaskScratchpad::contextPayload(const QString &chatId) const {
    QVariantList out;
    const QVariantList items = itemsForChat(chatId);
    const qsizetype limit = qMin<qsizetype>(items.size(), 40);
    for (qsizetype i = 0; i < limit; ++i) {
        const QVariantMap item = items.at(i).toMap();
        out.append(QVariantMap{
            {QStringLiteral("title"), item.value(QStringLiteral("title")).toString()},
            {QStringLiteral("category"), item.value(QStringLiteral("category")).toString()},
            {QStringLiteral("url"), item.value(QStringLiteral("url")).toString()},
            {QStringLiteral("fields"), item.value(QStringLiteral("fields")).toMap()},
        });
    }
    return out;
}

QVariantMap TaskScratchpad::toResultTable(const QString &chatId, const QString &title) const {
    const QVariantList items = itemsForChat(chatId);
    if (items.isEmpty())
        return {};

    QStringList fieldKeys;
    for (const QVariant &entry : items) {
        const QVariantMap fields = entry.toMap().value(QStringLiteral("fields")).toMap();
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
            if (!fieldKeys.contains(it.key()) && fieldKeys.size() < 7)
                fieldKeys.append(it.key());
        }
    }
    if (fieldKeys.isEmpty())
        fieldKeys.append(QStringLiteral("category"));

    QVariantList columns{QStringLiteral("Item")};
    for (const QString &k : fieldKeys)
        columns.append(k);

    QVariantList rows;
    for (const QVariant &entry : items) {
        if (rows.size() >= 40)
            break;
        const QVariantMap item = entry.toMap();
        const QVariantMap fields = item.value(QStringLiteral("fields")).toMap();
        QVariantList cells{item.value(QStringLiteral("title")).toString()};
        for (const QString &k : fieldKeys) {
            if (k == QStringLiteral("category") && !fields.contains(k))
                cells.append(item.value(QStringLiteral("category")).toString());
            else
                cells.append(fields.value(k).toString());
        }
        rows.append(QVariantMap{
            {QStringLiteral("cells"), cells},
            {QStringLiteral("url"), item.value(QStringLiteral("url")).toString()},
        });
    }

    return ResultTable::normalize({
        {QStringLiteral("title"), title.trimmed().isEmpty() ? tr("Collected items") : title.trimmed()},
        {QStringLiteral("columns"), columns},
        {QStringLiteral("rows"), rows},
    });
}

QString TaskScratchpad::buildIcs(const QString &chatId, const QString &calendarName) const {
    const QVariantList items = itemsForChat(chatId);
    QStringList vevents;
    const QString dtStamp = QDateTime::currentDateTimeUtc().toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));

    for (const QVariant &entry : items) {
        const QVariantMap item = entry.toMap();
        if (!isCalendarEventItem(item))
            continue;
        const QVariantMap fields = item.value(QStringLiteral("fields")).toMap();
        int y = 0, mo = 0, d = 0;
        if (!parseIsoDate(fields.value(QStringLiteral("date")).toString(), &y, &mo, &d))
            continue;

        const QString title = item.value(QStringLiteral("title")).toString();
        const QString id = item.value(QStringLiteral("id")).toString();
        const QString url = item.value(QStringLiteral("url")).toString();
        const QString location = fields.value(QStringLiteral("location")).toString();
        const QString course = fields.value(QStringLiteral("course")).toString();
        QString notes = fields.value(QStringLiteral("description")).toString();
        if (notes.isEmpty())
            notes = fields.value(QStringLiteral("notes")).toString();

        QStringList descParts;
        if (!course.isEmpty())
            descParts.append(QStringLiteral("Course: ") + course);
        if (!notes.isEmpty())
            descParts.append(notes);
        if (!url.isEmpty())
            descParts.append(url);

        QStringList lines;
        lines << QStringLiteral("BEGIN:VEVENT");
        lines << QStringLiteral("UID:%1@waypoint.local").arg(id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id);
        lines << QStringLiteral("DTSTAMP:") + dtStamp;

        int sh = 0, sm = 0;
        if (parseTimeHm(fields.value(QStringLiteral("startTime")).toString(), &sh, &sm)) {
            lines << QStringLiteral("DTSTART:") + formatIcsDateTime(y, mo, d, sh, sm);
            int eh = 0, em = 0;
            if (parseTimeHm(fields.value(QStringLiteral("endTime")).toString(), &eh, &em)) {
                lines << QStringLiteral("DTEND:") + formatIcsDateTime(y, mo, d, eh, em);
            } else {
                const QDateTime startDt(QDate(y, mo, d), QTime(sh, sm));
                const QDateTime endDt = startDt.addSecs(3600);
                lines << QStringLiteral("DTEND:") + formatIcsDateTime(
                    endDt.date().year(), endDt.date().month(), endDt.date().day(),
                    endDt.time().hour(), endDt.time().minute());
            }
        } else {
            const QDate startDate(y, mo, d);
            const QDate nextDate = startDate.addDays(1);
            lines << QStringLiteral("DTSTART;VALUE=DATE:") + formatIcsDate(y, mo, d);
            lines << QStringLiteral("DTEND;VALUE=DATE:") + formatIcsDate(nextDate.year(), nextDate.month(), nextDate.day());
        }

        lines << QStringLiteral("SUMMARY:") + escapeIcsText(title);
        if (!descParts.isEmpty())
            lines << QStringLiteral("DESCRIPTION:") + escapeIcsText(descParts.join(QStringLiteral("\n")));
        if (!location.isEmpty())
            lines << QStringLiteral("LOCATION:") + escapeIcsText(location);
        if (!url.isEmpty())
            lines << QStringLiteral("URL:") + url;
        lines << QStringLiteral("END:VEVENT");
        vevents << lines.join(QStringLiteral("\r\n"));
    }

    if (vevents.isEmpty())
        return {};

    QStringList cal;
    cal << QStringLiteral("BEGIN:VCALENDAR");
    cal << QStringLiteral("VERSION:2.0");
    cal << QStringLiteral("PRODID:-//Waypoint//Agentic Calendar Export//EN");
    cal << QStringLiteral("CALSCALE:GREGORIAN");
    if (!calendarName.trimmed().isEmpty())
        cal << QStringLiteral("X-WR-CALNAME:") + escapeIcsText(calendarName.trimmed().left(80));
    cal << vevents;
    cal << QStringLiteral("END:VCALENDAR");
    return cal.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

QVariantMap TaskScratchpad::exportIcs(const QString &chatId, const QString &destinationPathOrDir,
                                      const QString &calendarName) const {
    const QString ics = buildIcs(chatId, calendarName);
    if (ics.isEmpty()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("path"), QString()},
            {QStringLiteral("eventCount"), 0},
            {QStringLiteral("error"), tr("No calendar events with valid YYYY-MM-DD dates to export.")},
        };
    }

    QString dest = destinationPathOrDir.trimmed();
    if (dest.isEmpty()) {
        dest = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (dest.isEmpty())
            dest = QDir::tempPath();
    }

    QString targetPath;
    if (dest.toLower().endsWith(QStringLiteral(".ics"))) {
        targetPath = dest;
        if (!QDir().mkpath(QFileInfo(targetPath).absolutePath())) {
            return {
                {QStringLiteral("ok"), false},
                {QStringLiteral("path"), QString()},
                {QStringLiteral("eventCount"), 0},
                {QStringLiteral("error"), tr("Could not create the calendar export folder.")},
            };
        }
    } else {
        if (!QDir().mkpath(dest)) {
            return {
                {QStringLiteral("ok"), false},
                {QStringLiteral("path"), QString()},
                {QStringLiteral("eventCount"), 0},
                {QStringLiteral("error"), tr("Could not create the calendar export folder.")},
            };
        }
        const QString stamp = QDateTime::currentDateTimeUtc().toUTC().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        targetPath = QDir(dest).filePath(QStringLiteral("waypoint-events-%1.ics").arg(stamp));
    }

    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("path"), QString()},
            {QStringLiteral("eventCount"), 0},
            {QStringLiteral("error"), tr("Could not write the calendar file.")},
        };
    }
    const QByteArray bytes = ics.toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("path"), QString()},
            {QStringLiteral("eventCount"), 0},
            {QStringLiteral("error"), tr("Could not write the calendar file.")},
        };
    }

    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("path"), targetPath},
        {QStringLiteral("eventCount"), eventCount(chatId)},
        {QStringLiteral("error"), QString()},
    };
}

QUrl TaskScratchpad::googleCalendarEventUrl(const QVariantMap &item) const {
    const QString title = item.value(QStringLiteral("title")).toString().trimmed();
    const QVariantMap fields = item.value(QStringLiteral("fields")).toMap();
    int y = 0, mo = 0, d = 0;
    if (title.isEmpty() || !parseIsoDate(fields.value(QStringLiteral("date")).toString(), &y, &mo, &d))
        return {};

    QString datesParam;
    int sh = 0, sm = 0;
    if (parseTimeHm(fields.value(QStringLiteral("startTime")).toString(), &sh, &sm)) {
        const QString startPart = formatIcsDateTime(y, mo, d, sh, sm);
        int eh = 0, em = 0;
        if (parseTimeHm(fields.value(QStringLiteral("endTime")).toString(), &eh, &em)) {
            datesParam = startPart + QLatin1Char('/') + formatIcsDateTime(y, mo, d, eh, em);
        } else {
            const QDateTime endDt = QDateTime(QDate(y, mo, d), QTime(sh, sm)).addSecs(3600);
            datesParam = startPart + QLatin1Char('/') + formatIcsDateTime(
                endDt.date().year(), endDt.date().month(), endDt.date().day(),
                endDt.time().hour(), endDt.time().minute());
        }
    } else {
        const QDate nextDate = QDate(y, mo, d).addDays(1);
        datesParam = formatIcsDate(y, mo, d) + QLatin1Char('/')
            + formatIcsDate(nextDate.year(), nextDate.month(), nextDate.day());
    }

    QUrl url(QStringLiteral("https://calendar.google.com/calendar/render"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("action"), QStringLiteral("TEMPLATE"));
    query.addQueryItem(QStringLiteral("text"), title);
    query.addQueryItem(QStringLiteral("dates"), datesParam);

    QStringList details;
    if (const QString course = fields.value(QStringLiteral("course")).toString(); !course.isEmpty())
        details << QStringLiteral("Course: ") + course;
    QString desc = fields.value(QStringLiteral("description")).toString();
    if (desc.isEmpty())
        desc = fields.value(QStringLiteral("notes")).toString();
    if (!desc.isEmpty())
        details << desc;
    if (const QString srcUrl = sanitizeWebUrl(item.value(QStringLiteral("url")).toString()); !srcUrl.isEmpty())
        details << srcUrl;
    if (!details.isEmpty())
        query.addQueryItem(QStringLiteral("details"), details.join(QStringLiteral("\n")));
    if (const QString loc = fields.value(QStringLiteral("location")).toString(); !loc.isEmpty())
        query.addQueryItem(QStringLiteral("location"), loc);

    url.setQuery(query);
    return url;
}

void TaskScratchpad::reset() {
    m_memoryItems.clear();
    if (m_settings) {
        const QString path = m_settings->fileName();
        m_settings->clear();
        m_settings->sync();
        m_settings.reset();
        if (!path.isEmpty())
            QFile::remove(path);
        m_settings = std::make_unique<QSettings>(path, QSettings::IniFormat);
    }
    emit changed();
}

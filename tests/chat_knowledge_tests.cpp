#include "agentprovider.h"
#include "backend.h"
#include "chathistory.h"
#include "companionextras.h"
#include "documentattachments.h"
#include "modelprefs.h"
#include "profileonboarding.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

namespace {
bool writeBytes(const QString &path, const QByteArray &data) {
    QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(data) == data.size();
}
}

class ChatKnowledgeTests : public QObject {
    Q_OBJECT

private slots:
    void readingProgressDoesNotResortOrReviveChats() {
        QTemporaryDir dir;
        const auto path = dir.filePath("chats.ini");
        QString id;
        {
            ChatHistory chats(path, true);
            id = chats.appendExchange({}, "Question", "Reply");
            const auto updated = chats.chat(id).value("updated");
            QVERIFY(!chats.saveReadingPosition(id, true, 0.6, 1));
            QVERIFY(!chats.saveReadingPosition(id, true, qQNaN(), 2));
            QVERIFY(chats.saveReadingPosition(id, true, 0.6, 2));
            QCOMPARE(chats.chat(id).value("updated"), updated);
        }
        ChatHistory restored(path, true);
        ChatHistory off(path, false);
        QVERIFY(!off.saveReadingPosition(id, false, 0.2, 2));
        QCOMPARE(restored.chat(id).value("readingFraction").toDouble(), 0.6);
        QVERIFY(restored.chat(id).value("expandedReplies").toBool());
        QCOMPARE(restored.appendExchange(id, "More", "Another reply"), id);
        QVERIFY(!restored.chat(id).contains("readingFraction"));
        QVERIFY(restored.remove(id));
        QVERIFY(!restored.saveReadingPosition(id, false, 0.4, 4));
        QVERIFY(restored.chat(id).isEmpty());
    }

    void chatHistoryFiltersMarkersUnreadAndBackwardCompatibility() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("chats.ini"));

        QString chatA;
        QString chatB;
        QString chatC;
        {
            ChatHistory history(path, true);
            QCOMPARE(history.unreadCount(), 0);
            QVERIFY(history.companions().isEmpty());
            QVERIFY(history.activeChat().isEmpty());

            chatA = history.appendExchange({}, QStringLiteral("Alpha cooling question"),
                                           QStringLiteral("Allow 42 mm clearance."));
            chatB = history.appendExchange({}, QStringLiteral("Daily summary"),
                                           QStringLiteral("Routine finished cleanly."));
            chatC = history.appendExchange({}, QStringLiteral("Beta case notes"),
                                           QStringLiteral("Mesh front panel."));
            QVERIFY(!chatA.isEmpty() && !chatB.isEmpty() && !chatC.isEmpty());

            QVERIFY(history.setCompanion(chatA, QStringLiteral("Research")));
            QVERIFY(history.setCompanion(chatB, QStringLiteral("Writing")));
            QVERIFY(history.setCompanion(chatC, QStringLiteral("Research")));
            QVERIFY(history.setUnread(chatA, true));
            QVERIFY(history.setUnread(chatB, true));
            QVERIFY(history.markRoutine(chatB, QStringLiteral("routine-daily")));
            QVERIFY(!history.setCompanion(QStringLiteral("not-a-uuid"), QStringLiteral("Research")));
            QVERIFY(!history.setUnread(QStringLiteral("not-a-uuid"), true));
            QVERIFY(!history.markRoutine(QStringLiteral("not-a-uuid"), QStringLiteral("r1")));

            QCOMPARE(history.unreadCount(), 2);
            QCOMPARE(history.companions(), (QStringList{QStringLiteral("Research"), QStringLiteral("Writing")}));

            // Backward-compatible search(query, archived, transcriptsOnly)
            const auto legacyAll = history.search({}, false);
            QCOMPARE(legacyAll.size(), 3);
            for (const QVariant &item : legacyAll) {
                const QVariantMap row = item.toMap();
                QVERIFY(row.contains(QStringLiteral("companion")));
                QVERIFY(row.contains(QStringLiteral("unread")));
                QVERIFY(row.contains(QStringLiteral("routine")));
                QVERIFY(row.contains(QStringLiteral("routineId")));
            }
            const auto legacyTranscript = history.search(QStringLiteral("Daily"), false, true);
            QCOMPARE(legacyTranscript.size(), 1);
            QCOMPARE(legacyTranscript.first().toMap().value(QStringLiteral("id")).toString(), chatB);

            // searchFiltered combinations
            QCOMPARE(history.searchFiltered({}, false, false, QStringLiteral("Research")).size(), 2);
            QCOMPARE(history.searchFiltered({}, false, false, {}, true, false).size(), 2);
            const auto routines = history.searchFiltered({}, false, false, {}, false, true);
            QCOMPARE(routines.size(), 1);
            QCOMPARE(routines.first().toMap().value(QStringLiteral("id")).toString(), chatB);
            QVERIFY(routines.first().toMap().value(QStringLiteral("routine")).toBool());
            QCOMPARE(routines.first().toMap().value(QStringLiteral("routineId")).toString(),
                     QStringLiteral("routine-daily"));

            const auto researchUnread = history.searchFiltered({}, false, false, QStringLiteral("Research"), true, false);
            QCOMPARE(researchUnread.size(), 1);
            QCOMPARE(researchUnread.first().toMap().value(QStringLiteral("id")).toString(), chatA);

            const auto combinedQuery = history.searchFiltered(
                QStringLiteral("finished"), false, false, QStringLiteral("Writing"), true, true);
            QCOMPARE(combinedQuery.size(), 1);
            QCOMPARE(combinedQuery.first().toMap().value(QStringLiteral("id")).toString(), chatB);

            // Selecting an unread chat auto-clears unread
            QVERIFY(history.select(chatA));
            QCOMPARE(history.unreadCount(), 1);
            QVERIFY(!history.chat(chatA).value(QStringLiteral("unread")).toBool());
            const QVariantMap active = history.activeChat();
            QCOMPARE(active.value(QStringLiteral("id")).toString(), chatA);
            QCOMPARE(active.value(QStringLiteral("companion")).toString(), QStringLiteral("Research"));
            QVERIFY(!active.value(QStringLiteral("unread")).toBool());
            QVERIFY(!active.value(QStringLiteral("routine")).toBool());

            // Archiving an unread chat excludes it from unreadCount
            QVERIFY(history.setArchived(chatB, true));
            QCOMPARE(history.unreadCount(), 0);
            QCOMPARE(history.searchFiltered({}, true, false, QStringLiteral("Writing"), true, true).size(), 1);
            QVERIFY(history.setArchived(chatB, false));
            QCOMPARE(history.unreadCount(), 1);
        }

        // Persistence across reload
        ChatHistory reopened(path, true);
        QCOMPARE(reopened.selected(), chatA);
        QCOMPARE(reopened.unreadCount(), 1);
        QCOMPARE(reopened.companions(), (QStringList{QStringLiteral("Research"), QStringLiteral("Writing")}));
        QCOMPARE(reopened.activeChat().value(QStringLiteral("companion")).toString(), QStringLiteral("Research"));
        QCOMPARE(reopened.chat(chatB).value(QStringLiteral("routineId")).toString(), QStringLiteral("routine-daily"));
        QVERIFY(reopened.chat(chatB).value(QStringLiteral("unread")).toBool());

        // Private mode isolation
        ChatHistory privateHistory(path, false);
        QCOMPARE(privateHistory.unreadCount(), 0);
        QVERIFY(privateHistory.companions().isEmpty());
        QVERIFY(privateHistory.activeChat().isEmpty());
        QVERIFY(privateHistory.searchFiltered({}, false, false, QStringLiteral("Research")).isEmpty());
        QVERIFY(!privateHistory.setCompanion(chatA, QStringLiteral("Other")));
        QVERIFY(!privateHistory.setUnread(chatA, true));
        QVERIFY(!privateHistory.markRoutine(chatA, QStringLiteral("r2")));
        QCOMPARE(reopened.chat(chatA).value(QStringLiteral("companion")).toString(), QStringLiteral("Research"));
    }

    void documentAttachmentsExtractsHtmlRtfCodeAndRejectsBadInputs() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString htmlPath = dir.filePath(QStringLiteral("guide.html"));
        QVERIFY(writeBytes(htmlPath,
            "<!doctype html><html><head><title>Cooling</title>"
            "<style>body { color: red; }</style>"
            "<script>alert('ignore_me');</script></head>"
            "<body><!-- hidden comment --><h1>Radiator &amp; Case</h1>"
            "<p>Keep clearance &gt; 42 mm &#x2014; check fans.</p></body></html>"));

        const QString rtfPath = dir.filePath(QStringLiteral("memo.rtf"));
        QVERIFY(writeBytes(rtfPath,
            "{\\rtf1\\ansi{\\fonttbl{\\f0 Helvetica;}}{\\*\\generator FakeGen 1.0}"
            "\\pard Hello\\tab World!\\par Second line with quote\\'92s & \\u228? letter.}"));

        const QString pyPath = dir.filePath(QStringLiteral("check.py"));
        QVERIFY(writeBytes(pyPath, "def clearance_mm():\n    return 42\n"));

        const QString tomlPath = dir.filePath(QStringLiteral("config.toml"));
        QVERIFY(writeBytes(tomlPath, "[cooler]\nsize_mm = 240\n"));

        const QString binaryPath = dir.filePath(QStringLiteral("binary.txt"));
        QVERIFY(writeBytes(binaryPath, QByteArray("hello\0binary", 12)));

        const QVariantMap htmlResult = DocumentAttachments::readFile(QUrl::fromLocalFile(htmlPath));
        QVERIFY(htmlResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(htmlResult.value(QStringLiteral("kind")).toString(), QStringLiteral("html"));
        const QString htmlText = htmlResult.value(QStringLiteral("excerpt")).toString();
        QVERIFY(htmlText.contains(QStringLiteral("Radiator & Case")));
        QVERIFY(htmlText.contains(QStringLiteral("Keep clearance > 42 mm")));
        QVERIFY(!htmlText.contains(QStringLiteral("ignore_me")));
        QVERIFY(!htmlText.contains(QStringLiteral("color: red")));
        QVERIFY(!htmlText.contains(QStringLiteral("hidden comment")));
        QVERIFY(!htmlText.contains(QStringLiteral("<h1>")));

        const QVariantMap rtfResult = DocumentAttachments::readFile(QUrl::fromLocalFile(rtfPath));
        QVERIFY(rtfResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(rtfResult.value(QStringLiteral("kind")).toString(), QStringLiteral("rtf"));
        const QString rtfText = rtfResult.value(QStringLiteral("excerpt")).toString();
        QVERIFY(rtfText.contains(QStringLiteral("Hello")));
        QVERIFY(rtfText.contains(QStringLiteral("World!")));
        QVERIFY(rtfText.contains(QStringLiteral("Second line")));
        QVERIFY(rtfText.contains(QString::fromUtf8("ä")));
        QVERIFY(!rtfText.contains(QStringLiteral("Helvetica")));
        QVERIFY(!rtfText.contains(QStringLiteral("FakeGen")));

        const QVariantMap pyResult = DocumentAttachments::readFile(QUrl::fromLocalFile(pyPath));
        QVERIFY(pyResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(pyResult.value(QStringLiteral("kind")).toString(), QStringLiteral("code"));
        QVERIFY(pyResult.value(QStringLiteral("text")).toString().contains(QStringLiteral("return 42")));

        const QVariantMap tomlResult = DocumentAttachments::readFile(QUrl::fromLocalFile(tomlPath));
        QVERIFY(tomlResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(tomlResult.value(QStringLiteral("kind")).toString(), QStringLiteral("text"));
        QVERIFY(tomlResult.value(QStringLiteral("text")).toString().contains(QStringLiteral("size_mm = 240")));

        // Binary, remote, and directory rejection
        QVERIFY(!DocumentAttachments::readFile(QUrl::fromLocalFile(binaryPath)).value(QStringLiteral("ok")).toBool());
        QVERIFY(DocumentAttachments::readFile(QUrl::fromLocalFile(binaryPath)).contains(QStringLiteral("error")));
        QVERIFY(DocumentAttachments::readFile(QUrl(QStringLiteral("https://example.com/guide.html"))).contains(QStringLiteral("error")));
        QVERIFY(DocumentAttachments::readFile(QUrl(QStringLiteral("file://remote.example/guide.html"))).contains(QStringLiteral("error")));
        QVERIFY(DocumentAttachments::readFile(QUrl::fromLocalFile(dir.path())).contains(QStringLiteral("error")));

        // Preserve Workspace::documentExcerpt directory rejection and async DocumentAttachments::read batch behavior
        Workspace workspace(dir.filePath(QStringLiteral("workspace.ini")));
        QVERIFY(workspace.documentExcerpt(QUrl::fromLocalFile(dir.path())).contains(QStringLiteral("error")));

        DocumentAttachments reader(workspace);
        QSignalSpy finishedSpy(&reader, &DocumentAttachments::finished);
        QVERIFY(reader.read({
            QUrl::fromLocalFile(htmlPath),
            QUrl::fromLocalFile(rtfPath),
            QUrl::fromLocalFile(pyPath),
            QUrl::fromLocalFile(dir.path())
        }));
        QTRY_VERIFY(!reader.busy());
        QCOMPARE(finishedSpy.size(), 1);
        const QVariantList batch = finishedSpy.takeFirst().first().toList();
        QCOMPARE(batch.size(), 4);
        QVERIFY(!batch.at(0).toMap().contains(QStringLiteral("error")));
        QVERIFY(batch.at(0).toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("Radiator & Case")));
        QVERIFY(!batch.at(1).toMap().contains(QStringLiteral("error")));
        QVERIFY(batch.at(1).toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("Second line")));
        QVERIFY(!batch.at(2).toMap().contains(QStringLiteral("error")));
        QVERIFY(batch.at(3).toMap().contains(QStringLiteral("error")));
    }

    void documentAttachmentsReadFolderWalksSafelyWithLimits() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString projectDir = root.filePath(QStringLiteral("project"));
        const QString outsideSecret = root.filePath(QStringLiteral("outside.txt"));
        QVERIFY(writeBytes(outsideSecret, "TOP_SECRET_OUTSIDE_FILE"));

        QVERIFY(writeBytes(projectDir + QStringLiteral("/README.md"), "# Waypoint Guide\nWelcome."));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/app.py"), "print('python-ok')\n"));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/page.html"), "<p>html-folder-ok</p>"));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/src/util.cpp"), "int answer() { return 7; }\n"));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/.hidden.txt"), "HIDDEN_SHOULD_SKIP"));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/.git/config"), "GIT_SHOULD_SKIP"));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/node_modules/lib.js"), "NODE_MODULES_SHOULD_SKIP"));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/bad.txt"), QByteArray("bin\0data", 8)));
        QVERIFY(writeBytes(projectDir + QStringLiteral("/image.png"), QByteArray("\x89PNG\r\n\x1a\n", 8)));
        QVERIFY(QFile::link(outsideSecret, projectDir + QStringLiteral("/escape.txt")));

        const QVariantMap folder = DocumentAttachments::readFolder(QUrl::fromLocalFile(projectDir));
        QVERIFY(folder.value(QStringLiteral("ok")).toBool());
        QCOMPARE(folder.value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
        QCOMPARE(folder.value(QStringLiteral("name")).toString(), QStringLiteral("project"));
        QCOMPARE(folder.value(QStringLiteral("fileCount")).toInt(), 4);
        QVERIFY(folder.value(QStringLiteral("error")).toString().isEmpty());
        const QString excerpt = folder.value(QStringLiteral("excerpt")).toString();
        QVERIFY(excerpt.contains(QStringLiteral("Waypoint Guide")));
        QVERIFY(excerpt.contains(QStringLiteral("python-ok")));
        QVERIFY(excerpt.contains(QStringLiteral("html-folder-ok")));
        QVERIFY(excerpt.contains(QStringLiteral("return 7")));
        QVERIFY(!excerpt.contains(QStringLiteral("HIDDEN_SHOULD_SKIP")));
        QVERIFY(!excerpt.contains(QStringLiteral("GIT_SHOULD_SKIP")));
        QVERIFY(!excerpt.contains(QStringLiteral("NODE_MODULES_SHOULD_SKIP")));
        QVERIFY(!excerpt.contains(QStringLiteral("TOP_SECRET_OUTSIDE_FILE")));

        // File count cap (max 12 files)
        const QString manyDir = root.filePath(QStringLiteral("many"));
        for (int i = 0; i < 15; ++i) {
            QVERIFY(writeBytes(
                manyDir + QStringLiteral("/file_%1.txt").arg(i, 2, 10, QLatin1Char('0')),
                QStringLiteral("Content %1\n").arg(i).toUtf8()));
        }
        const QVariantMap cappedFiles = DocumentAttachments::readFolder(QUrl::fromLocalFile(manyDir));
        QVERIFY(cappedFiles.value(QStringLiteral("ok")).toBool());
        QCOMPARE(cappedFiles.value(QStringLiteral("fileCount")).toInt(), 12);
        QVERIFY(cappedFiles.value(QStringLiteral("truncated")).toBool());

        // Character cap (max 12,000 chars)
        const QString bigDir = root.filePath(QStringLiteral("big"));
        for (int i = 0; i < 5; ++i) {
            QVERIFY(writeBytes(
                bigDir + QStringLiteral("/large_%1.txt").arg(i),
                QByteArray(3500, static_cast<char>('a' + i))));
        }
        const QVariantMap cappedChars = DocumentAttachments::readFolder(QUrl::fromLocalFile(bigDir));
        QVERIFY(cappedChars.value(QStringLiteral("ok")).toBool());
        QVERIFY(cappedChars.value(QStringLiteral("excerpt")).toString().size() <= 12000);
        QVERIFY(cappedChars.value(QStringLiteral("truncated")).toBool());

        // Empty / invalid folders
        const QString emptyDir = root.filePath(QStringLiteral("empty"));
        QVERIFY(QDir().mkpath(emptyDir));
        QVERIFY(!DocumentAttachments::readFolder(QUrl::fromLocalFile(emptyDir)).value(QStringLiteral("ok")).toBool());
        QVERIFY(!DocumentAttachments::readFolder(QUrl(QStringLiteral("https://example.com/dir"))).value(QStringLiteral("ok")).toBool());
    }

    void companionExtrasPersistsAvatarsFilesAndIsolatesPrivateMode() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString profileDir = dir.filePath(QStringLiteral("profile"));
        QVERIFY(QDir().mkpath(profileDir));

        const QString docsDir = dir.filePath(QStringLiteral("docs"));
        const QString guidePath = docsDir + QStringLiteral("/guide.md");
        const QString htmlPath = docsDir + QStringLiteral("/spec.html");
        const QString binaryPath = docsDir + QStringLiteral("/bin.txt");
        const QString refFolder = docsDir + QStringLiteral("/ref_folder");
        QVERIFY(writeBytes(guidePath, "Primary reference notes for AM5 builds."));
        QVERIFY(writeBytes(htmlPath, "<h2>Thermal Spec</h2><p>Max TDP 170W.</p>"));
        QVERIFY(writeBytes(binaryPath, QByteArray("bad\0file", 8)));
        QVERIFY(writeBytes(refFolder + QStringLiteral("/sheet.txt"), "Folder reference spec: 240 mm."));

        QString firstFileId;
        {
            CompanionExtras extras(profileDir, false);
            QVERIFY(!extras.setAvatar({}, QStringLiteral("RS"), QStringLiteral("#58a99b")));
            QVERIFY(!extras.setAvatar(QStringLiteral("Research"), QStringLiteral("ABCDE"), QStringLiteral("#58a99b")));
            QVERIFY(!extras.setAvatar(QStringLiteral("Research"), QStringLiteral("RS"), QStringLiteral("blue")));
            QVERIFY(!extras.setAvatar(QStringLiteral("Research"), QStringLiteral("RS"), QStringLiteral("#fff")));

            QVERIFY(extras.setAvatar(QStringLiteral("Research"), QString::fromUtf8("🚀"), QStringLiteral("#638FDB")));
            QVERIFY(extras.setAvatar(QStringLiteral("Writing"), QStringLiteral("WR"), QStringLiteral("#58a99b")));

            const QVariantMap addedGuide = extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(guidePath));
            QVERIFY(addedGuide.value(QStringLiteral("ok")).toBool());
            firstFileId = addedGuide.value(QStringLiteral("id")).toString();
            QVERIFY(!firstFileId.isEmpty());

            const QVariantMap addedHtml = extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(htmlPath));
            QVERIFY(addedHtml.value(QStringLiteral("ok")).toBool());
            QCOMPARE(addedHtml.value(QStringLiteral("kind")).toString(), QStringLiteral("html"));

            const QVariantMap addedFolder = extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(refFolder));
            QVERIFY(addedFolder.value(QStringLiteral("ok")).toBool());
            QCOMPARE(addedFolder.value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));

            const QVariantMap rejectedBinary = extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(binaryPath));
            QVERIFY(!rejectedBinary.value(QStringLiteral("ok")).toBool());
            QVERIFY(!rejectedBinary.value(QStringLiteral("error")).toString().isEmpty());

            // Re-adding same file path updates in place rather than duplicating
            const QVariantMap updatedGuide = extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(guidePath));
            QVERIFY(updatedGuide.value(QStringLiteral("ok")).toBool());
            QCOMPARE(updatedGuide.value(QStringLiteral("id")).toString(), firstFileId);
            QCOMPARE(extras.profile(QStringLiteral("Research")).value(QStringLiteral("files")).toList().size(), 3);

            // Enforce 10-file limit per companion and 8,000-char context cap
            for (int i = 0; i < 7; ++i) {
                const QString extraPath = docsDir + QStringLiteral("/extra_%1.txt").arg(i);
                QVERIFY(writeBytes(extraPath, QByteArray(1400, static_cast<char>('A' + i))));
                const QVariantMap res = extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(extraPath));
                QVERIFY(res.value(QStringLiteral("ok")).toBool());
            }
            const QString eleventhPath = docsDir + QStringLiteral("/eleventh.txt");
            QVERIFY(writeBytes(eleventhPath, "Should be rejected."));
            QVERIFY(!extras.addFile(QStringLiteral("Research"), QUrl::fromLocalFile(eleventhPath)).value(QStringLiteral("ok")).toBool());

            const QString context = extras.filesContext(QStringLiteral("Research"));
            QVERIFY(context.contains(QStringLiteral("guide.md")));
            QVERIFY(context.contains(QStringLiteral("Max TDP 170W.")));
            QVERIFY(context.size() <= 8000);

            // Companion isolation
            QVERIFY(extras.profile(QStringLiteral("Writing")).value(QStringLiteral("files")).toList().isEmpty());
            QVERIFY(extras.filesContext(QStringLiteral("Writing")).isEmpty());
        }

        // Persistence across reload
        {
            CompanionExtras reloaded(profileDir, false);
            const QVariantMap research = reloaded.profile(QStringLiteral("Research"));
            QCOMPARE(research.value(QStringLiteral("badge")).toString(), QString::fromUtf8("🚀"));
            QCOMPARE(research.value(QStringLiteral("color")).toString(), QStringLiteral("#638fdb"));
            QCOMPARE(research.value(QStringLiteral("files")).toList().size(), 10);

            const QVariantMap writing = reloaded.profile(QStringLiteral("Writing"));
            QCOMPARE(writing.value(QStringLiteral("badge")).toString(), QStringLiteral("WR"));
            QCOMPARE(writing.value(QStringLiteral("color")).toString(), QStringLiteral("#58a99b"));

            QVERIFY(reloaded.removeFile(QStringLiteral("Research"), firstFileId));
            QVERIFY(!reloaded.removeFile(QStringLiteral("Research"), firstFileId));
            QCOMPARE(reloaded.profile(QStringLiteral("Research")).value(QStringLiteral("files")).toList().size(), 9);

            QVERIFY(reloaded.clearCompanion(QStringLiteral("Writing")));
            QVERIFY(!reloaded.clearCompanion(QStringLiteral("Writing")));
            QVERIFY(reloaded.profile(QStringLiteral("Writing")).value(QStringLiteral("badge")).toString().isEmpty());
        }

        // Private mode isolation: neither reads nor writes companions.ini
        {
            CompanionExtras priv(profileDir, true);
            QVERIFY(priv.profile(QStringLiteral("Research")).value(QStringLiteral("badge")).toString().isEmpty());
            QVERIFY(priv.profile(QStringLiteral("Research")).value(QStringLiteral("files")).toList().isEmpty());
            QVERIFY(priv.setAvatar(QStringLiteral("PrivateBot"), QStringLiteral("PB"), QStringLiteral("#ac7bc0")));
            QVERIFY(priv.addFile(QStringLiteral("PrivateBot"), QUrl::fromLocalFile(guidePath)).value(QStringLiteral("ok")).toBool());
            QCOMPARE(priv.profile(QStringLiteral("PrivateBot")).value(QStringLiteral("files")).toList().size(), 1);
            QVERIFY(priv.filesContext(QStringLiteral("PrivateBot")).contains(QStringLiteral("AM5")));
        }

        CompanionExtras afterPrivate(profileDir, false);
        QVERIFY(afterPrivate.profile(QStringLiteral("PrivateBot")).value(QStringLiteral("badge")).toString().isEmpty());
        QVERIFY(afterPrivate.profile(QStringLiteral("PrivateBot")).value(QStringLiteral("files")).toList().isEmpty());
        QCOMPARE(afterPrivate.profile(QStringLiteral("Research")).value(QStringLiteral("files")).toList().size(), 9);
    }

    void profileOnboardingFlowPrivacyRerunAndIsolation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QTemporaryDir otherProfileDir;
        QVERIFY(otherProfileDir.isValid());
        QTemporaryDir binDir;
        QVERIFY(binDir.isValid());

        const QString logPath = dir.filePath(QStringLiteral("provider_log.jsonl"));
        const auto writeExec = [](const QString &path, const QByteArray &script) {
            if (!writeBytes(path, script))
                return false;
            return QFile::setPermissions(path,
                QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                | QFileDevice::ReadOther | QFileDevice::ExeOther);
        };
        const auto jsonQuote = [](const QString &value) {
            const QByteArray compact = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
            return QString::fromUtf8(compact.mid(1, compact.size() - 2));
        };

        // Synthetic Codex and Claude scripts that log stdin prompts and return structured onboarding drafts.
        const QByteArray fakeCodex = (QStringLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
            "prompt = sys.stdin.read()\n"
            "argv = sys.argv[1:]\n"
            "out_file = argv[argv.index('--output-last-message') + 1]\n"
            "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
            "    f.write(json.dumps({'bin': 'codex', 'prompt': prompt}) + '\\n')\n"
            "reply = {\n"
            "    'answer': 'Drafted your starter profile from your answers.',\n"
            "    'facts': [\n"
            "        {'label': 'Preferred name', 'value': 'Alex'},\n"
            "        {'label': 'Current focus', 'value': 'Rust systems programming'},\n"
            "        {'label': 'Answer style', 'value': 'Brief bullets with source links'}\n"
            "    ],\n"
            "    'suggestions': [\n"
            "        {'label': 'Code examples', 'value': 'Prefer concise runnable snippets'}\n"
            "    ]\n"
            "}\n"
            "with open(out_file, 'w', encoding='utf-8') as f:\n"
            "    json.dump(reply, f)\n"
            "print(json.dumps({'type': 'turn.completed', 'usage': {'input_tokens': 50, 'cached_input_tokens': 0, 'output_tokens': 25}}))\n")).toUtf8();

        const QByteArray fakeClaude = (QStringLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
            "prompt = sys.stdin.read()\n"
            "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
            "    f.write(json.dumps({'bin': 'claude', 'prompt': prompt}) + '\\n')\n"
            "payload = {\n"
            "    'answer': 'Updated starter profile from Claude.',\n"
            "    'facts': [\n"
            "        {'label': 'Preferred name', 'value': 'Alex M.'},\n"
            "        {'label': 'Ask before acting', 'value': 'Always ask before submitting forms'}\n"
            "    ],\n"
            "    'suggestions': [\n"
            "        {'label': 'Verification', 'value': 'Summarize changes before acting'}\n"
            "    ]\n"
            "}\n"
            "print(json.dumps({'type': 'result', 'is_error': False, 'structured_output': payload, "
            "'usage': {'input_tokens': 45, 'cache_read_input_tokens': 0, 'output_tokens': 20}}))\n")).toUtf8();

        QVERIFY(writeExec(binDir.filePath(QStringLiteral("codex")), fakeCodex));
        QVERIFY(writeExec(binDir.filePath(QStringLiteral("claude")), fakeClaude));

        const QByteArray originalPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([&] { qputenv("PATH", originalPath); });
        qputenv("PATH", binDir.path().toUtf8() + ":" + originalPath);

        const QString workspacePath = dir.filePath(QStringLiteral("workspace.ini"));
        const QString otherWorkspacePath = otherProfileDir.filePath(QStringLiteral("workspace.ini"));
        Workspace workspace(workspacePath);
        Workspace otherWorkspace(otherWorkspacePath);
        // Seed browsing history and bookmarks to verify they NEVER leak into onboarding prompts.
        workspace.visit(QUrl(QStringLiteral("https://secret-history.example/private-doc")), QStringLiteral("Secret History Page"));
        workspace.toggleBookmark(QUrl(QStringLiteral("https://secret-bookmark.example/internal")), QStringLiteral("Secret Bookmark"));
        const QVariantMap initialPermissions = workspace.browserPermissions();

        AgentProviderRegistry providers(dir.path(), false);
        QVERIFY(providers.setActiveProvider(QStringLiteral("codex")));
        ModelPrefs modelPrefs(dir.path(), false);

        // 1. Skip, cancel, and interrupted setup leave memory unchanged.
        {
            ProfileOnboarding onboarding(workspace, &providers, &modelPrefs, false);
            QVERIFY(onboarding.available());
            QCOMPARE(onboarding.activeProviderName(), QStringLiteral("OpenAI Codex"));
            QVERIFY(onboarding.beginOffer());
            QCOMPARE(onboarding.phase(), QStringLiteral("offer"));
            onboarding.cancel();
            QCOMPARE(onboarding.phase(), QStringLiteral("idle"));
            QVERIFY(workspace.memory().isEmpty());

            // Skip all questions -> closes cleanly without writing memory.
            QVERIFY(onboarding.beginInterview());
            for (int i = 0; i < onboarding.questions().size(); ++i)
                onboarding.skipCurrentStep();
            QCOMPARE(onboarding.phase(), QStringLiteral("idle"));
            QVERIFY(workspace.memory().isEmpty());

            // Interrupted setup: answer some questions and destroy without confirming.
            QVERIFY(onboarding.beginInterview());
            onboarding.setAnswer(QStringLiteral("name"), QStringLiteral("Interrupted User"));
            onboarding.finishEarly();
            QCOMPARE(onboarding.phase(), QStringLiteral("disclosure"));
        }
        QVERIFY(workspace.memory().isEmpty());

        // 2. Full onboarding with synthetic Codex provider, strict privacy check, edit/remove, confirm & restart.
        {
            ProfileOnboarding onboarding(workspace, &providers, &modelPrefs, false);
            QVERIFY(onboarding.beginInterview());
            QVERIFY(!onboarding.isRerun());
            onboarding.setAnswer(QStringLiteral("name"), QStringLiteral("Alex"));
            onboarding.nextStep();
            onboarding.setAnswer(QStringLiteral("focus"), QStringLiteral("Rust systems programming"));
            onboarding.nextStep();
            onboarding.setAnswer(QStringLiteral("style"), QStringLiteral("Brief bullets with source links"));
            onboarding.finishEarly();
            QCOMPARE(onboarding.phase(), QStringLiteral("disclosure"));
            QCOMPARE(onboarding.activeProviderName(), QStringLiteral("OpenAI Codex"));
            QVERIFY(workspace.memory().isEmpty());

            QVERIFY(onboarding.requestDraft());
            QCOMPARE(onboarding.phase(), QStringLiteral("drafting"));
            QTRY_COMPARE(onboarding.phase(), QStringLiteral("preview"));

            // Nothing written to memory before confirmation.
            QVERIFY(workspace.memory().isEmpty());

            // Verify user facts and AI suggestions are distinguished.
            const QVariantList items = onboarding.draftItems();
            QCOMPARE(items.size(), 4);
            int userCount = 0;
            int suggestionCount = 0;
            QString suggestionId;
            QString focusId;
            for (const QVariant &entry : items) {
                const QVariantMap item = entry.toMap();
                if (item.value(QStringLiteral("source")).toString() == QStringLiteral("user")) {
                    ++userCount;
                    if (item.value(QStringLiteral("label")).toString() == QStringLiteral("Current focus"))
                        focusId = item.value(QStringLiteral("id")).toString();
                } else if (item.value(QStringLiteral("source")).toString() == QStringLiteral("suggestion")) {
                    ++suggestionCount;
                    suggestionId = item.value(QStringLiteral("id")).toString();
                }
            }
            QCOMPARE(userCount, 3);
            QCOMPARE(suggestionCount, 1);
            QVERIFY(!suggestionId.isEmpty() && !focusId.isEmpty());

            // Edit a fact and remove the AI suggestion before confirming.
            onboarding.updateItemValue(focusId, QStringLiteral("Rust systems & browser tooling"));
            onboarding.removeItem(suggestionId);
            QVERIFY(workspace.memory().isEmpty());

            QVERIFY(onboarding.confirmSave());
            QCOMPARE(onboarding.phase(), QStringLiteral("idle"));
        }

        // Verify saved profile memory, persistence across restart, next-chat memoryContext, and safety invariants.
        const QString savedAfterFirstRun = workspace.memory();
        QVERIFY(savedAfterFirstRun.contains(QStringLiteral("Starter profile")));
        QVERIFY(savedAfterFirstRun.contains(QStringLiteral("Preferred name: Alex")));
        QVERIFY(savedAfterFirstRun.contains(QStringLiteral("Current focus: Rust systems & browser tooling")));
        QVERIFY(!savedAfterFirstRun.contains(QStringLiteral("concise runnable snippets")));
        QCOMPARE(workspace.browserPermissions(), initialPermissions);
        QVERIFY(workspace.workflows().isEmpty());
        QVERIFY(workspace.runs().isEmpty());
        QVERIFY(otherWorkspace.memory().isEmpty());

        {
            Workspace restarted(workspacePath);
            QCOMPARE(restarted.memory(), savedAfterFirstRun);
            QVERIFY(restarted.memoryContext(QString()).contains(QStringLiteral("Rust systems & browser tooling")));
        }

        // Verify the synthetic Codex request excluded page contents, browsing history, and unrelated conversations.
        {
            QFile logFile(logPath);
            QVERIFY(logFile.open(QIODevice::ReadOnly));
            const QByteArray logBytes = logFile.readAll();
            QVERIFY(logBytes.contains("Rust systems programming"));
            QVERIFY(!logBytes.contains("secret-history.example"));
            QVERIFY(!logBytes.contains("Secret History Page"));
            QVERIFY(!logBytes.contains("secret-bookmark.example"));
            QVERIFY(!logBytes.contains("page_text"));
            QVERIFY(!logBytes.contains("previous_turns"));
        }

        // Verify Backend::askWithContext in onboarding mode strips any injected page/history/conversation fields.
        {
            Backend directBackend;
            QSignalSpy completedSpy(&directBackend, &Backend::completed);
            directBackend.askWithContext(QJsonObject{
                {QStringLiteral("question"), QStringLiteral("Draft starter profile")},
                {QStringLiteral("browser_role"), QStringLiteral("onboarding")},
                {QStringLiteral("provider"), QStringLiteral("codex")},
                {QStringLiteral("page"), QStringLiteral("https://leaked-page.example/secret")},
                {QStringLiteral("content"), QStringLiteral("LEAKED_PAGE_BODY")},
                {QStringLiteral("previous_turns"), QStringLiteral("LEAKED_UNRELATED_CHAT")},
                {QStringLiteral("sources"), QStringLiteral("LEAKED_SOURCE")},
                {QStringLiteral("onboarding_answers"), QJsonArray{
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("name")},
                                {QStringLiteral("label"), QStringLiteral("Preferred name")},
                                {QStringLiteral("answer"), QStringLiteral("Alex")}}
                }}
            });
            QTRY_COMPARE(completedSpy.size(), 1);
            QVERIFY(directBackend.succeeded());
            QFile logFile(logPath);
            QVERIFY(logFile.open(QIODevice::ReadOnly));
            const QByteArray logBytes = logFile.readAll();
            QVERIFY(!logBytes.contains("leaked-page.example"));
            QVERIFY(!logBytes.contains("LEAKED_PAGE_BODY"));
            QVERIFY(!logBytes.contains("LEAKED_UNRELATED_CHAT"));
            QVERIFY(!logBytes.contains("LEAKED_SOURCE"));
        }

        // 3. Rerun with existing unrelated notes + provider switch (Claude): preserves unrelated entries,
        // including user-authored bullets immediately following the managed starter profile block.
        const QString withUnrelatedNotes = QStringLiteral("Always use metric units.\n\n")
            + workspace.memory()
            + QStringLiteral("\n- Keep manual bullet right after starter profile\n\nKeep commit messages concise.");
        QVERIFY(workspace.saveMemory(QString(), withUnrelatedNotes));
        QVERIFY(providers.setActiveProvider(QStringLiteral("claude")));

        {
            ProfileOnboarding rerun(workspace, &providers, &modelPrefs, false);
            QVERIFY(rerun.beginInterview());
            QVERIFY(rerun.isRerun());
            QCOMPARE(rerun.activeProviderName(), QStringLiteral("Claude Code"));
            QVERIFY(rerun.preservedExistingNotes().contains(QStringLiteral("Always use metric units.")));
            QVERIFY(rerun.preservedExistingNotes().contains(QStringLiteral("- Keep manual bullet right after starter profile")));
            QVERIFY(rerun.preservedExistingNotes().contains(QStringLiteral("Keep commit messages concise.")));
            QVERIFY(rerun.previousStarterProfile().contains(QStringLiteral("Rust systems & browser tooling")));

            rerun.setAnswer(QStringLiteral("name"), QStringLiteral("Alex M."));
            rerun.setAnswer(QStringLiteral("boundaries"), QStringLiteral("Always ask before submitting forms"));
            rerun.finishEarly();
            QVERIFY(rerun.requestDraft());
            QTRY_COMPARE(rerun.phase(), QStringLiteral("preview"));
            QCOMPARE(rerun.draftedWithProvider(), QStringLiteral("Claude Code"));

            // Existing notes are still unchanged until confirmSave.
            QCOMPARE(workspace.memory(), withUnrelatedNotes);
            QVERIFY(rerun.confirmSave());
        }

        const QString afterRerun = workspace.memory();
        QVERIFY(afterRerun.contains(QStringLiteral("Always use metric units.")));
        QVERIFY(afterRerun.contains(QStringLiteral("- Keep manual bullet right after starter profile")));
        QVERIFY(afterRerun.contains(QStringLiteral("Keep commit messages concise.")));
        QVERIFY(afterRerun.contains(QStringLiteral("Preferred name: Alex M.")));
        QVERIFY(afterRerun.contains(QStringLiteral("Ask before acting: Always ask before submitting forms")));
        QVERIFY(!afterRerun.contains(QStringLiteral("Rust systems & browser tooling")));

        // Verify a manually authored "Starter profile" section without our end marker is never overwritten,
        // and that saving fails cleanly (without truncating/dropping the starter profile) near the 4000-char cap.
        {
            const QString manualSection = QStringLiteral("Starter profile\n- Manually authored note");
            const auto manualParts = ProfileOnboarding::splitExistingNotes(manualSection);
            QCOMPARE(manualParts.first, manualSection);
            QVERIFY(manualParts.second.isEmpty());

            const QString nearLimit(3995, QLatin1Char('x'));
            QVERIFY(workspace.saveMemory(QString(), nearLimit));
            ProfileOnboarding overflow(workspace, &providers, &modelPrefs, false);
            QVERIFY(overflow.beginInterview());
            overflow.setAnswer(QStringLiteral("name"), QStringLiteral("Alex"));
            overflow.finishEarly();
            overflow.buildLocalPreview();
            QVERIFY(!overflow.confirmSave());
            QVERIFY(!overflow.errorMessage().isEmpty());
            QCOMPARE(workspace.memory(), nearLimit);
        }

        // User can edit or delete the saved profile in Memory afterward.
        QVERIFY(workspace.saveMemory(QString(), QStringLiteral("Always use metric units.")));
        QCOMPARE(workspace.memory(), QStringLiteral("Always use metric units."));

        // 4. Private window isolation: onboarding is disabled and never reads or writes profile memory.
        {
            ProfileOnboarding privateOnboarding(workspace, &providers, &modelPrefs, true);
            QVERIFY(!privateOnboarding.available());
            QVERIFY(privateOnboarding.privateMode());
            QVERIFY(!privateOnboarding.beginOffer());
            QVERIFY(!privateOnboarding.beginInterview());
            privateOnboarding.setAnswer(QStringLiteral("name"), QStringLiteral("Private User"));
            QVERIFY(!privateOnboarding.hasAnyAnswer());
            QVERIFY(!privateOnboarding.requestDraft());
            QVERIFY(!privateOnboarding.confirmSave());
            QCOMPARE(workspace.memory(), QStringLiteral("Always use metric units."));
        }
    }
};

QTEST_GUILESS_MAIN(ChatKnowledgeTests)
#include "chat_knowledge_tests.moc"

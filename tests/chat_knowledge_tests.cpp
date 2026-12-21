#include "chathistory.h"
#include "companionextras.h"
#include "documentattachments.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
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
};

QTEST_GUILESS_MAIN(ChatKnowledgeTests)
#include "chat_knowledge_tests.moc"

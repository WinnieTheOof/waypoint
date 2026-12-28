// Waypoint browser and AI companion.

#include <QGuiApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QLockFile>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>

#include "agentprovider.h"
#include "backend.h"
#include "browserimport.h"
#include "browsersettings.h"
#include "chathistory.h"
#include "codexcatalog.h"
#include "companionextras.h"
#include "contentblocker.h"
#include "documentattachments.h"
#include "extensionregistry.h"
#include "libraryprojects.h"
#include "mcpclient.h"
#include "modelprefs.h"
#include "filepicker.h"
#include "profileonboarding.h"
#include "researchgroup.h"
#include "routinescheduler.h"
#include "sitedatamanager.h"
#include "tablifecycle.h"
#include "taskscratchpad.h"
#include "meetings.h"
#include "meetingcalendar.h"
#include "teammemory.h"
#include "theme.h"
#include "externallinks.h"
#include "translator.h"
#include "workspace.h"
#include "workspacecontext.h"
#ifdef Q_OS_MACOS
#include "mac/menubar.h"
#endif

namespace {
class WindowLauncher : public QObject {
    Q_OBJECT

public:
    explicit WindowLauncher(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE bool openWindow(const QString &address, bool privateWindow) {
        const QUrl url(address.trimmed());
        if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
            || url.host().isEmpty()) {
            return false;
        }
        QStringList args;
        if (privateWindow)
            args << QStringLiteral("--private");
        args << url.toString(QUrl::FullyEncoded);
        emit windowLaunchRequested(args);
        if (m_dryRun)
            return true;
        return QProcess::startDetached(QCoreApplication::applicationFilePath(), args);
    }

    Q_INVOKABLE bool openPrivateWindow() {
        const QStringList args{QStringLiteral("--private")};
        emit windowLaunchRequested(args);
        if (m_dryRun)
            return true;
        return QProcess::startDetached(QCoreApplication::applicationFilePath(), args);
    }

    void setDryRun(bool dryRun) { m_dryRun = dryRun; }

signals:
    void windowLaunchRequested(const QStringList &arguments);

private:
    bool m_dryRun = false;
};
}

int main(int argc, char *argv[]) {
    QtWebEngineQuick::initialize();
    qmlRegisterType<Backend>("Waypoint.Native", 1, 0, "CodexBackend");
    QGuiApplication app(argc, argv);
#ifdef Q_OS_MACOS
    ExternalLinks links;
    app.installEventFilter(&links);
#endif
    app.setApplicationName("waypoint");
    app.setApplicationVersion("0.11.2");

    QCommandLineParser arguments;
    arguments.setApplicationDescription("Waypoint web browser and AI companion");
    arguments.addHelpOption();
    arguments.addVersionOption();
    const QCommandLineOption privateOption("private", "Open without saving browser history or session.");
    const QCommandLineOption profileOption("profile", "Use a separate local browser profile.", "name", "default");
    arguments.addOption(privateOption);
    arguments.addOption(profileOption);
    arguments.addPositionalArgument("address", "Addresses or search terms to open.", "[address…]");
    arguments.process(app);
    const auto profileName = arguments.value(profileOption);
    if (!QRegularExpression("^[A-Za-z0-9_-]{1,48}$").match(profileName).hasMatch()) {
        qCritical("Profile names may contain up to 48 letters, digits, underscores and hyphens.");
        return 2;
    }
    const bool privateWindow = arguments.isSet(privateOption) || qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT");
    const auto profileDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + "/profiles/" + profileName;
    if (!privateWindow && !QDir().mkpath(profileDirectory)) {
        qCritical("Could not create the browser profile directory.");
        return 2;
    }
    QLockFile profileLock(profileDirectory + "/waypoint.lock");
    if (!privateWindow && !profileLock.tryLock()) {
        qWarning("This Waypoint profile is already open.");
        return 2;
    }

#ifdef Q_OS_MACOS
    const bool defaultWindow = !privateWindow && profileName == "default";
    const auto linkSocket = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + "/profiles/default/links.sock";
    if (defaultWindow)
        links.listen(linkSocket);
    else
        links.forwardTo(linkSocket);
#endif

    // Matches the window to waypoint.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("waypoint");
    app.setWindowIcon(QIcon::fromTheme("waypoint", QIcon(":/waypoint.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    CodexCatalog codexCatalog;
    AgentProviderRegistry agentProviders(profileDirectory, privateWindow);
    Backend::setDefaultProviderRegistry(&agentProviders);
    backend.setProviderRegistry(&agentProviders);
    ModelPrefs modelPrefs(profileDirectory, privateWindow);
    BrowserSettings browserSettings(profileDirectory, privateWindow);
    BrowserImport browserImport;
    ContentBlocker contentBlocker(profileDirectory, privateWindow);
    SiteDataManager siteDataManager(profileDirectory, privateWindow);
    McpClient mcpClient(profileDirectory, privateWindow);
    LibraryProjects libraryProjects(profileDirectory, privateWindow);
    ExtensionRegistry extensionRegistry(profileDirectory, privateWindow);
    TabLifecycle tabLifecycle;
    tabLifecycle.setIdleTimeoutMinutes(browserSettings.idleTabSuspendMinutes());
    QObject::connect(&browserSettings, &BrowserSettings::changed, &tabLifecycle, [&browserSettings, &tabLifecycle] {
        tabLifecycle.setIdleTimeoutMinutes(browserSettings.idleTabSuspendMinutes());
    });
    TaskScratchpad taskScratchpad(profileDirectory, privateWindow);
    CompanionExtras companionExtras(profileDirectory, privateWindow);
    ResearchGroup researchGroup;
    Workspace workspace(profileDirectory + "/workspace.ini");
    workspace.setBrowserSettings(&browserSettings);
    workspace.setPrivateMode(privateWindow);
    if (!privateWindow) {
        QObject::connect(&backend, &Backend::tokenUsage, &workspace, &Workspace::recordTokenUsage);
        QObject::connect(&researchGroup, &ResearchGroup::tokenUsage, &workspace, &Workspace::recordTokenUsage);
    }
    DocumentAttachments documentAttachments(workspace);
    auto filePicker = makeFilePicker();
    auto downloadPicker = makeFilePicker();
    auto calendarPicker = makeFilePicker();
    ChatHistory chatHistory(profileDirectory + "/chats.ini", !privateWindow);
    RoutineScheduler routines(workspace, profileDirectory + "/routines.ini", !privateWindow);
    routines.setChatHistory(&chatHistory);
    routines.setModelPrefs(&modelPrefs);
    routines.setProviderRegistry(&agentProviders);
    Meetings meetings(workspace, profileDirectory + "/meetings", !privateWindow);
    meetings.setProviderRegistry(&agentProviders);
    meetings.setModelPrefs(&modelPrefs);
    routines.watchMeetings(meetings);
    MeetingCalendar meetingCalendar(profileDirectory + "/calendar.ini", !privateWindow);
    routines.watchCalendar(meetingCalendar);
    WorkspaceContext workspaceContext(profileDirectory, privateWindow, workspace, meetings, libraryProjects);
    TeamMemoryController teamMemory(profileDirectory, privateWindow);
    ProfileOnboarding profileOnboarding(workspace, &agentProviders, &modelPrefs, privateWindow);
    WindowLauncher windowLauncher;
    if (!privateWindow)
        QObject::connect(&profileOnboarding, &ProfileOnboarding::tokenUsage, &workspace, &Workspace::recordTokenUsage);
    if (!privateWindow) {
        siteDataManager.registerResetHandler(QStringLiteral("chats"), [&chatHistory] { chatHistory.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("chats"), [&taskScratchpad] { taskScratchpad.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("meetings"), [&meetings] { meetings.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("meetings"), [&meetingCalendar] { meetingCalendar.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("reports"), [&workspace] { workspace.clearReports(); });
        siteDataManager.registerResetHandler(QStringLiteral("settings"), [&browserSettings] { browserSettings.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("settings"), [&mcpClient] { mcpClient.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("settings"), [&extensionRegistry] { extensionRegistry.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("settings"), [&teamMemory] { teamMemory.disconnectAndClear(); });
        siteDataManager.registerResetHandler(QStringLiteral("privacy"), [&contentBlocker] { contentBlocker.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("models"), [&modelPrefs] { modelPrefs.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("models"), [&agentProviders] { agentProviders.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("companions"), [&companionExtras] { companionExtras.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("workspace"), [&workspace] { workspace.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("workspace"), [&routines] { routines.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("workspace"), [&libraryProjects] { libraryProjects.reset(); });
    }

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("codexCatalog", &codexCatalog);
    engine.rootContext()->setContextProperty("agentProviders", &agentProviders);
    engine.rootContext()->setContextProperty("modelPrefs", &modelPrefs);
    engine.rootContext()->setContextProperty("browserSettings", &browserSettings);
    engine.rootContext()->setContextProperty("browserImport", &browserImport);
    engine.rootContext()->setContextProperty("contentBlocker", &contentBlocker);
    engine.rootContext()->setContextProperty("siteDataManager", &siteDataManager);
    engine.rootContext()->setContextProperty("mcpClient", &mcpClient);
    engine.rootContext()->setContextProperty("libraryProjects", &libraryProjects);
    engine.rootContext()->setContextProperty("extensionRegistry", &extensionRegistry);
    engine.rootContext()->setContextProperty("tabLifecycle", &tabLifecycle);
    engine.rootContext()->setContextProperty("taskScratchpad", &taskScratchpad);
    engine.rootContext()->setContextProperty("companionExtras", &companionExtras);
    engine.rootContext()->setContextProperty("researchGroup", &researchGroup);
    engine.rootContext()->setContextProperty("workspace", &workspace);
    engine.rootContext()->setContextProperty("documentAttachments", &documentAttachments);
    engine.rootContext()->setContextProperty("filePicker", filePicker.get());
    engine.rootContext()->setContextProperty("downloadPicker", downloadPicker.get());
    engine.rootContext()->setContextProperty("chatHistory", &chatHistory);
    engine.rootContext()->setContextProperty("routineScheduler", &routines);
    engine.rootContext()->setContextProperty("meetings", &meetings);
    engine.rootContext()->setContextProperty("meetingCalendar", &meetingCalendar);
    engine.rootContext()->setContextProperty("calendarPicker", calendarPicker.get());
    engine.rootContext()->setContextProperty("workspaceContext", &workspaceContext);
    engine.rootContext()->setContextProperty("teamMemory", &teamMemory);
    engine.rootContext()->setContextProperty("profileOnboarding", &profileOnboarding);
    engine.rootContext()->setContextProperty("windowLauncher", &windowLauncher);
    engine.rootContext()->setContextProperty("privateSession", privateWindow);
    engine.rootContext()->setContextProperty("profileName", profileName);
    engine.rootContext()->setContextProperty("profileDirectory", privateWindow ? QString() : profileDirectory);
    engine.rootContext()->setContextProperty("startupPages", arguments.positionalArguments());
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

#ifdef Q_OS_MACOS
    // Local QML loading returns after Component.onCompleted restores the tabs.
    auto *root = engine.rootObjects().constFirst();
    MacMenuBar menuBar;
    menuBar.install();
    QObject::connect(&menuBar, &MacMenuBar::actionTriggered, root, [root, &windowLauncher](const QString &actionId) {
        if (actionId == QLatin1String("newPrivateWindow")) {
            windowLauncher.openPrivateWindow();
            return;
        }
        QMetaObject::invokeMethod(root, "handleMenuAction", Q_ARG(QVariant, actionId));
    });
    if (defaultWindow) {
        QObject::connect(&links, &ExternalLinks::openRequested, root, [root](const QUrl &url) {
            QMetaObject::invokeMethod(root, "openExternalLink", Q_ARG(QVariant, url.toString(QUrl::FullyEncoded)));
        });
    }
    links.setReady();
#endif

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}

#include "main.moc"

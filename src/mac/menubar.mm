#include "menubar.h"

#import <AppKit/AppKit.h>

#include <QHash>

@interface WaypointMenuActionTarget : NSObject
@property (nonatomic, assign) MacMenuBar *owner;
- (void)handleMenuAction:(NSMenuItem *)sender;
@end

@implementation WaypointMenuActionTarget
- (void)handleMenuAction:(NSMenuItem *)sender {
    if (!self.owner)
        return;
    id represented = sender.representedObject;
    if ([represented isKindOfClass:[NSString class]])
        emit self.owner->actionTriggered(QString::fromNSString((NSString *)represented));
}
@end

struct MacMenuBar::Impl {
    WaypointMenuActionTarget *__strong target = nil;
    NSMenu *__strong mainMenu = nil;
    QStringList actionOrder;
    QHash<QString, NSMenuItem *> itemsByAction;

    NSMenuItem *actionItem(const QString &title,
                           NSString *keyEquivalent,
                           NSEventModifierFlags modifiers,
                           const QString &actionId) {
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title.toNSString()
                                                      action:@selector(handleMenuAction:)
                                               keyEquivalent:keyEquivalent];
        item.keyEquivalentModifierMask = modifiers;
        item.target = target;
        item.representedObject = actionId.toNSString();
        actionOrder.append(actionId);
        itemsByAction.insert(actionId, item);
        return item;
    }

    NSMenuItem *responderItem(const QString &title,
                              SEL selector,
                              NSString *keyEquivalent,
                              NSEventModifierFlags modifiers,
                              id itemTarget) {
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title.toNSString()
                                                      action:selector
                                               keyEquivalent:keyEquivalent];
        item.keyEquivalentModifierMask = modifiers;
        item.target = itemTarget;
        return item;
    }
};

MacMenuBar::MacMenuBar(QObject *parent)
    : QObject(parent)
    , m_impl(new Impl) {
    m_impl->target = [[WaypointMenuActionTarget alloc] init];
    m_impl->target.owner = this;
}

MacMenuBar::~MacMenuBar() {
    if (m_impl) {
        if (m_impl->target)
            m_impl->target.owner = nullptr;
        delete m_impl;
        m_impl = nullptr;
    }
}

void MacMenuBar::install() {
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        m_impl->actionOrder.clear();
        m_impl->itemsByAction.clear();

        NSMenu *mainMenu = [[NSMenu alloc] initWithTitle:@""];

        auto addSubmenu = [&](const QString &title, NSMenu *submenu) {
            NSMenuItem *container = [[NSMenuItem alloc] initWithTitle:title.toNSString()
                                                               action:nil
                                                        keyEquivalent:@""];
            container.submenu = submenu;
            [mainMenu addItem:container];
        };

        // Waypoint (application menu)
        NSMenu *appMenu = [[NSMenu alloc] initWithTitle:@"Waypoint"];
        [appMenu addItem:m_impl->responderItem(tr("About Waypoint"),
                                               @selector(orderFrontStandardAboutPanel:),
                                               @"", 0, app)];
        [appMenu addItem:[NSMenuItem separatorItem]];
        [appMenu addItem:m_impl->actionItem(tr("Settings…"), @",", NSEventModifierFlagCommand,
                                            QStringLiteral("settings"))];
        [appMenu addItem:m_impl->actionItem(tr("Help"), @"", 0,
                                            QStringLiteral("help"))];
        [appMenu addItem:[NSMenuItem separatorItem]];
        [appMenu addItem:m_impl->responderItem(tr("Quit Waypoint"),
                                               @selector(terminate:),
                                               @"q", NSEventModifierFlagCommand, app)];
        addSubmenu(QStringLiteral("Waypoint"), appMenu);

        // File
        const QString fileTitle = tr("File");
        NSMenu *fileMenu = [[NSMenu alloc] initWithTitle:fileTitle.toNSString()];
        [fileMenu addItem:m_impl->actionItem(tr("New Tab"), @"t", NSEventModifierFlagCommand,
                                             QStringLiteral("newTab"))];
        [fileMenu addItem:m_impl->actionItem(tr("New Private Window"), @"n",
                                             NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                             QStringLiteral("newPrivateWindow"))];
        [fileMenu addItem:m_impl->actionItem(tr("Reopen Closed Tab"), @"t",
                                             NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                             QStringLiteral("reopenClosedTab"))];
        [fileMenu addItem:[NSMenuItem separatorItem]];
        [fileMenu addItem:m_impl->actionItem(tr("Close Tab"), @"w", NSEventModifierFlagCommand,
                                             QStringLiteral("closeTab"))];
        addSubmenu(fileTitle, fileMenu);

        // Edit (preserve native First Responder actions for text editing in WebEngine & QML)
        const QString editTitle = tr("Edit");
        NSMenu *editMenu = [[NSMenu alloc] initWithTitle:editTitle.toNSString()];
        [editMenu addItem:m_impl->responderItem(tr("Undo"), @selector(undo:),
                                                @"z", NSEventModifierFlagCommand, nil)];
        [editMenu addItem:m_impl->responderItem(tr("Redo"), @selector(redo:),
                                                @"z", NSEventModifierFlagCommand | NSEventModifierFlagShift, nil)];
        [editMenu addItem:[NSMenuItem separatorItem]];
        [editMenu addItem:m_impl->responderItem(tr("Cut"), @selector(cut:),
                                                @"x", NSEventModifierFlagCommand, nil)];
        [editMenu addItem:m_impl->responderItem(tr("Copy"), @selector(copy:),
                                                @"c", NSEventModifierFlagCommand, nil)];
        [editMenu addItem:m_impl->responderItem(tr("Paste"), @selector(paste:),
                                                @"v", NSEventModifierFlagCommand, nil)];
        [editMenu addItem:m_impl->responderItem(tr("Select All"), @selector(selectAll:),
                                                @"a", NSEventModifierFlagCommand, nil)];
        [editMenu addItem:[NSMenuItem separatorItem]];
        [editMenu addItem:m_impl->actionItem(tr("Find on Page…"), @"f", NSEventModifierFlagCommand,
                                             QStringLiteral("find"))];
        addSubmenu(editTitle, editMenu);

        // View
        const QString viewTitle = tr("View");
        NSMenu *viewMenu = [[NSMenu alloc] initWithTitle:viewTitle.toNSString()];
        [viewMenu addItem:m_impl->actionItem(tr("Focus Address Bar"), @"l", NSEventModifierFlagCommand,
                                             QStringLiteral("focusAddressBar"))];
        [viewMenu addItem:m_impl->actionItem(tr("Reload Page"), @"r", NSEventModifierFlagCommand,
                                             QStringLiteral("reload"))];
        [viewMenu addItem:[NSMenuItem separatorItem]];
        [viewMenu addItem:m_impl->actionItem(tr("Toggle Split View"), @"s",
                                             NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                             QStringLiteral("toggleSplit"))];
        [viewMenu addItem:m_impl->actionItem(tr("Toggle Companion"), @"j", NSEventModifierFlagCommand,
                                             QStringLiteral("toggleCompanion"))];
        [viewMenu addItem:m_impl->actionItem(tr("Toggle Sidebar"), @"\\", NSEventModifierFlagCommand,
                                             QStringLiteral("toggleSidebar"))];
        [viewMenu addItem:m_impl->actionItem(tr("Floating Dashboard"), @"", 0,
                                             QStringLiteral("floatingDashboard"))];
        addSubmenu(viewTitle, viewMenu);

        // History
        const QString historyTitle = tr("History");
        NSMenu *historyMenu = [[NSMenu alloc] initWithTitle:historyTitle.toNSString()];
        [historyMenu addItem:m_impl->actionItem(tr("Back"), @"[", NSEventModifierFlagCommand,
                                                QStringLiteral("back"))];
        [historyMenu addItem:m_impl->actionItem(tr("Forward"), @"]", NSEventModifierFlagCommand,
                                                QStringLiteral("forward"))];
        [historyMenu addItem:[NSMenuItem separatorItem]];
        [historyMenu addItem:m_impl->actionItem(tr("Universal Search"), @"k", NSEventModifierFlagCommand,
                                                QStringLiteral("universalSearch"))];
        addSubmenu(historyTitle, historyMenu);

        // Window
        const QString windowTitle = tr("Window");
        NSMenu *windowMenu = [[NSMenu alloc] initWithTitle:windowTitle.toNSString()];
        [windowMenu addItem:m_impl->responderItem(tr("Minimize"), @selector(performMiniaturize:),
                                                  @"m", NSEventModifierFlagCommand, nil)];
        [windowMenu addItem:m_impl->responderItem(tr("Zoom"), @selector(performZoom:),
                                                  @"", 0, nil)];
        addSubmenu(windowTitle, windowMenu);

        m_impl->mainMenu = mainMenu;
        [app setMainMenu:mainMenu];
        [app setWindowsMenu:windowMenu];
    }
}

QStringList MacMenuBar::registeredActions() const {
    return m_impl ? m_impl->actionOrder : QStringList{};
}

QStringList MacMenuBar::topLevelMenuTitles() const {
    QStringList titles;
    @autoreleasepool {
        NSMenu *menu = m_impl && m_impl->mainMenu ? m_impl->mainMenu : [NSApp mainMenu];
        if (!menu)
            return titles;
        for (NSMenuItem *item in menu.itemArray) {
            if (item.submenu && item.submenu.title)
                titles.append(QString::fromNSString(item.submenu.title));
            else if (item.title)
                titles.append(QString::fromNSString(item.title));
        }
    }
    return titles;
}

bool MacMenuBar::triggerActionForTest(const QString &actionId) {
    if (!m_impl)
        return false;
    NSMenuItem *item = m_impl->itemsByAction.value(actionId, nil);
    if (!item)
        return false;
    @autoreleasepool {
        [m_impl->target handleMenuAction:item];
    }
    return true;
}

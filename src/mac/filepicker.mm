#include "../filepicker.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <QFileInfo>
#include <QPointer>

#include <memory>

namespace {
class MacFilePicker final : public FilePicker {
public:
    ~MacFilePicker() override {
        cancel();
    }

    void openDocuments() override {
        cancel();
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = YES;
        present(panel, tr("Attach documents to Waypoint"));
    }

    void openCalendar() override {
        cancel();
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        if (UTType *icsType = [UTType typeWithFilenameExtension:@"ics"])
            panel.allowedContentTypes = @[icsType];
        present(panel, tr("Choose a local calendar file."));
    }

    void chooseFolder(const QUrl &directory) override {
        cancel();
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = NO;
        panel.canChooseDirectories = YES;
        panel.allowsMultipleSelection = NO;
        present(panel, tr("Choose download folder"), directory);
    }

    void chooseSaveFile(const QUrl &file, const QUrl &directory) override {
        cancel();
        NSSavePanel *panel = [NSSavePanel savePanel];
        if (file.isLocalFile())
            panel.nameFieldStringValue = QFileInfo(file.toLocalFile()).fileName().toNSString();
        present(panel, tr("Save download"), directory);
    }

    void cancel() override {
        ++generation;
        NSSavePanel *panel = pendingPanel;
        pendingPanel = nil;
        [panel cancel:nil];
    }

private:
    void present(NSSavePanel *panel, const QString &title, const QUrl &directory = {}) {
        if (!panel) {
            emit failed(tr("The macOS file chooser is not available."));
            return;
        }

        panel.title = title.toNSString();
        if (directory.isLocalFile())
            panel.directoryURL = directory.toNSURL();

        pendingPanel = panel;
        const QPointer<MacFilePicker> picker(this);
        const auto ticket = generation;
        [panel beginWithCompletionHandler:^(NSModalResponse response) {
            if (picker && ticket == picker->generation)
                picker->complete(response);
        }];
    }

    void complete(NSModalResponse response) {
        NSSavePanel *panel = pendingPanel;
        pendingPanel = nil;
        ++generation;

        if (response == NSModalResponseCancel) {
            emit selectionCancelled();
            return;
        }

        QStringList urls;
        if (response == NSModalResponseOK) {
            if ([panel isKindOfClass:[NSOpenPanel class]]) {
                for (NSURL *url in ((NSOpenPanel *)panel).URLs)
                    urls.append(QUrl::fromNSURL(url).toString(QUrl::FullyEncoded));
            } else if (panel.URL) {
                urls.append(QUrl::fromNSURL(panel.URL).toString(QUrl::FullyEncoded));
            }
        }

        if (urls.isEmpty())
            emit failed(tr("The file chooser closed without a selection."));
        else
            emit filesSelected(urls);
    }

    NSSavePanel *__strong pendingPanel = nil;
    quint64 generation = 0;
};
}

std::unique_ptr<FilePicker> makeFilePicker() {
    return std::make_unique<MacFilePicker>();
}

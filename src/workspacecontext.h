#pragma once

#include <QObject>
#include <QSet>

class LibraryProjects;
class Meetings;
class Workspace;

// A derived, profile-local Markdown document. The original stores own edits.
class WorkspaceContext : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString path READ path CONSTANT)
    Q_PROPERTY(QString preview READ preview NOTIFY changed)
    Q_PROPERTY(bool truncated READ truncated NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)

public:
    WorkspaceContext(const QString &directory, bool privateWindow, Workspace &workspace,
                     Meetings &meetings, LibraryProjects &projects);
    static bool isGeneratedFile(const QString &path);
    QString path() const { return filePath; }
    QString preview() const { return excerpt; }
    bool truncated() const { return shortened; }
    Q_INVOKABLE void setIncluded(const QString &section, bool included);
    bool failed() const { return writeFailed; }
    Q_INVOKABLE void refresh();

signals:
    void changed();

private:
    static constexpr int previewLimit = 12000;
    QString render(bool *truncated = nullptr) const;
    void updatePreview();
    bool save(const QString &text) const;
    void update(bool force);

    Workspace &workspace;
    Meetings &meetings;
    LibraryProjects &projects;
    QString filePath;
    QString document;
    QString excerpt;
    QSet<QString> excluded;
    bool shortened = false;
    bool writeFailed = false;
};

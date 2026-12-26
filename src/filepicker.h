#pragma once

#include <memory>
#include <QObject>
#include <QStringList>
#include <QUrl>

class FilePicker : public QObject {
    Q_OBJECT
public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE virtual void openDocuments() = 0;
    Q_INVOKABLE virtual void openCalendar() { openDocuments(); }
    Q_INVOKABLE virtual void chooseFolder(const QUrl &directory) = 0;
    Q_INVOKABLE virtual void chooseSaveFile(const QUrl &file, const QUrl &directory) = 0;
    Q_INVOKABLE virtual void cancel() = 0;

signals:
    void filesSelected(const QStringList &urls);
    void selectionCancelled();
    void failed(const QString &message);
};

std::unique_ptr<FilePicker> makeFilePicker();

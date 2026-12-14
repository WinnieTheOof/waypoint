#pragma once

#include <QObject>
#include <QStringList>

class FilePicker : public QObject {
    Q_OBJECT
public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE virtual void openDocuments() = 0;
    Q_INVOKABLE virtual void cancel() = 0;

signals:
    void filesSelected(const QStringList &urls);
    void failed(const QString &message);
};

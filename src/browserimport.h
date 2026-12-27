#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class BrowserImport : public QObject {
    Q_OBJECT

public:
    explicit BrowserImport(QObject *parent = nullptr);

    Q_INVOKABLE QVariantList detectSources(const QString &homeOverride = {}) const;
    Q_INVOKABLE QVariantMap previewImport(const QString &sourcePath) const;
    Q_INVOKABLE QVariantMap parseImport(const QString &sourcePath) const;
    Q_INVOKABLE QVariantMap previewTabList(const QString &filePath) const;
    Q_INVOKABLE QVariantMap importTabList(const QString &filePath) const;
};

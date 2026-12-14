#pragma once

#include "filepicker.h"
#include <QVariantMap>

class QDBusMessage;
class QDBusPendingCallWatcher;

class PortalFilePicker : public FilePicker {
    Q_OBJECT
public:
    explicit PortalFilePicker(QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void openDocuments() override;
    void cancel() override;

private slots:
    void handleResponse(uint response, const QVariantMap &results, const QDBusMessage &message);

private:
    bool subscribe(const QString &path);
    void clearPending();

    QString pendingPath;
    int generation = 0;
    QDBusPendingCallWatcher *pendingWatcher = nullptr;
};

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class MacMenuBar : public QObject {
    Q_OBJECT

public:
    explicit MacMenuBar(QObject *parent = nullptr);
    ~MacMenuBar() override;

    void install();

    Q_INVOKABLE QStringList registeredActions() const;
    Q_INVOKABLE QStringList topLevelMenuTitles() const;
    Q_INVOKABLE bool triggerActionForTest(const QString &actionId);

signals:
    void actionTriggered(const QString &actionId);

private:
    struct Impl;
    Impl *m_impl = nullptr;
};

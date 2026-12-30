#pragma once
#include <QCoreApplication>
#include <QFile>
#include <QMap>
#include <QMutex>
#include <QRegularExpression>
#include <QSettings>
#include <QUuid>

namespace Subscription {
inline constexpr auto sharedHwidKey = "flux/subscriptionHwid";

inline bool validHwid(const QString &value) {
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9._:+/={}~-]{1,256}\z)");
    return pattern.match(value).hasMatch();
}

inline QString sharedHwid(const QSettings &store) {
    const auto value = store.value(sharedHwidKey).toString();
    return validHwid(value) ? value : QString{};
}

inline void applySharedHwid(QMap<QString, QString> &headers, const QSettings &store) {
    const auto value = sharedHwid(store);
    if (!value.isEmpty()) headers.insert("x-hwid", value);
}

inline bool saveSharedHwid(QSettings &store, const QString &value) {
    if (!value.isEmpty() && !validHwid(value)) return false;
    const auto previous = store.value(sharedHwidKey);
    if (value.isEmpty()) store.remove(sharedHwidKey);
    else store.setValue(sharedHwidKey, value);
    store.sync();
    if (store.status() == QSettings::NoError) return true;
    // QSettings also shares pending changes with readers in this process.
    if (previous.isValid()) store.setValue(sharedHwidKey, previous);
    else store.remove(sharedHwidKey);
    return false;
}

// Keep the automatic Buzz ID intact so resetting the override restores it.
inline QByteArray buzzInstallationId(bool create = true) {
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    QFile file(QCoreApplication::applicationDirPath() + "/subscription-id");
    if (file.open(QIODevice::ReadOnly)) {
        const auto id = file.read(33).trimmed();
        return id.size() == 32 && id == QByteArray::fromHex(id).toHex() ? id : QByteArray{};
    }
    if (!create) return {};
    const auto id = QUuid::createUuid().toByteArray(QUuid::Id128);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(id) != id.size() || !file.flush())
        return {};
    return id;
}

inline QByteArray buzzHwid(const QSettings &store) {
    const auto value = sharedHwid(store);
    return value.isEmpty() ? buzzInstallationId() : value.toLatin1();
}
}

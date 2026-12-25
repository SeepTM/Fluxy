#pragma once

#include <QStringList>

namespace LaunchOptions {
inline bool useAppData(const QStringList &arguments, bool windows) {
    Q_UNUSED(windows);
    return arguments.contains("-appdata");
}
}

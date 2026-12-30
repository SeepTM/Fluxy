#pragma once

#include <QMessageBox>
#include <QTimer>
#include <QVariant>

namespace MessageBoxTimer {
// Qt owns the single shot. Destroying the dialog cancels delivery, while
// the flag covers callbacks already queued before deleteLater() runs.
inline void schedule(QMessageBox *box, int delayMs) {
    box->setProperty("timeoutArmed", true);
    QTimer::singleShot(delayMs, box, [box] {
        if (!box->property("timeoutArmed").toBool()) return;
        box->setWindowModality(Qt::ApplicationModal);
        box->show();
    });
}

inline void cancel(QMessageBox *box) {
    box->setProperty("timeoutArmed", false);
    if (box->isVisible()) box->reject();
}
}

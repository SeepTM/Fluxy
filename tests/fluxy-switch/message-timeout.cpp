#include <nekobox/ui/utils/MessageBoxTimer.h>
#include <QApplication>
#include <cassert>

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QWidget owner;
    int accepted = 0;
    for (int i = 0; i < 2000; ++i) {
        auto *box = new QMessageBox(&owner);
        QObject::connect(box, &QDialog::accepted, [&] { ++accepted; });
        MessageBoxTimer::schedule(box, 0);
        if (i % 2) {
            MessageBoxTimer::cancel(box);
            app.processEvents();
            assert(!box->isVisible());
        }
        box->deleteLater();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        app.processEvents();
        assert(owner.children().isEmpty());
    }
    QMessageBox stalled(&owner);
    QObject::connect(&stalled, &QDialog::accepted, [&] { ++accepted; });
    MessageBoxTimer::schedule(&stalled, 1);
    QEventLoop loop;
    QTimer::singleShot(100, &loop, &QEventLoop::quit);
    loop.exec();
    assert(stalled.isVisible() && stalled.isModal());
    MessageBoxTimer::cancel(&stalled);
    assert(!stalled.isVisible() && !accepted);
}

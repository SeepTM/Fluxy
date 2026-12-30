// Standalone Qt Widgets check. The offscreen platform has a private clipboard.
#include <nekobox/ui/SubscriptionHwid.hpp>
#include <QTemporaryDir>
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failed line %d\n", __LINE__); return 1; } } while (false)

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const auto path = temp.filePath("window.ini");
    auto *clipboard = QApplication::clipboard();
    auto button = [](QDialog &dialog, const QString &text) -> QPushButton * {
        for (auto *b : dialog.findChildren<QPushButton *>()) if (b->text() == text) return b;
        return nullptr;
    };
    using namespace Subscription;
    const QString shared = "Office-A_42:01";
    {
        QSettings store(path, QSettings::IniFormat);
        Fluxy::SubscriptionHwid dialog(nullptr, store, "original", false);
        auto *edit = dialog.findChild<QLineEdit *>("fluxSharedHwid");
        CHECK(edit && edit->text().isEmpty());
        button(dialog, "Копировать")->click();
        CHECK(clipboard->text() == "original");
        edit->setText("old");
        clipboard->setText("  " + shared + "\r\n");
        button(dialog, "Вставить")->click();
        CHECK(edit->text() == shared && sharedHwid(store).isEmpty());
        clipboard->setText("bad\r\nX-Extra: header");
        button(dialog, "Вставить")->click();
        CHECK(edit->text() == shared);
        button(dialog, "Сохранить")->click();
        CHECK(dialog.result() == QDialog::Accepted);
    }
    QSettings store(path, QSettings::IniFormat);
    CHECK(sharedHwid(store) == shared && buzzHwid(store) == shared.toLatin1());
    QMap<QString, QString> headers{{"x-hwid", "legacy"}, {"x-device-model", "Desktop"}};
    applySharedHwid(headers, store);
    CHECK(headers["x-hwid"] == shared && headers["x-device-model"] == "Desktop");
    CHECK(!saveSharedHwid(store, QString(257, 'x')) && !saveSharedHwid(store, "ab\r\ncd"));
    {
        Fluxy::SubscriptionHwid dialog(nullptr, store, "buzz-original", true);
        button(dialog, "Копировать")->click();
        CHECK(clipboard->text() == shared);
        button(dialog, "Сбросить")->click();
        button(dialog, "Копировать")->click();
        CHECK(clipboard->text() == "buzz-original");
        button(dialog, "Отмена")->click();
        CHECK(sharedHwid(store) == shared);
    }
    Fluxy::SubscriptionHwid dialog(nullptr, store, "original", false);
    dialog.findChild<QLineEdit *>("fluxSharedHwid")->setText("two words");
    CHECK(!button(dialog, "Сохранить")->isEnabled());
    button(dialog, "Сбросить")->click();
    button(dialog, "Сохранить")->click();
    CHECK(!store.contains(sharedHwidKey));
    headers["x-hwid"] = "legacy";
    applySharedHwid(headers, store);
    CHECK(headers["x-hwid"] == "legacy");
}

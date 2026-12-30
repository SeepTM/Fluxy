#pragma once
#include <nekobox/configs/sub/SubscriptionId.hpp>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace Fluxy {
class SubscriptionHwid final : public QDialog {
public:
    SubscriptionHwid(QWidget *parent, QSettings &store, const QString &automatic,
                     bool buzzSelected, const QString &permissionHint = {}) : QDialog(parent) {
        setWindowTitle(tr("HWID подписок"));
        setMinimumWidth(480);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(22, 20, 22, 20);
        box->setSpacing(12);
        auto *hint = new QLabel(tr("Общий HWID заменяет ID для обычных подписок и Buzz. "
                                   "Он отправляется только там, где разрешена передача ID."));
        hint->setWordWrap(true);
        box->addWidget(hint);
        if (!permissionHint.isEmpty()) {
            auto *permission = new QLabel(permissionHint);
            permission->setWordWrap(true);
            box->addWidget(permission);
        }

        const auto saved = Subscription::sharedHwid(store);
        auto *edit = new QLineEdit(saved);
        edit->setObjectName("fluxSharedHwid");
        edit->setPlaceholderText(tr("Автоматически — вставьте свой HWID для замены"));
        edit->setClearButtonEnabled(true);
        box->addWidget(edit);
        auto *actions = new QHBoxLayout;
        box->addLayout(actions);
        auto *copy = new QPushButton(tr("Копировать"));
        auto *paste = new QPushButton(tr("Вставить"));
        auto *reset = new QPushButton(tr("Сбросить"));
        actions->addWidget(copy);
        actions->addWidget(paste);
        actions->addStretch();
        actions->addWidget(reset);

        auto *status = new QLabel;
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        box->addWidget(status);
        auto *buttons = new QHBoxLayout;
        box->addLayout(buttons);
        buttons->addStretch();
        auto *cancel = new QPushButton(tr("Отмена"));
        auto *save = new QPushButton(tr("Сохранить"));
        buttons->addWidget(cancel);
        buttons->addWidget(save);
        save->setDefault(true);

        auto refresh = [=] {
            const auto value = edit->text().trimmed();
            const bool valid = value.isEmpty() || Subscription::validHwid(value);
            copy->setEnabled(valid && (!value.isEmpty() || !automatic.isEmpty()));
            reset->setEnabled(!edit->text().isEmpty());
            save->setEnabled(valid && value != saved);
            if (!valid)
                status->setText(tr("До 256 символов: латинские буквы, цифры и . _ : + / = { } ~ - без пробелов."));
            else if (!value.isEmpty())
                status->setText(value == saved ? tr("Используется общий HWID.")
                                               : tr("Новый HWID применится при следующем обновлении после сохранения."));
            else if (automatic.isEmpty())
                status->setText(buzzSelected ? tr("ID Buzz появится после первого обновления с передачей ID.")
                                             : tr("Автоматический HWID недоступен."));
            else
                status->setText((buzzSelected ? tr("ID установки Buzz: ") : tr("HWID обычных подписок: ")) + automatic);
        };
        connect(edit, &QLineEdit::textChanged, this, refresh);
        connect(reset, &QPushButton::clicked, edit, &QLineEdit::clear);
        connect(copy, &QPushButton::clicked, this, [=] {
            const auto value = edit->text().trimmed();
            QApplication::clipboard()->setText(value.isEmpty() ? automatic : value);
            status->setText(tr("HWID скопирован."));
        });
        connect(paste, &QPushButton::clicked, this, [=] {
            const auto value = QApplication::clipboard()->text().trimmed();
            if (!Subscription::validHwid(value)) {
                status->setText(tr("В буфере нет корректного HWID. Скопируйте только идентификатор."));
                return;
            }
            edit->setText(value);
            edit->setFocus();
            edit->selectAll();
            refresh();
        });
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(save, &QPushButton::clicked, this, [this, edit, status, &store] {
            if (Subscription::saveSharedHwid(store, edit->text().trimmed())) accept();
            else status->setText(tr("Не удалось сохранить HWID. Проверьте доступ к папке настроек."));
        });
        refresh();
        edit->setFocus();
        edit->selectAll();
    }
};
}

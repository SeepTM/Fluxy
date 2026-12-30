#pragma once
#include <nekobox/configs/sub/PasteInput.hpp>
#include <nekobox/configs/sub/SubscriptionPolicy.hpp>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace Fluxy {
class PasteSubscription final:public QDialog {
public:
    Subscription::PasteInput input;
    bool grantHwid=false;
    explicit PasteSubscription(QWidget *parent):QDialog(parent){
        setWindowTitle("Импорт серверов");
        setMinimumWidth(420);resize(490,320);
        auto *box=new QVBoxLayout(this);box->setContentsMargins(22,20,22,20);box->setSpacing(12);
        auto *title=new QLabel("Вставить ссылку");
        auto font=title->font();font.setPixelSize(21);font.setBold(true);title->setFont(font);
        box->addWidget(title);
        auto *hint=new QLabel("Скопируйте сообщение бота целиком или вставьте ссылку на подписку. Повторный импорт обновит эту же группу.");
        hint->setWordWrap(true);box->addWidget(hint);
        auto *edit=new QPlainTextEdit;edit->setObjectName("fluxPasteText");
        edit->setPlaceholderText("Ссылка HTTPS, URI сервера, Base64, JSON или Clash YAML");
        edit->setMinimumHeight(78);edit->setTabChangesFocus(true);box->addWidget(edit,1);
        auto *hwid=new QCheckBox(tr("Отправлять HWID этой подписке"));
        hwid->setObjectName("fluxPasteHwid");
        hwid->hide();box->addWidget(hwid);
        auto *status=new QLabel("Формат определится автоматически.");
        status->setWordWrap(true);status->setTextFormat(Qt::PlainText);box->addWidget(status);
        connect(edit,&QPlainTextEdit::textChanged,this,[this,edit,hwid,status]{
            const auto text=edit->toPlainText();
            const auto parsed=text.contains("://") ? Subscription::parsePaste(text) : Subscription::PasteInput{};
            const auto origin=parsed.remote ? Subscription::hwidOrigin(QUrl(parsed.text)) : QString{};
            hwid->setChecked(false);
            hwid->setVisible(!origin.isEmpty());
            status->setText(origin.isEmpty() ? tr("Формат определится автоматически.") :
                tr("Разрешить %1 получать HWID, модель устройства и версию ОС при обновлениях. Без отметки действуют текущие настройки.").arg(origin));
            setMinimumHeight(origin.isEmpty() ? 320 : 405);
        });
        auto *actions=new QHBoxLayout;box->addLayout(actions);
        auto *paste=new QPushButton("Вставить");actions->addWidget(paste);actions->addStretch();
        auto *cancel=new QPushButton("Отмена");actions->addWidget(cancel);
        auto *go=new QPushButton("Загрузить");go->setObjectName("fluxPasteConfirm");
        go->setStyleSheet("QPushButton#fluxPasteConfirm { background:#65e5bd; color:#152822; font-weight:600; border:0; border-radius:8px; padding:7px 16px; } QPushButton#fluxPasteConfirm:hover { background:#8aefcf; }");
        actions->addWidget(go);go->setDefault(true);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(paste,&QPushButton::clicked,this,[edit]{edit->setPlainText(QApplication::clipboard()->text());edit->setFocus();});
        connect(go,&QPushButton::clicked,this,[this,edit,status,hwid]{
            input=Subscription::parsePaste(edit->toPlainText());
            if(!input.error.isEmpty()){status->setText(input.error);edit->setFocus();return;}
            grantHwid=input.remote && !hwid->isHidden() && hwid->isChecked();
            accept();
        });
        edit->setFocus();
    }
};
}

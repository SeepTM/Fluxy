#pragma once
#include <nekobox/configs/sub/PasteInput.hpp>
#include <QApplication>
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
        auto *status=new QLabel("Формат определится автоматически.");
        status->setWordWrap(true);status->setTextFormat(Qt::PlainText);box->addWidget(status);
        auto *actions=new QHBoxLayout;box->addLayout(actions);
        auto *paste=new QPushButton("Вставить");actions->addWidget(paste);actions->addStretch();
        auto *cancel=new QPushButton("Отмена");actions->addWidget(cancel);
        auto *go=new QPushButton("Загрузить");go->setObjectName("fluxPasteConfirm");
        go->setStyleSheet("QPushButton#fluxPasteConfirm { background:#65e5bd; color:#152822; font-weight:600; border:0; border-radius:8px; padding:7px 16px; } QPushButton#fluxPasteConfirm:hover { background:#8aefcf; }");
        actions->addWidget(go);go->setDefault(true);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(paste,&QPushButton::clicked,this,[edit]{edit->setPlainText(QApplication::clipboard()->text());edit->setFocus();});
        connect(go,&QPushButton::clicked,this,[this,edit,status]{
            input=Subscription::parsePaste(edit->toPlainText());
            if(!input.error.isEmpty()){status->setText(input.error);edit->setFocus();return;}
            accept();
        });
        edit->setFocus();
    }
};
}

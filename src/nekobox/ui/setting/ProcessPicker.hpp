#pragma once
#include <QDialog>
#include <QDialogButtonBox>
#include <QTreeWidget>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QFileInfo>
#include <windows.h>
#include <tlhelp32.h>

namespace ShowyProcess {
inline void pick(QWidget *owner,const std::function<QString(QString)> &save){
    QDialog dialog(owner);dialog.setWindowTitle(QStringLiteral("Выбор процесса"));dialog.resize(470,390);
    auto *layout=new QVBoxLayout(&dialog);
    auto *search=new QLineEdit(&dialog);search->setPlaceholderText(QStringLiteral("Имя процесса или PID"));search->setClearButtonEnabled(true);
    auto *tree=new QTreeWidget(&dialog);tree->setHeaderLabels({QStringLiteral("Программа"),"PID"});
    tree->setRootIsDecorated(false);tree->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    tree->setSortingEnabled(true);tree->sortByColumn(0,Qt::AscendingOrder);
    auto *notice=new QLabel(&dialog);notice->setWordWrap(true);
    auto *buttons=new QDialogButtonBox(&dialog);
    auto *refresh=buttons->addButton(QStringLiteral("Обновить"),QDialogButtonBox::ActionRole);
    auto *accept=buttons->addButton(QStringLiteral("Добавить"),QDialogButtonBox::AcceptRole);
    buttons->addButton(QStringLiteral("Отмена"),QDialogButtonBox::RejectRole);
    layout->addWidget(search);layout->addWidget(tree,1);layout->addWidget(notice);layout->addWidget(buttons);
    FILETIME snapshotTime{};
    auto filter=[&]{
        const auto query=search->text().trimmed();
        int shown=0;
        for(int i=0;i<tree->topLevelItemCount();++i){
            auto *row=tree->topLevelItem(i);
            bool match=row->text(0).contains(query,Qt::CaseInsensitive)||row->text(1).contains(query);
            row->setHidden(!match);shown+=match;
        }
        tree->clearSelection();
        notice->setText(shown?QStringLiteral("Правило будет действовать для всех запусков выбранного EXE."):QStringLiteral("Нет подходящих процессов."));
    };
    auto reload=[&]{
        tree->clear();GetSystemTimeAsFileTime(&snapshotTime);
        HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snapshot==INVALID_HANDLE_VALUE){notice->setText(QStringLiteral("Не удалось получить список процессов."));return;}
        PROCESSENTRY32W entry{};entry.dwSize=sizeof(entry);
        if(Process32FirstW(snapshot,&entry))do{
            if(entry.th32ProcessID<=4 || entry.th32ProcessID==GetCurrentProcessId())continue;
            auto *item=new QTreeWidgetItem(tree);
            item->setText(0,QString::fromWCharArray(entry.szExeFile));
            item->setData(1,Qt::DisplayRole,uint(entry.th32ProcessID));
        }while(Process32NextW(snapshot,&entry));
        CloseHandle(snapshot);filter();
    };
    auto choose=[&]{
        if(tree->selectedItems().isEmpty())return;
        auto *item=tree->selectedItems().first();
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,item->text(1).toUInt());
        if(!process){notice->setText(QStringLiteral("Процесс завершён или доступ запрещён. Обновите список."));return;}
        FILETIME created{},end{},kernel{},user{};
        std::wstring path(32768,L'\0');DWORD count=DWORD(path.size());
        bool valid=GetProcessTimes(process,&created,&end,&kernel,&user) && CompareFileTime(&created,&snapshotTime)<=0 &&
            QueryFullProcessImageNameW(process,0,path.data(),&count) && WaitForSingleObject(process,0)==WAIT_TIMEOUT;
        CloseHandle(process);
        if(!valid){notice->setText(QStringLiteral("Процесс изменился или завершился. Обновите список."));return;}
        const auto exe=QString::fromWCharArray(path.data(),int(count));
        if(QFileInfo(exe).fileName().compare(item->text(0),Qt::CaseInsensitive)!=0){
            notice->setText(QStringLiteral("Имя процесса изменилось. Обновите список."));return;
        }
        const auto error=save(exe);
        if(!error.isEmpty()){notice->setText(error);return;}
        dialog.accept();
    };
    accept->setEnabled(false);
    QObject::connect(tree,&QTreeWidget::itemSelectionChanged,&dialog,[=]{accept->setEnabled(!tree->selectedItems().isEmpty());});
    QObject::connect(search,&QLineEdit::textChanged,&dialog,filter);
    QObject::connect(refresh,&QPushButton::clicked,&dialog,reload);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,choose);
    QObject::connect(tree,&QTreeWidget::itemDoubleClicked,&dialog,choose);
    reload();search->setFocus();dialog.exec();
}
}

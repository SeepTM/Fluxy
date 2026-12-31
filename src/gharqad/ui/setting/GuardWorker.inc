#include <QtCore>

namespace {
template<class Guard, class Orphan>
int guardChannel(HANDLE input,HANDLE output,HANDLE errors,Guard &guard,Orphan orphan){
    if(GetFileType(input)!=FILE_TYPE_PIPE || GetFileType(output)!=FILE_TYPE_PIPE)return 2;
    bool armed=false;
    QStringList folders;
    QByteArray pending;
    QElapsedTimer scan;
    scan.start();
    DWORD previous=0;
    for(;;){
        DWORD available=0,n=0;
        if(!PeekNamedPipe(input,nullptr,0,nullptr,&available,nullptr))break;
        if(!available){
            if(!folders.isEmpty()&&scan.elapsed()>=5000){
                scan.restart();
                auto result=guard.refresh(folders);
                if(result!=previous){
                    auto line="scan "+QByteArray::number(result)+'\n';
                    WriteFile(errors,line.constData(),DWORD(line.size()),&n,nullptr);
                    previous=result;
                }
            }
            Sleep(50);
            continue;
        }
        char data[8192];
        if(!ReadFile(input,data,qMin<DWORD>(sizeof(data),available),&n,nullptr)||!n)break;
        pending.append(data,n);
        if(pending.size()>1024*1024)break;
        while(pending.contains('\n')){
            auto end=pending.indexOf('\n');
            auto msg=QJsonDocument::fromJson(pending.left(end)).object();
            pending.remove(0,end+1);
            auto op=msg["op"].toString();
            DWORD result=ERROR_INVALID_PARAMETER;
            if(op=="release")return 0;
            if(!armed&&op=="arm"){
                QStringList paths,exceptions;
                for(auto p:msg["paths"].toArray())paths<<p.toString();
                for(auto p:msg["exceptions"].toArray())exceptions<<p.toString();
                result=guard.arm(paths,exceptions,msg["dns"].toBool());
                armed=result==0;
                if(armed)for(auto &p:paths)if(QFileInfo(p).isDir())folders<<p;
            }else if(armed&&op=="bind")result=guard.bindTun(msg["alias"].toString());
            else if(armed&&op=="seal")result=guard.seal();
            auto line=QByteArray::number(msg["serial"].toInt())+' '+QByteArray::number(result);
            if(result)line+=' '+guard.failureStage().toUtf8().toBase64();
            line+='\n';
            WriteFile(output,line.constData(),DWORD(line.size()),&n,nullptr);
        }
    }
    if(armed)orphan(guard.seal());
    return 0;
}
}

#ifndef FLUXY_CHANNEL_TEST
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
int fluxGuardMain(int argc,char **argv){
    QApplication app(argc,argv);
    AppTunGuard guard;
    return guardChannel(GetStdHandle(STD_INPUT_HANDLE),GetStdHandle(STD_OUTPUT_HANDLE),
        GetStdHandle(STD_ERROR_HANDLE),guard,[](DWORD error){
            const auto text=error
                ?L"Fluxy завершился. Не удалось обновить блокировку. Предыдущие фильтры сохранены."
                :L"Fluxy завершился неожиданно. Внешние подключения выбранных приложений заблокированы.";
            struct Warning:QDialog {void reject() override {showMinimized();}} dialog;
            dialog.setWindowTitle("Fluxy · App TUN");
            auto *layout=new QVBoxLayout(&dialog);
            auto *label=new QLabel(QString::fromWCharArray(text)+
                QStringLiteral("\n\nЗакройте выбранные приложения перед снятием защиты. Окно можно свернуть."));
            label->setWordWrap(true);label->setMinimumWidth(360);layout->addWidget(label);
            auto *keep=new QPushButton("Свернуть и сохранить защиту");
            auto *release=new QPushButton("Снять защиту и разрешить прямой доступ");
            keep->setDefault(true);
            layout->addWidget(keep);layout->addWidget(release);
            QObject::connect(keep,&QPushButton::clicked,&dialog,&QWidget::showMinimized);
            QObject::connect(release,&QPushButton::clicked,&dialog,&QDialog::accept);
            dialog.exec();
        });
}
#endif

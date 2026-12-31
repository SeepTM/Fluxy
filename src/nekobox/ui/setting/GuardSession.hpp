#pragma once
#include <QtCore>
#ifdef Q_OS_WIN
#include <windows.h>
// One private stdin/stdout pair per session. No listening socket, persistent
// firewall rules or settings files. Only an explicit release disarms protection.
class GuardSession {
    QProcess worker;
    bool bound=false;
    QString stage;
    QJsonObject initial;
    int serial=0;
    DWORD command(QJsonObject obj){
        stage=QStringLiteral("связь с процессом защиты");
        if(!alive())return ERROR_BROKEN_PIPE;
        obj["serial"]=++serial;
        const auto line=QJsonDocument(obj).toJson(QJsonDocument::Compact)+'\n';
        if(worker.write(line)!=line.size())return ERROR_WRITE_FAULT;
        QDeadlineTimer deadline(8000);
        while(!deadline.hasExpired()){
            if(!worker.canReadLine()&&!worker.waitForReadyRead(int(deadline.remainingTime())))break;
            if(!worker.canReadLine())continue;
            auto fields=worker.readLine().trimmed().split(' ');
            if(fields.size()<2||fields[0].toInt()!=serial)continue;
            bool ok=false;
            auto result=fields[1].toULong(&ok);
            if(result&&fields.size()==3)stage=QString::fromUtf8(QByteArray::fromBase64(fields[2]));
            return ok?result:ERROR_INVALID_DATA;
        }
        return ERROR_TIMEOUT;
    }
public:
    DWORD arm(const QStringList &paths,const QStringList &exceptions,bool dns){
        worker.setProgram(QCoreApplication::applicationFilePath());
        worker.setArguments({"--app-tun-guard"});
        initial={{"op","arm"},{"paths",QJsonArray::fromStringList(paths)},
                        {"exceptions",QJsonArray::fromStringList(exceptions)},{"dns",dns}};
        return reopen();
    }
    DWORD reopen(){
        stage=QStringLiteral("запуск процесса защиты");
        if(alive())return ERROR_BUSY;
        bound=false;
        worker.start();
        if(!worker.waitForStarted(3000))return ERROR_OPEN_FAILED;
        return command(initial);
    }
    bool alive()const{return worker.state()==QProcess::Running;}
    QString failureStage()const{return stage;}
    bool hasTunnel()const{return bound&&alive();}
    DWORD bindTun(const QString &alias){
        auto error=command({{"op","bind"},{"alias",alias}});
        if(!error)bound=true;
        return error;
    }
    DWORD seal(){
        auto error=command({{"op","seal"}});
        if(!error)bound=false;
        return error;
    }
    QByteArray warnings(){return worker.readAllStandardError();}
    ~GuardSession(){
        if(alive()){
            worker.write("{\"op\":\"release\"}\n");
            worker.closeWriteChannel();
            worker.waitForFinished(2500);
        }
    }
};
#else
class GuardSession {};
#endif

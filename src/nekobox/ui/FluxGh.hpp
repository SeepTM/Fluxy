#pragma once
#include <QProcess>
#include <QTimer>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <functional>
#include <windows.h>
#pragma push_macro("GetQuery")
#undef GetQuery
#include <shlobj.h>
#pragma pop_macro("GetQuery")

namespace FluxGh {
using Completion=std::function<void(QJsonObject,QString)>;
inline QString installed(){
 wchar_t path[MAX_PATH]={};
 if(FAILED(SHGetFolderPathW(nullptr,CSIDL_PROGRAM_FILES,nullptr,SHGFP_TYPE_CURRENT,path)))return {};
 auto root=QDir::fromNativeSeparators(QString::fromWCharArray(path));
 if(root.isEmpty()||root.startsWith("//"))return {};
 auto dir=root+"/GitHub CLI",file=dir+"/gh.exe";
 for(auto &p:{root,dir,file}){
  DWORD a=GetFileAttributesW(reinterpret_cast<LPCWSTR>(p.utf16()));
  if(a==INVALID_FILE_ATTRIBUTES||(a&FILE_ATTRIBUTE_REPARSE_POINT))return {};
 }
 QFileInfo fi(file);
 if(!fi.isFile()||fi.canonicalFilePath().compare(file,Qt::CaseInsensitive))return {};
 return file;
}
inline QStringList arguments(){
 return {"api","--hostname","github.com","repos/SeepTM/Fluxy/releases/latest"};
}
inline QString failure(int code,const QByteArray &err){
 if(code==4||err.contains("HTTP 401")||err.contains("gh auth login")||err.contains("not logged in"))
  return "Войдите в GitHub CLI для github.com командой gh auth login и повторите проверку.";
 if(err.contains("HTTP 404"))return "Нет опубликованного релиза или аккаунту GitHub CLI недоступен закрытый репозиторий.";
 if(err.contains("HTTP 403"))return "GitHub отказал в доступе. Проверьте права на репозиторий и лимит запросов.";
 return "GitHub CLI не получил релиз. Проверьте подключение и вход в аккаунт github.com.";
}
inline void check(QObject *owner,Completion done){
 auto file=installed();
 if(file.isEmpty()){done({},"GitHub CLI не найден в Program Files\\GitHub CLI. Установите официальный GitHub CLI для Windows и войдите через gh auth login.");return;}
 auto*p=new QProcess(owner);
 p->setWorkingDirectory(QFileInfo(file).absolutePath());
 p->setStandardInputFile(QProcess::nullDevice());
 QProcessEnvironment env;
 for(auto key:{"SystemRoot","WINDIR","USERPROFILE","APPDATA","LOCALAPPDATA","TEMP","TMP"}){
  auto value=qgetenv(key);if(!value.isEmpty())env.insert(key,QString::fromLocal8Bit(value));
 }
 wchar_t systemDir[MAX_PATH]={};
 if(GetSystemDirectoryW(systemDir,MAX_PATH))env.insert("PATH",QString::fromWCharArray(systemDir));
 env.insert("GH_PROMPT_DISABLED","1");env.insert("GH_NO_UPDATE_NOTIFIER","1");env.insert("GH_NO_EXTENSION_UPDATE_NOTIFIER","1");
 env.insert("GH_PAGER","cat");env.insert("NO_COLOR","1");
 p->setProcessEnvironment(env);
 auto finish=[p,done](QJsonObject o,QString error){
  if(p->property("finishedOnce").toBool())return;
  p->setProperty("finishedOnce",true);p->deleteLater();done(o,error);
 };
 auto*timer=new QTimer(p);timer->setSingleShot(true);
 QObject::connect(timer,&QTimer::timeout,p,[p]{p->setProperty("timedOut",true);p->kill();});
 auto limit=[p]{
  if(p->bytesAvailable()>2097152){p->setProperty("tooLarge",true);p->kill();}
 };
 QObject::connect(p,&QProcess::readyReadStandardOutput,p,limit);
 QObject::connect(p,&QProcess::readyReadStandardError,p,[p]{
  // Discard raw diagnostics. Only a fixed, local error description can reach the UI.
  auto chunk=p->readAllStandardError();
  if(!p->property("reason").isValid()||chunk.contains("HTTP ")||chunk.contains("gh auth login"))
   p->setProperty("reason",failure(1,chunk));
 });
 QObject::connect(p,&QProcess::errorOccurred,p,[finish](QProcess::ProcessError e){
  if(e==QProcess::FailedToStart)finish({},"Не удалось запустить установленный GitHub CLI.");
 });
 QObject::connect(p,&QProcess::finished,p,[p,timer,finish](int code,QProcess::ExitStatus status){
  timer->stop();
  if(p->property("timedOut").toBool())return finish({},"GitHub CLI не ответил за 15 секунд. Повторите проверку.");
  if(p->property("tooLarge").toBool()||p->bytesAvailable()>2097152)return finish({},"Слишком большой ответ GitHub.");
  if(status!=QProcess::NormalExit||code!=0){
   auto msg=p->property("reason").toString();
   return finish({},code==4||msg.isEmpty()?failure(code,{}):msg);
  }
  finish(QJsonDocument::fromJson(p->readAllStandardOutput()).object(),{});
 });
 timer->start(15000);p->start(file,arguments(),QIODevice::ReadOnly);
}
}

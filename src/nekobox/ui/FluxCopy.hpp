#pragma once
#include <QDirIterator>
#include <QJsonDocument>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSettings>
namespace Fluxy {
inline bool transfer(QString from,QString to,QString pattern){
 if(!QDir(from).exists()||QFileInfo(from).isSymLink()||QFileInfo(from).isJunction())return false;
 QRegularExpression allowed(QRegularExpression::anchoredPattern(pattern),QRegularExpression::CaseInsensitiveOption);
 QDirIterator it(from,QDir::Files|QDir::NoSymLinks|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
 while(it.hasNext()){
  auto path=it.next();auto rel=QDir(from).relativeFilePath(path);
  if(!allowed.match(rel).hasMatch())continue;
  if(!QFileInfo(path).canonicalFilePath().startsWith(QFileInfo(from).canonicalFilePath()+"/",Qt::CaseInsensitive))return false;
  auto dest=to+"/"+rel;
  if(!QDir().mkpath(QFileInfo(dest).absolutePath())||!QFile::copy(path,dest))return false;
 }
 return true;
}
inline bool settingsCopy(QString from,QString to,QString rules){
  if(!transfer(from,to,R"(window\.ini|extra\.json|fluxy-history\.json|(?:groups|profiles|routes|routing|resources)/[^:]+\.(?:cfg|json|srs|dat|pem|crt|key)|[^/]+\.cfg)"))return false;
  const auto id=QFileInfo(rules).absolutePath()+"/subscription-id";
  if(QFile::exists(id) && (QFileInfo(id).isSymLink() || QFileInfo(id).size()>1024 || !QFile::copy(id,to+"/../subscription-id")))return false;
 if(QFile::exists(rules)){
  QFile in(rules);if(in.size()>4194304||in.symLinkTarget().size()||!in.open(QIODevice::ReadOnly))return false;
  auto doc=QJsonDocument::fromJson(in.readAll());if(!doc.isArray())return false;
  for(auto p:doc.array())if(!p.isString())return false;
  QFile out(to+"/../AppProxySelection.json");if(!out.open(QIODevice::NewOnly|QIODevice::WriteOnly))return false;
  auto data=doc.toJson();if(out.write(data)!=data.size()||!out.flush())return false;
 }
 return QFile::exists(to+"/window.ini");
}
inline bool importDb(QString src,QString dest){
 if(!QFileInfo(src+"/CURRENT").isFile()||QFileInfo::exists(dest))return false;
 QFile current(src+"/CURRENT");if(!current.open(QIODevice::ReadOnly))return false;
 auto name=QString::fromLatin1(current.read(100)).trimmed();
 if(!QRegularExpression("^MANIFEST-[0-9]+$").match(name).hasMatch())return false;
 return transfer(src,dest,R"(CURRENT|MANIFEST-[0-9]+|[0-9]+\.(?:log|ldb|sst))")&&QFile::exists(dest+"/"+name)&&QFile::exists(dest+"/CURRENT");
}
inline bool runtimeCopy(QString from,QString to){
  return transfer(from,to,R"(Fluxy\.exe|FluxyUpdate\.exe|nekobox_core\.exe|xray\.exe|WinDivert64\.sys|[^/]+\.dll|(?:generic|iconengines|imageformats|networkinformation|platforms|styles|tls)/[^/]+\.dll|(?:public|licenses)/.+|LICENSE[^/]+\.txt|NOTICE\.md|START-HERE\.txt|srslist\.json)")&&QFile::exists(to+"/Fluxy.exe")&&QFile::exists(to+"/nekobox_core.exe");
}
}

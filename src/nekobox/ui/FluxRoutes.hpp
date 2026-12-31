#pragma once
#include <QMap>
#include <QDir>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSettings>
#include <QFileInfo>
#include <QRegularExpression>
#include <mutex>
namespace FluxRoutes {
inline QString normalized(QString path){return QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();}
inline QString key(const QString&p){return "flux/route/"+QCryptographicHash::hash(normalized(p).toUtf8(),QCryptographicHash::Sha256).toHex();}
inline bool useTunEngine(QSettings &settings){return settings.value("flux/engine","tun").toString()!="windivert";}
inline QString pathRegex(const QString &path,bool isDir){
 QString native=QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(path)));
 if(isDir&&native.endsWith('\\'))native.chop(1);
 QString escaped=QRegularExpression::escape(native);
 return isDir?QStringLiteral("(?i)^")+escaped+QStringLiteral("[\\\\/].*$"):QStringLiteral("(?i)^")+escaped+QStringLiteral("$");
}
struct Plan {
 QString tunAlias;
 QStringList exclusions;
 QMap<QString,int> ids;
 QMap<int,int> ports;
 bool children=false;
 bool tunMode=false;
 bool separateUdp=true;
 QString tag(int id)const{return "flux-app-"+QString::number(ports.value(id));}
 int port(QString path)const{return ports.value(ids.value(normalized(path),-1),20868);}
 void index(){ports.clear();for(int id:ids)if(id>=0&&!ports.contains(id))ports[id]=20869+int(ports.size());}
 QJsonObject inbound(int id)const{return {{"tag",tag(id)},{"type","mixed"},{"listen","127.0.0.1"},{"listen_port",ports.value(id)}};}
 QJsonObject rule(int id,QString outbound)const{return {{"inbound",QJsonArray{tag(id)}},{"action","route"},{"outbound",outbound}};}
 QByteArray data()const{QJsonObject paths;for(auto i=ids.begin();i!=ids.end();++i)paths[i.key()]=i.value();
 return QJsonDocument(QJsonObject{{"children",children},{"tun",tunMode},{"separateUdp",separateUdp},{"paths",paths}}).toJson(QJsonDocument::Compact);}
 bool load(QByteArray data){auto obj=QJsonDocument::fromJson(data).object();auto paths=obj["paths"].toObject();ids.clear();
 if(paths.isEmpty()||paths.size()>1024)return false;
 for(auto k:paths.keys()){int id=paths[k].toInt(-2);if(id< -1||k!=normalized(k))return false;ids[k]=id;}
 separateUdp=obj["separateUdp"].toBool(true);
 children=obj["children"].toBool();tunMode=obj["tun"].toBool();index();return ports.size()<=64;}
};
inline Plan make(const QStringList &paths,QSettings &settings,bool sessionTunMode){
 Plan p;p.children=settings.value("flux/children",false).toBool();
 p.tunMode=sessionTunMode;
 if(sessionTunMode)p.exclusions=settings.value("flux/exclusions").toStringList();
 p.separateUdp=settings.value("flux/separateUdp",true).toBool();
 for(auto path:paths){bool ok=false;int id=settings.value(key(path),-1).toInt(&ok);p.ids[normalized(path)]=ok?id:-2;}
 p.index();return p;
}
inline Plan sharedServer(const QStringList &paths,QSettings &settings,bool tun){
 Plan p=make({},settings,tun);
 for(const auto &path:paths)p.ids[normalized(path)]=-1;
 return p;
}
inline Plan active;
inline std::mutex guard;
inline void publish(const Plan &p){std::lock_guard lock(guard);active=p;}
inline Plan current(){std::lock_guard lock(guard);return active;}
}

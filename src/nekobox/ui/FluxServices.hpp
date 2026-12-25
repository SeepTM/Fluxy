#pragma once
#include <QRegularExpression>
#include <QVersionNumber>
#include <QJsonObject>
#include <QJsonArray>
#include <QFileInfo>
#include <QDate>
namespace Fluxy {
inline QString category(QString p){
 p=p.toLower();
 if(p.contains(QRegularExpression("steam|games|epic|battle.net|riot|ubisoft|minecraft|gog galaxy|playnite")))return "Игры";
 if(p.contains(QRegularExpression("chrome|firefox|edge.exe|opera|brave|vivaldi|browser|waterfox")))return "Браузеры";
 if(p.contains(QRegularExpression("telegram|discord|whatsapp|signal|viber|slack|teams.exe|element.exe|skype")))return "Мессенджеры";
 if(p.contains(QRegularExpression("spotify|vlc|music|itunes|player|obs64")))return "Медиа";
 return "Другое";
}
inline QVersionNumber version(QString v){
 if(!QRegularExpression("^v?[0-9]{1,8}(\\.[0-9]{1,8}){1,3}\\z").match(v).hasMatch())return {};
 return QVersionNumber::fromString(v.startsWith('v')?v.mid(1):v).normalized();
}
inline QString release(const QJsonObject&o,QString current){
 auto t=o["tag_name"].toString();
 if(o["draft"].toBool()||o["prerelease"].toBool()||version(current).isNull()||version(t).isNull()||version(t)<=version(current))return {};
 return "https://github.com/SeepTM/Fluxy/releases/tag/"+t;
}
inline QJsonObject report(bool core,int rules,int dns,int socks,int server,int checks,int good){
 return {{"format",1},{"core",core},{"rules",rules},{"dns",dns},{"socks",socks},{"server",server},{"samples",checks},{"successful",good}};
}
inline QMap<int,QList<int>> samples(const QJsonObject& days){
 QMap<int,QList<int>> out;
 for(auto date:days.keys()){
  if(QDate::fromString(date,Qt::ISODate)<QDate::currentDate().addDays(-29))continue;
  for(auto item:days[date].toObject()["ping"].toArray()){auto a=item.toArray();if(a.size()==3)out[a.at(1).toInt()].append(a.at(2).toInt());}
 }
 return out;
}
}

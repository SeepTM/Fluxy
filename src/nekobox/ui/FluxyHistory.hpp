#pragma once
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDialog>
#include <QLabel>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QComboBox>
#include <QTimer>
#include <QDir>
#include <QMap>
namespace Fluxy {
inline QJsonObject readJson(QString file){
 QFile f(file);if(!f.open(QIODevice::ReadOnly)||f.size()>16777216)return {};
 return QJsonDocument::fromJson(f.readAll()).object();
}
struct History {
 QString file;QJsonObject days,last;QString previous;
 QElapsedTimer session,delta,flush; qint64 pendingDown=0,pendingUp=0;bool dirty=false;
 explicit History(QString path):file(path),days(readJson(path)){flush.start();}
 static QString date(){return QDate::currentDate().toString(Qt::ISODate);}
 void save(){
   if(!dirty)return;
   for(auto key:days.keys())if(QDate::fromString(key,Qt::ISODate)<QDate::currentDate().addDays(-30))days.remove(key);
   QSaveFile out(file);auto raw=QJsonDocument(days).toJson(QJsonDocument::Compact);
   if(out.open(QIODevice::WriteOnly)&&out.write(raw)==raw.size()&&out.commit()){dirty=false;flush.restart();}
 }
 void append(QString category,QJsonArray row){
   auto d=days[date()].toObject();auto rows=d[category].toArray();
   rows.append(row);while(rows.size()>1440)rows.removeFirst();d[category]=rows;days[date()]=d;dirty=true;
 }
 static QString time(){return QTime::currentTime().toString("HH:mm:ss");}
 void begin(){session.start();delta.start();pendingUp=pendingDown=0;}
 void ingest(const QString &token,QJsonObject data,bool final=false){
   if(token.isEmpty())return;
   if(previous!=token){last={};previous=token;}
   if(data["token"].toString()==token){
     auto snapshot=data["bytes"].toObject();auto day=days[date()].toObject();auto total=day["apps"].toObject();
     for(auto it=snapshot.begin();it!=snapshot.end();++it){
       auto key=it.key();auto now=it.value().toArray(),before=last.value(key).toArray(),old=total.value(key).toArray();
       if(now.size()!=2)continue;
       auto val=[](QJsonArray a,int i)->qint64{return a.size()==2?a.at(i).toInteger():0;};
       qint64 down=qMax<qint64>(0,val(now,0)-val(before,0)),up=qMax<qint64>(0,val(now,1)-val(before,1));
       pendingDown+=down;pendingUp+=up;
       if(down||up){total[key]=QJsonArray{val(old,0)+down,val(old,1)+up};dirty=true;}
     }
     last=snapshot;day["apps"]=total;days[date()]=day;
   }
   if(delta.isValid() && (delta.elapsed()>=60000||final)){
     auto ms=qMax<qint64>(1,delta.restart());
     if(pendingDown||pendingUp||ms>=60000)append("speed",{time(),pendingDown*1000/ms,pendingUp*1000/ms});
     pendingDown=pendingUp=0;
   }
   if(final||flush.elapsed()>=60000)save();
 }
 void end(const QString&reason){
   append("events",{time(),session.isValid()?session.elapsed()/1000:0,reason.section('\n',0,0).left(200)});session.invalidate();delta.invalidate();save();
 }
 void display(QWidget*parent){
   QDialog dialog(parent);dialog.setWindowTitle("Fluxy · Статистика приложений");dialog.resize(625,435);
   auto *layout=new QVBoxLayout(&dialog);auto *period=new QComboBox;period->addItems({"Сегодня","7 дней","30 дней"});layout->addWidget(period);
   auto *duration=new QLabel;layout->addWidget(duration);auto *tabs=new QTabWidget;layout->addWidget(tabs);
   auto table=[&](QString title,QStringList labels){
     auto *t=new QTableWidget(0,labels.size());t->setHorizontalHeaderLabels(labels);t->setEditTriggers(QAbstractItemView::NoEditTriggers);
     t->verticalHeader()->hide();t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);tabs->addTab(t,title);return t;
   };
   auto *apps=table("Трафик",{"Программа","Получено","Отправлено"});
   auto *speed=table("Скорость",{"Дата и время","Входящая","Исходящая"});
   auto *latency=table("Задержка",{"Дата и время","Сервер","Тест"});
   auto *events=table("Отключения",{"Дата и время","Секунды","Причина"});
   auto *help=new QLabel("Учитываются переданные данные TCP/UDP без заголовков. Скорость усреднена за интервал до минуты. Задержка берётся из тестов сервера. Подробности при наведении.");help->setWordWrap(true);layout->addWidget(help);
   auto refresh=[&]{
     for(auto*t:{apps,speed,latency,events})t->setRowCount(0);
     auto add=[](QTableWidget*t,QStringList cols){
       int n=t->rowCount();t->insertRow(n);int c=0;
       for(auto text:cols){auto *item=new QTableWidgetItem(text);item->setToolTip(text);t->setItem(n,c++,item);}
     };
     QMap<QString,QPair<qint64,qint64>> sums;
     int count=period->currentIndex()==0?1:period->currentIndex()==1?7:30;
     auto size=[](qint64 v){return QLocale().formattedDataSize(v,1);};
     for(int i=0;i<count;++i){
       auto day=QDate::currentDate().addDays(-i).toString(Qt::ISODate);
       auto d=days.value(day).toObject();auto totals=d["apps"].toObject();
       for(auto key:totals.keys()){auto a=totals[key].toArray();if(a.size()!=2)continue;sums[key].first+=a[0].toInteger();sums[key].second+=a[1].toInteger();}
       for(QString key:{"speed","events","ping"}){
         auto arr=d[key].toArray();
         for(int n=int(arr.size())-1;n>=0;--n){
           auto a=arr[n].toArray();if(a.size()!=3)continue;
           auto stamp=day.mid(5)+" "+a[0].toString();
           if(key=="speed")add(speed,{stamp,size(a[1].toInteger())+"/с",size(a[2].toInteger())+"/с"});
           else if(key=="events")add(events,{stamp,QString::number(a[1].toInteger()),a[2].toString()});
           else add(latency,{stamp,"№"+QString::number(a[1].toInt()),a[2].toInt()>0?QString::number(a[2].toInt())+" мс":"Недоступен"});
         }
       }
     }
     for(auto k:sums.keys()){add(apps,{QFileInfo(k).fileName(),size(sums[k].first),size(sums[k].second)});apps->item(apps->rowCount()-1,0)->setToolTip(k);}
   };
   auto clock=[&]{duration->setText(session.isValid()?QString("Подключено • %1 ч %2 мин %3 с").arg(session.elapsed()/3600000).arg(session.elapsed()/60000%60).arg(session.elapsed()/1000%60):QString("Нет активного подключения"));};
   QTimer timer;QObject::connect(&timer,&QTimer::timeout,&dialog,clock);timer.start(1000);
   QTimer live;QObject::connect(&live,&QTimer::timeout,&dialog,[&]{if(tabs->currentWidget()==apps&&session.isValid())refresh();});live.start(5000);
   QObject::connect(period,&QComboBox::currentIndexChanged,&dialog,refresh);refresh();clock();dialog.exec();
 }
};
}

#include <nekobox/ui/ServerQuality.hpp>
#include <nekobox/ui/CoreHeartbeat.hpp>
#include <nekobox/api/RPC.h>
#include <QNetworkInterface>
#include <psapi.h>

namespace {
QString linkSignature(){
    QStringList active;
    for(auto nic:QNetworkInterface::allInterfaces()){
        if(!nic.flags().testFlag(QNetworkInterface::IsRunning)||
           nic.flags().testFlag(QNetworkInterface::IsLoopBack)||
           nic.type()==QNetworkInterface::Virtual||nic.humanReadableName().startsWith("tun_"))continue;
        for(auto address:nic.addressEntries()){
            if(address.ip().isGlobal())active<<nic.name()+address.ip().toString();
        }
    }
    active.sort();
    return active.join('|');
}
struct FluxSample {
    bool ok=false;
    QVariantMap children;
    struct Flow {QString id,name,route,network;qint64 down,up;};
    QList<Flow> flows;
};
}

int AppProxyPanel::serverScore(int id,int latency)const{
    if(latency<=0)return INT_MAX;
    auto cache=property("fluxScoreCache");
    if(!cache.isValid()){
        QVariantMap table;
        auto samples=Fluxy::samples(history.days);
        for(auto it=samples.cbegin();it!=samples.cend();++it)
            table.insert(QString::number(it.key()),QVariant::fromValue(it.value().last(qMin<qsizetype>(32,it.value().size()))));
        cache=table;
        const_cast<AppProxyPanel*>(this)->setProperty("fluxScoreCache",cache);
    }
    auto profile=Configs::profileManager->GetProfile(id);
    const auto udp=property("fluxUdpServers").toStringList();
    return Fluxy::serverCost(latency,cache.toMap().value(QString::number(id)).value<QList<int>>(),
        profile?profile->dl_speed:QString(),udp.contains(QString::number(id)),fluxPrefs().value("flux/game").toBool());
}

void AppProxyPanel::safetyTick(){
    if(Configs::dataStore->prepare_exit)return;
    if(property("fluxIncident").isValid()){
        auto issue=property("fluxIncident").toString();
        setProperty("fluxIncident",QVariant());
        QJsonObject report{{"format",1},{"event",issue},{"appTun",bool(tunGuard)},
            {"protected",tunGuard&&tunGuard->alive()},{"apps",list->count()},
            {"coreReady",readyCore},{"recovering",recovering()}};
        auto file=QFileInfo(history.file).absolutePath()+"/fluxy-last-incident.json";
        if(!writeFile(file,QJsonDocument(report).toJson()))MW_show_log(tr("Не удалось сохранить отчёт о сбое."));
    }
    if(tunGuard){
        if(property("guardLost").toBool())return;
        if(!tunGuard->alive()){
            setProperty("fluxIncident","guard-exit");
            auto error=tunGuard->reopen();
            if(!error&&state==Active)error=tunGuard->bindTun(FluxRoutes::current().tunAlias);
            setProperty("guardLost",bool(error));
            auto msg=error?tr("Защита недоступна. Закройте выбранные приложения и подключитесь заново."):
                tr("Процесс защиты завершился и был восстановлен. Проверьте соединения.");
            MW_show_log(msg);status->setText(msg);Fluxy::toast(window,msg);
            return;
        }
        auto update=tunGuard->warnings().trimmed();
        if(update.contains("scan ")){
            auto msg=update.endsWith("scan 0")?tr("Защита папок восстановлена."):
                tr("Не удалось защитить новые EXE. Проверьте список приложений.");
            MW_show_log(msg);Fluxy::toast(window,msg);
        }
    }
    setProperty("guardLost",false);
    if(state!=Active||!Configs::dataStore->core_running||manualStop)return;
    const bool slow=(fluxPrefs().value("flux/eco",true).toBool()&&(!window->isVisible()||window->isMinimized()))
        ||fluxPrefs().value("flux/game").toBool();
    if(++watchTicks<(slow?8:3))return;
    watchTicks=0;
    const auto replies=Fluxy::statsReplies.load();
    const bool listFlows=sessionTunMode&&Configs::dataStore->connection_statistics;
    if(replies!=property("fluxStatsReplies").toULongLong()||(!listFlows&&Configs::dataStore->disable_traffic_stats)){
        setProperty("fluxStatsReplies",QVariant::fromValue(replies));
        lastCoreReply.restart();
        if(warnedCore){MW_show_log(tr("Ядро снова отвечает."));status->setText(tr("Подключено. Ядро снова отвечает."));}
        warnedCore=false;
    }
    auto signature=linkSignature();
    if(!networkSignature.isEmpty()&&signature!=networkSignature){
        auto msg=signature.isEmpty()?tr("Сетевой интерфейс недоступен. Сеанс сохранён."):
            tr("Сеть изменилась. Проверяю текущий сервер.");
        MW_show_log(msg);
        if(!signature.isEmpty())window->fluxTest();
    }else if(networkSignature.isEmpty()&&!signature.isEmpty()&&property("networkSampled").toBool())window->fluxTest();
    setProperty("networkSampled",true);
    networkSignature=signature;
    if(!warnedCore&&lastCoreReply.isValid()&&lastCoreReply.elapsed()>65000){
        warnedCore=true;
        setProperty("fluxIncident","core-timeout");
        auto msg=tr("Ядро не отвечает больше минуты. Профиль сохранён. Проверьте журнал.");
        status->setText(msg);MW_show_log(msg);Fluxy::toast(window,msg);
        history.append("events",{Fluxy::History::time(),0,msg});history.save();
    }
    if(samplePending)return;
    samplePending=true;
    const auto epoch=sampleEpoch;
    auto sample=std::make_shared<FluxSample>();
    QStringList roots,excluded;
    if(sessionTunMode&&fluxPrefs().value("flux/tunChildren").toBool()){
        for(auto p:appliedSelection)roots<<FluxRoutes::normalized(p);
        for(auto p:FluxRoutes::current().exclusions)excluded<<FluxRoutes::normalized(p);
    }
    const QStringList forbidden{FluxRoutes::normalized(folder()),FluxRoutes::normalized(qEnvironmentVariable("SystemRoot","C:/Windows"))};
    auto *thread=QThread::create([sample,listFlows,roots,excluded,forbidden]{
        if(!roots.empty())sample->children=FluxRoutes::childrenOf(FluxRoutes::processTree(),roots,excluded,forbidden);
        if(!listFlows){sample->ok=true;return;}
        API::Client client;
        bool ok=false;
        auto response=client.ListConnections(&ok);
        if(!ok||!response)return;
        sample->ok=true;
        for(const auto &c:response->connections){
            if(c.process.empty()||c.id.empty()||sample->flows.size()>=4096)continue;
            sample->flows.append(FluxSample::Flow{QString::fromStdString(c.id),
                QFileInfo(QDir::fromNativeSeparators(QString::fromStdString(c.process))).fileName(),
                QString::fromStdString(c.outbound),QString::fromStdString(c.network),c.download,c.upload});
        }
    });
    connect(thread,&QThread::finished,this,[this,sample,epoch,listFlows]{
        if(epoch!=sampleEpoch)return;
        samplePending=false;
        if(state!=Active||!sample->ok)return;
        if(listFlows){
            if(warnedCore){MW_show_log(tr("Ядро снова отвечает."));status->setText(tr("Подключено. Ядро снова отвечает."));}
            lastCoreReply.restart();warnedCore=false;
        }
        if(!sample->children.isEmpty()&&sessionTunMode&&selection()==appliedSelection&&fluxPrefs().value("flux/tunChildren").toBool()){
            auto children=property("fluxChildren").toMap();
            auto count=children.size();
            for(auto it=sample->children.cbegin();it!=sample->children.cend()&&children.size()<128;++it)
                if(!children.contains(it.key())&&QFileInfo(it.key()).isFile()&&!prohibitedSelection(it.key(),false))
                    children.insert(it.key(),it.value());
            if(count!=children.size()){
                setProperty("fluxChildren",children);
                MW_show_log(tr("Новые дочерние приложения. Повторно применяю правила App TUN."));
                requestRestart();
                return;
            }
        }
        if(!listFlows)return;
        auto ms=qMax<qint64>(1,sampleTime.restart());
        QMap<QString,QPair<qint64,qint64>> next;
        QMap<QString,qint64> rates;
        QMap<QString,int> counts;
        for(const auto &flow:sample->flows){
            auto key=flow.name+"  ·  "+flow.route+"  ·  "+flow.network;
            auto old=lastCounters.value(flow.id);
            next[flow.id]={flow.down,flow.up};
            auto down=qMax<qint64>(0,flow.down-old.first),up=qMax<qint64>(0,flow.up-old.second);
            if(!sessionTotals.contains(key)&&sessionTotals.size()>=1024)continue;
            auto &totals=sessionTotals[key];totals.first+=down;totals.second+=up;
            if(lastCounters.contains(flow.id))rates[key]+=(down+up)*1000/ms;
            ++counts[key];
            if(flow.network=="udp"&&flow.route=="proxy"&&flow.down>0){
                auto ids=property("fluxUdpServers").toStringList();
                auto id=QString::number(Configs::dataStore->started_id);
                if(!ids.contains(id)){ids<<id;setProperty("fluxUdpServers",ids);}
            }
        }
        lastCounters.swap(next);
        liveTraffic={};
        QJsonObject bytes;
        for(auto it=sessionTotals.cbegin();it!=sessionTotals.cend();++it){
            liveTraffic.append(QJsonArray{it.key(),counts.value(it.key()),rates.value(it.key()),it->first,it->second});
            if(it.key().section("  ·  ",1,1)=="direct")continue;
            auto name=it.key().section("  ·  ",0,0);
            auto total=bytes.value(name).toArray();
            bytes[name]=QJsonArray{it->first+(total.isEmpty()?0:total[0].toInteger()),
                                   it->second+(total.isEmpty()?0:total[1].toInteger())};
        }
        auto session=property("trafficSession").toString();
        history.ingest(session,{{"token",session},{"bytes",bytes}});
    });
    connect(thread,&QThread::finished,thread,&QObject::deleteLater);
    thread->start();
}

namespace {
class LoadChart final:public QWidget{
    QList<qint64> points;
public:
    LoadChart(){setMinimumHeight(116);}
    void sample(qint64 bytes){
        points.append(bytes);
        if(points.size()>90)points.removeFirst();
        update();
    }
    void paintEvent(QPaintEvent*)override{
        if(points.empty())return;
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto color=palette().base().color().lightness()<128?QColor("#71e4c4"):QColor("#158875");
        double peak=qMax<qint64>(1,*std::max_element(points.begin(),points.end()));
        QPolygonF line;
        for(int i=0;i<points.size();++i)
            line<<QPointF(8+(90-points.size()+i)*(width()-16)/89.,height()-8-(height()-24)*points[i]/peak);
        p.setPen(QPen(palette().mid().color(),1,Qt::DotLine));
        for(int i=1;i<=3;++i)p.drawLine(8,i*(height()-8)/3,width()-8,i*(height()-8)/3);
        p.setPen(QPen(color,2));p.drawPolyline(line);p.setBrush(color);p.drawEllipse(line.last(),3,3);
    }
};
}
void AppProxyPanel::safetyDialog(bool){
    auto *d=StudioDesign::detail(window,tr("Мониторинг и защита"),true);
    if(!d)return;
    auto *v=new QVBoxLayout(d);v->setSizeConstraint(QLayout::SetMinAndMaxSize);v->setContentsMargins(16,12,16,16);v->setSpacing(10);
    auto *title=explain(v,"Активность приложений");
    title->setObjectName("studioSection");
    auto *summary=explain(v,"");
    auto *tick=new QTimer(d);
    auto refresh=[this,summary]{
        QString protection=tunGuard?(property("guardLost").toBool()?"Защита недоступна":tunGuard->hasTunnel()?"App TUN защищён":tunGuard->alive()?"Прямой доступ заблокирован":"Защита недоступна"):
            state==Active?"WinDivert":"App TUN выключен";
        summary->setText(protection+QStringLiteral("    ·    ")+(warnedCore?"Нет ответа ядра":readyCore?"Ядро готово":"Ожидание ядра"));
    };
    connect(tick,&QTimer::timeout,d,refresh);refresh();tick->start(1500);
    {
        auto *metrics=explain(v,"");
        auto *chart=new LoadChart;v->addWidget(chart);
        auto *table=new QTableWidget(0,5);table->setMinimumHeight(158);v->addWidget(table,1);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setHorizontalHeaderLabels({"EXE · маршрут · протокол","Связи","Скорость","Получено","Отправлено"});
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        auto update=[this,chart,table,metrics]{
            const auto rows=history.session.isValid()?liveTraffic:QJsonArray{};
            qint64 speed=0,down=0,up=0;
            for(const auto &row:rows){
                auto entry=row.toArray();
                speed+=entry[2].toInteger();down+=entry[3].toInteger();up+=entry[4].toInteger();
            }
            chart->sample(speed);
            auto seconds=history.session.isValid()?history.session.elapsed()/1000:0;
            metrics->setText(QString("Скорость  %1/с     ↓  %2     ↑  %3     %4 ч %5 мин %6 с")
                .arg(QLocale().formattedDataSize(speed,1),QLocale().formattedDataSize(down,1),QLocale().formattedDataSize(up,1))
                .arg(seconds/3600).arg(seconds/60%60).arg(seconds%60));
            table->setRowCount(rows.size());
            for(int i=0;i<rows.size();++i){
                auto a=rows[i].toArray();
                for(int j=0;j<5;++j){
                    auto text=j==0?a[j].toString():j==1?QString::number(a[j].toInt()):
                        QLocale().formattedDataSize(a[j].toInteger(),1)+(j==2?"/с":"");
                    if(!table->item(i,j))table->setItem(i,j,new QTableWidgetItem);
                    table->item(i,j)->setText(text);table->item(i,j)->setToolTip(text);
                }
            }
        };
        update();connect(tick,&QTimer::timeout,d,update);
        explain(v,"Суммарная скорость наблюдаемых приложений. App TUN показывает наблюдаемые соединения по имени EXE. Короткие сеансы между замерами могут быть пропущены.");
        auto *showHistory=actionButton(v,"История трафика и отключений");showHistory->setCheckable(true);
        auto *past=new QWidget;past->setMinimumHeight(300);past->hide();v->addWidget(past);
        connect(showHistory,&QPushButton::toggled,past,[this,past](bool on){
            if(on&&!past->layout())history.display(past);
            past->setVisible(on);
        });
        explain(v,"Защита соединения")->setObjectName("studioSection");
    }
    auto prefs=fluxPrefs();
    auto check=[&](QString key,QString label,bool initial=false){
        auto *c=new QCheckBox(label);c->setChecked(prefs.value("flux/"+key,initial).toBool());v->addWidget(c);return c;
    };
    auto *dns=check("guardDns","Блокировать прямые DNS-запросы службы Windows вне App TUN");
    explain(v,"Для всех программ на время защиты. Охватывает svchost.exe и порт 53. При сбое может пропасть разрешение имён в Discord и других программах. Не охватывает DoH.");
    auto *game=check("game","Игровой режим — реже собирать статистику и учитывать UDP при выборе сервера");
    auto *children=check("tunChildren","Подключать дочерние EXE через сервер родителя в App TUN");
    explain(v,"Обнаружение может занять до 16 секунд. Новые пути действуют до отключения и вызывают перезапуск профиля. Discord и системные процессы исключены.");
    auto *eco=check("eco","Снижать частоту опроса в трее",true);
    explain(v,"Всегда напрямую в App TUN · исключения важнее выбранных папок и EXE");
    auto *items=new QListWidget;items->setMinimumHeight(98);v->addWidget(items,1);
    items->addItems(prefs.value("flux/exclusions").toStringList());
    auto *actions=new QHBoxLayout;v->addLayout(actions);
    auto button=[&](QString text){auto *b=new QPushButton(text);actions->addWidget(b);return b;};
    connect(button("Добавить EXE"),&QPushButton::clicked,d,[=,this]{
        auto file=QFileDialog::getOpenFileName(d,"Всегда напрямую",{},"Программы (*.exe)");
        if(file.isEmpty())return;
        auto path=cleanPath(QFileInfo(file));
        if(prohibitedSelection(path,false)||!items->findItems(path,Qt::MatchFixedString).isEmpty())return;
        items->addItem(path);
    });
    connect(button("Удалить"),&QPushButton::clicked,d,[items]{delete items->takeItem(items->currentRow());});
    connect(button("Проверить сеть"),&QPushButton::clicked,d,[=,this]{diagnostics();});
    connect(button("Журнал"),&QPushButton::clicked,d,[=,this]{StudioDesign::navigate(window,"logs");});
    explain(v,"После аварии окна отдельный процесс удерживает блокировку до подтверждения. Новые правила DNS и исключения вступят в силу при следующем подключении.");
    connect(actionButton(v,"Открыть последний локальный отчёт о сбое"),&QPushButton::clicked,d,[=,this]{
        auto file=QFileInfo(history.file).absolutePath()+"/fluxy-last-incident.json";
        const auto report=Fluxy::readJson(file);
        if(report.isEmpty()){QMessageBox::information(d,"Fluxy","Нет сохранённых сбоев.");return;}
        QMessageBox::information(d,"Fluxy · Без адресов и имён",QString::fromUtf8(QJsonDocument(report).toJson()));
    });
    auto save=[=,this]{
        auto prefs=fluxPrefs();
        QStringList paths;
        for(int i=0;i<items->count();++i)paths<<items->item(i)->text();
        prefs.setValue("flux/exclusions",paths);
        prefs.setValue("flux/guardDns",dns->isChecked());
        prefs.setValue("flux/tunChildren",children->isChecked());
        prefs.setValue("flux/game",game->isChecked());prefs.setValue("flux/eco",eco->isChecked());
        prefs.sync();
        if(prefs.status()!=QSettings::NoError){QMessageBox::warning(d,"Fluxy","Не удалось записать настройки.");return;}
    };
    for(auto *c:{dns,game,children,eco}){
        c->setToolTip(c->text());
        connect(c,&QCheckBox::toggled,d,save);
    }
    connect(items->model(),&QAbstractItemModel::rowsInserted,d,save);
    connect(items->model(),&QAbstractItemModel::rowsRemoved,d,save);
}

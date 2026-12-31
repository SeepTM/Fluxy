#include <nekobox/ui/FluxServices.hpp>
#include <nekobox/ui/FluxUpdate.hpp>
#include <nekobox/dataStore/DatabaseRocksDB.hpp>
#include <QDesktopServices>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QHostInfo>
#include <QDirIterator>
#include <QFileIconProvider>
#include <QPlainTextEdit>
#include <QPointer>
#include <QClipboard>
namespace {
void serverChoices(QComboBox *box,bool full=false){
 box->setMinimumContentsLength(18);box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
 for(auto &[gid,group]:Configs::profileManager->groups){
  if(!group||group->archive)continue;
  for(int id:group->profiles){
   auto p=Configs::profileManager->GetProfile(id);if(!p||p->chain_link||(!full&&p->IsFullConfig()))continue;
   box->addItem(QString("%1 • %2  №%3").arg(group->name,p->DisplayName()).arg(id),id);
  }
 }
}
QLabel *explain(QVBoxLayout *v,QString text){
 auto*l=new QLabel(text);l->setTextFormat(Qt::PlainText);l->setWordWrap(true);l->setTextInteractionFlags(Qt::TextSelectableByMouse);v->addWidget(l);return l;
}
QPushButton *actionButton(QBoxLayout *v,QString text){
 auto*b=new QPushButton(text);v->addWidget(b);return b;
}
}
void AppProxyPanel::startExtras(bool first){
 if(fluxPrefs().value("flux/desktopPet").toBool())desktopPet();
 auto check=[this]{auto s=fluxPrefs();if(s.value("flux/check",true).toBool()&&s.value("flux/lastCheck").toDate()!=QDate::currentDate())checkFluxy(false);};
 auto schedule=[this,check]{
  auto*t=new QTimer(this);connect(t,&QTimer::timeout,this,check);t->start(3600000);
  QTimer::singleShot(8000,this,check);
 };
 if(first&&!fluxPrefs().value("flux/welcome").toBool())
  QTimer::singleShot(0,this,[this,schedule]{welcome(true);schedule();});
 else schedule();
}
void AppProxyPanel::petStudio(){
 auto s=fluxPrefs();auto *source=window->findChild<QComboBox*>("fluxPet");if(!source)return;
 auto *page=StudioDesign::detail(window,"Питомцы");if(!page)return;
 Fluxy::petDialog(page,source,s,[this]{
  if(auto*cat=dynamic_cast<StudioWindow::SidebarCat*>(window->findChild<QWidget*>("showySidebarCat")))cat->syncMotion();
  if(auto*art=findChild<QLabel*>("fluxEmptyArt"))art->setVisible(Fluxy::petOn()&&!list->count());
  desktopPet();
 });
}
void AppProxyPanel::desktopPet(){
 auto*w=window->findChild<QWidget*>("fluxDesktop");
 if(!Fluxy::petOn()||!fluxPrefs().value("flux/desktopPet").toBool()){if(w)w->close();return;}
 if(!w){
  w=new Fluxy::FloatWindow(window);w->setObjectName("fluxDesktop");auto*v=new QVBoxLayout(w);v->setContentsMargins(0,0,0,0);
  auto*pet=new Fluxy::PetView;pet->setFixedSize(152,158);pet->setAttribute(Qt::WA_TransparentForMouseEvents);v->addWidget(pet);
  w->move(window->screen()->availableGeometry().bottomRight()-QPoint(186,190));
  w->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(w,&QWidget::customContextMenuRequested,w,[w]{fluxPrefs().setValue("flux/desktopPet",false);w->close();});
 }
 w->setToolTip(Fluxy::petName(Fluxy::petId())+" • Правая кнопка — убрать");w->show();w->update();
}
void AppProxyPanel::mini(){
 if(auto*w=window->findChild<QWidget*>("fluxMini")){w->show();w->raise();return;}
 auto*w=new Fluxy::Mini(window);
 w->opacity->setValue(fluxPrefs().value("flux/opacity",100).toInt());
 w->pin->setChecked(fluxPrefs().value("flux/pin",true).toBool());
 connect(w->opacity,&QSlider::valueChanged,w,[](int n){fluxPrefs().setValue("flux/opacity",n);});
 connect(w->pin,&QToolButton::toggled,w,[](bool on){fluxPrefs().setValue("flux/pin",on);});
 auto choose=[this,w](){
  QDialog d(w);d.setWindowTitle("Fluxy Mini");d.resize(380,140);auto*v=new QVBoxLayout(&d);
  explain(v,active()?"Сменить сервер приложений":"Сервер для следующего подключения");auto*c=new QComboBox;serverChoices(c,true);v->addWidget(c);
  c->setCurrentIndex(qMax(0,c->findData(active()?QVariant(int(Configs::dataStore->started_id)):fluxPrefs().value("flux/miniServer",-1))));
  auto*b=actionButton(v,c->count()?"Выбрать":"Добавьте сервер в Fluxy");b->setEnabled(c->count());connect(b,&QPushButton::clicked,&d,&QDialog::accept);
  if(d.exec()!=QDialog::Accepted)return -1;
  int id=c->currentData().toInt();if(busy())return id;fluxPrefs().setValue("flux/miniServer",id);return id;
 };
 connect(w->switcher,&QPushButton::clicked,w,[this,choose]{int id=choose();if(id>=0 && active())switchServer(id);});
 connect(w->toggle,&QPushButton::clicked,w,[this,choose]{
  if(busy()||recovering()){requestStop();return;}
  if(Configs::dataStore->started_id>=0){window->profile_stop(false,false,true);return;}
  int id=fluxPrefs().value("flux/miniServer",-1).toInt();if(id<0||!Configs::profileManager->GetProfile(id))id=choose();
  if(id<0||busy()||Configs::dataStore->started_id>=0)return;
  if(hasSelection()){retries=0;beginStart(id,false);}else window->profile_start(id,false);
 });
 auto updateMini=[this,w]{
  int id=Configs::dataStore->started_id;bool live=id>=0;
  if(!live)id=fluxPrefs().value("flux/miniServer",-1).toInt();
  auto p=id>=0?Configs::profileManager->GetProfile(id):nullptr;
  auto title=p?p->DisplayName():QString("Выберите сервер");
  w->server->setToolTip(title);w->server->setText(w->server->fontMetrics().elidedText(title,Qt::ElideRight,196));
  w->ping->setText(state==Guarded?"Трафик приостановлен":p&&p->latencyInt>0?QString("%1 мс").arg(p->latencyInt):"Задержка  —");
  auto speed=[this](const char*k){return QLocale().formattedDataSize(window->property(k).toLongLong(),1);};
  w->speed->setText(live&&state!=Guarded&&QDateTime::currentMSecsSinceEpoch()-window->property("fluxSampleTime").toLongLong()<5000?"↓ "+speed("fluxRx")+"/с  ↑ "+speed("fluxTx")+"/с":"↓ —    ↑ —");
  w->switcher->setEnabled(!busy()||active());
  w->toggle->setText(busy()||recovering()||live?"Отключить":hasSelection()?"Подключить приложения":"Подключить");w->face->setVisible(Fluxy::petOn());
 };
 auto*t=new QTimer(w);connect(t,&QTimer::timeout,w,updateMini);updateMini();t->start(750);w->show();
}

void AppProxyPanel::library(bool browsers){
 QDialog d(window);d.setWindowTitle("Fluxy • Библиотека приложений");d.resize(556,448);auto*v=new QVBoxLayout(&d);
 auto*bar=new QHBoxLayout;v->addLayout(bar);auto*q=new QLineEdit;q->setPlaceholderText("Название или путь");bar->addWidget(q,1);
 auto*cat=new QComboBox;cat->addItems({"Все","Выбранные","Игры","Браузеры","Мессенджеры","Медиа","Другое"});bar->addWidget(cat);
 q->setClearButtonEnabled(true);if(browsers)cat->setCurrentText("Браузеры");
 auto*rows=new QListWidget;rows->setIconSize({24,24});v->addWidget(rows,1);
 auto*path=explain(v,"Выберите приложение");path->setMinimumWidth(420);
 auto prefs=fluxPrefs();auto*child=new QCheckBox("Дочерние процессы в WinDivert · для App TUN см. «Мониторинг»");
 child->setChecked(prefs.value("flux/children").toBool());v->addWidget(child);
 auto*info=explain(v,"Источники — меню «Пуск», App Paths и добавленные правила.");
 auto*save=actionButton(v,"Добавить");save->setEnabled(false);
 auto*drop=actionButton(v,"Убрать из прокси");drop->hide();
 auto refresh=[&]{
  auto*item=rows->currentItem();auto p=item?item->data(PathRole).toString():QString();
  path->setText(p.isEmpty()?"Выберите приложение":path->fontMetrics().elidedText(p,Qt::ElideMiddle,490));path->setToolTip(p);
  save->setText(busy()?"Сначала остановите проксирование":item&&item->data(FolderRole).toBool()?"Готово":"Добавить приложение");
  save->setEnabled(item&&!item->isHidden()&&!busy());
  drop->setVisible(save->isEnabled()&&item->data(FolderRole).toBool());
 };
 auto filter=[&](QListWidgetItem*i){
  i->setHidden(!(i->text()+i->toolTip()).contains(q->text(),Qt::CaseInsensitive)||
    (cat->currentIndex()==1&&!i->data(FolderRole).toBool())||(cat->currentIndex()>1&&i->data(FolderRole+1)!=cat->currentText()));
 };
 auto search=[&]{for(int j=0;j<rows->count();++j)filter(rows->item(j));refresh();};
 connect(cat,&QComboBox::currentIndexChanged,&d,search);connect(q,&QLineEdit::textChanged,&d,search);
 connect(rows,&QListWidget::currentRowChanged,&d,refresh);
 QFileIconProvider icons;QSet<QString> seen;
 auto add=[&](QString p,bool existing){
  p=QDir::fromNativeSeparators(p);if(p.size()<3||p[1]!=':'||GetDriveTypeW(reinterpret_cast<LPCWSTR>(p.left(3).utf16()))!=DRIVE_FIXED)return;
  QFileInfo f(p);if(!existing&&(!p.endsWith(".exe",Qt::CaseInsensitive)||!f.isFile()||prohibitedSelection(cleanPath(f),false)))return;
  p=cleanPath(f);if(seen.contains(p.toCaseFolded()))return;seen.insert(p.toCaseFolded());
  auto group=Fluxy::category(p);auto*i=new QListWidgetItem(icons.icon(f),(existing?"✓  ":"")+f.completeBaseName()+"   ·   "+group);
  i->setToolTip(p);i->setData(PathRole,p);i->setData(FolderRole,existing);i->setData(FolderRole+1,group);rows->addItem(i);filter(i);
 };
 for(auto p:selection())add(p,true);
 QStringList paths;
 for(QString root:{"HKEY_CURRENT_USER","HKEY_LOCAL_MACHINE"}){
  QSettings apps(root+"\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths",QSettings::NativeFormat);
  for(auto name:apps.childGroups())paths<<apps.value(name+"/Default").toString().remove('"');
 }
 for(auto root:QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)){
  if(root.startsWith("//"))continue;
  QDirIterator it(root,{"*.lnk"},QDir::Files,QDirIterator::Subdirectories);while(it.hasNext())paths<<it.next();
 }
 QTimer poll;connect(&poll,&QTimer::timeout,&d,[&]{
  for(int n=0;n<4&&!paths.isEmpty();++n){auto p=paths.takeFirst();if(p.endsWith(".lnk",Qt::CaseInsensitive))p=QFileInfo(p).symLinkTarget();add(p,false);}
  if(paths.isEmpty()){poll.stop();info->setText(QString("Найдено %1 • Категории определены по пути и имени EXE.").arg(rows->count()));}
 });poll.start(12);
 connect(save,&QPushButton::clicked,&d,[&]{
  auto*i=rows->currentItem();if(!i||i->isHidden()||busy())return;
  auto p=i->data(PathRole).toString();
  if(!i->data(FolderRole).toBool()){
   if(!insertSelection(p,false)){info->setText("Файл недоступен или уже добавлен.");return;}
   if(!writeSelection()){delete list->takeItem(list->count()-1);info->setText("Ошибка сохранения приложений");return;}
  }
  prefs.setValue("flux/children",child->isChecked());prefs.sync();updateSelectionStatus();d.accept();
 });
 connect(drop,&QPushButton::clicked,&d,[&]{
  auto *item=rows->currentItem();if(!item||item->isHidden()||busy())return;
  auto p=item->data(PathRole).toString();
  for(int i=0;i<list->count();++i){
   if(!equalPath(list->item(i)->data(PathRole).toString(),p))continue;
   auto *rule=list->takeItem(i);
   if(!writeSelection()){list->insertItem(i,rule);info->setText("Не удалось сохранить список программ.");return;}
   delete rule;updateSelectionStatus();d.accept();return;
  }
 });
 q->setFocus();d.exec();
}

void AppProxyPanel::diagnostics(bool runNow){
 auto *d=StudioDesign::detail(window,"Диагностика");if(!d)return;
 auto*v=new QVBoxLayout(d);
 explain(v,"Проверка отправит DNS-запрос для github.com и запрос к настроенному тестовому адресу через текущий сервер. IP проверяется отдельно.");
 auto *toggle=actionButton(v,"Перехват • задержки и потери");toggle->setCheckable(true);
 auto *perf=new QWidget;v->addWidget(perf);perf->hide();
 connect(toggle,&QPushButton::toggled,perf,&QWidget::setVisible);
 {
   auto *box=new QVBoxLayout(perf);
   auto *summary=explain(box,"");
   auto *reasons=explain(box,"");
   auto *chart=new QLabel;box->addWidget(chart);
   explain(box,"WinDivert. Пики за последние 60 с. Мятный — обработка, синий — ожидание до обработки. Это локальные задержки. Потери очереди драйвера недоступны. Отбросы включают защитную блокировку.");
   auto *timer=new QTimer(perf);
   auto refresh=[=,this,samples=QList<QPointF>{},last=qint64(0)]()mutable{
     if(!perf->isVisible())return;
     if(active() && sessionTunMode){
       summary->setText("Активен App-Only TUN. Счётчики WinDivert в этом режиме недоступны.");
       reasons->clear();chart->clear();samples.clear();last=0;return;
     }
     const auto msg=Fluxy::readJson(folder()+"/FluxyPerf.json");
     auto stamp=msg["time"].toInteger();
     if(!active() || token.isEmpty() || msg["token"].toString()!=token || GetTickCount64()-stamp>6500){
       summary->setText("Нет свежих данных. Подключите приложения.");reasons->clear();chart->clear();samples.clear();last=0;return;
     }
     if(stamp==last)return;
     last=stamp;
     samples.append({msg["work"].toDouble()/1000,msg["age"].toDouble()/1000});
     if(samples.size()>30)samples.removeFirst();
     double limit=1;
     for(auto pt:samples)limit=qMax(limit,qMax(pt.x(),pt.y()));
     summary->setText(QString("Обработка %1 мс   •   Ожидание %2 мс\nПакетов %3   •   Ошибок отправки %4   •   Отбросов %5")
       .arg(samples.last().x(),0,'f',3).arg(samples.last().y(),0,'f',3)
       .arg(msg["packets"].toInteger()).arg(msg["errors"].toInteger()).arg(msg["drops"].toInteger()));
     reasons->setText(QString("Отложено %1  •  Восстановлено UDP %2 / TCP %3\n"
          "Срок истёк %4  •  Конфликт %5  •  Нет данных %6\n"
          "Очередь полна %7  •  Отменено %8\n"
          "Защита локальных портов %9  •  Другие блокировки %10")
          .arg(msg["queued"].toInteger()).arg(msg["udp"].toInteger()).arg(msg["tcp"].toInteger())
          .arg(msg["expired"].toInteger()).arg(msg["conflict"].toInteger()).arg(msg["unknown"].toInteger())
          .arg(msg["full"].toInteger()).arg(msg["cancel"].toInteger()).arg(msg["listener"].toInteger()).arg(msg["policy"].toInteger()));
     QPixmap img(416,100);img.fill(QColor("#16212a"));QPainter paint(&img);
     paint.setPen(Qt::white);paint.drawText(6,16,QString::number(limit,'f',2)+" мс");
     int i=0;for(auto pt:samples){
       int x=52+(i++)*12;paint.fillRect(x,96,4,-int(90*pt.x()/limit)-1,QColor("#65e5bd"));
       paint.fillRect(x+5,96,4,-int(90*pt.y()/limit)-1,QColor("#73aaff"));
     }
     paint.end();chart->setPixmap(img);
   };
   connect(timer,&QTimer::timeout,perf,refresh);timer->start(1000);
 }
 auto*run=actionButton(v,"Проверить подключение");
 auto*server=explain(v,"Сервер   —");auto*dns=explain(v,"DNS   —");auto*local=explain(v,"Локальный SOCKS5   —");
 auto *ipv6=new QCheckBox("Проверить IPv6 вместо IPv4");v->addWidget(ipv6);
 auto*ip=actionButton(v,"Сравнить внешний IP…");auto*result=explain(v,"Адреса не сохраняются в отчёте.");
 connect(actionButton(v,"WebRTC · проверить локальные адреса в браузере"),&QPushButton::clicked,d,[=,this]{
  auto dir=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  if(dir.isEmpty()||!QDir().mkpath(dir))return;
  auto file=dir+"/fluxy-webrtc.html";
  const QByteArray html=R"HTML(<!doctype html><meta charset="utf-8"><title>Fluxy · WebRTC</title>
<style>body{background:#161c23;color:#edf4fc;max-width:680px;margin:10vh auto;font:18px/1.6 system-ui}h1{color:#65e5bd}pre{white-space:pre-wrap}</style>
<h1>Fluxy · WebRTC</h1><p>Проверка локальных ICE-кандидатов без внешних серверов. Числовой адрес виден странице. Имя .local скрывает адрес. Тест не проверяет публичный IP через STUN.</p><pre id="out"></pre>
<script>
const out=document.getElementById('out');
(async()=>{const pc=new RTCPeerConnection({iceServers:[]});pc.createDataChannel('test');
pc.onicecandidate=({candidate:c})=>{if(c)out.textContent+=(c.address||'Адрес скрыт')+' '+c.protocol+'\n';};
await pc.setLocalDescription(await pc.createOffer());
setTimeout(()=>{pc.close();out.textContent+='Проверка завершена.'},5000);
})().catch(()=>out.textContent='WebRTC недоступен.');</script>)HTML";
  if(!writeFile(file,html)||!QDesktopServices::openUrl(QUrl::fromLocalFile(file)))
   QMessageBox::warning(d,"Fluxy","Не удалось открыть локальную проверку WebRTC.");
 });
 explain(v,"Стабильность за 30 дней   •   Успешные тесты");
 auto*log=new QListWidget;v->addWidget(log,1);
 auto*exportBtn=actionButton(v,"Сохранить обезличенный отчёт");
 auto*copy=actionButton(v,"Скопировать отчёт без адресов и имён");
 struct Result{int total=0,good=0,server=-1,dns=-1,local=-1;};
 auto checks=std::make_shared<Result>();
 auto display=[=,this]{
  log->clear();checks->total=checks->good=0;auto table=Fluxy::samples(history.days);
  for(auto id:table.keys()){
   auto p=Configs::profileManager->GetProfile(id);int ok=0;auto ms=table[id];for(int t:ms)if(t>0)++ok;
   checks->total+=ms.size();checks->good+=ok;log->addItem(QString("%1%    %2 из %3    ·    %4").arg(100*ok/ms.size()).arg(ok).arg(ms.size()).arg(p?p->DisplayName():QString("Удалённый сервер")));
  }
  if(!checks->total)log->addItem("После теста здесь появится статистика.");
 };display();
 auto port=[this](){
  if(active()&&!sessionTunMode)return int(Port);
  auto store=Configs::dataStore;
  return store->proxyInboundEnabled()&&QString(*store->inbound_proxy_type)!="http"?int(store->inbound_socks_port):0;
 };
 connect(run,&QPushButton::clicked,d,[=,this]{
  if(Configs::dataStore->started_id<0){server->setText("Сначала подключитесь к серверу.");return;}
  run->setEnabled(false);copy->setEnabled(false);exportBtn->setEnabled(false);checks->server=checks->dns=checks->local=-1;int id=Configs::dataStore->started_id;
  server->setText("Сервер   •   идёт проверка…");dns->setText("DNS   •   ожидание…");local->setText("Локальный SOCKS5   •   ожидание…");
  auto started=QDateTime::currentMSecsSinceEpoch();
  auto*job=new QTimer(d);
  QHostInfo::lookupHost("github.com",job,[=,this](const QHostInfo&info){checks->dns=!info.addresses().empty();dns->setText(checks->dns?"DNS   •   адрес получен":"DNS   •   имя не разрешено, проверьте DNS Windows");});
  auto*sock=new QTcpSocket(job);sock->setProxy(QNetworkProxy::NoProxy);
  connect(sock,&QTcpSocket::connected,job,[sock]{sock->write(QByteArray::fromHex("050100"));});
  connect(sock,&QTcpSocket::readyRead,job,[=]{if(sock->bytesAvailable()<2)return;checks->local=sock->read(2)==QByteArray::fromHex("0500");local->setText(checks->local?"SOCKS5   •   готов":"SOCKS5   •   неверный ответ или требуется авторизация");sock->abort();});
  connect(sock,&QTcpSocket::errorOccurred,job,[=,this]{if(checks->local<0){checks->local=0;local->setText("SOCKS5   •   нет ответа, проверьте порт и ядро");}});
  if(port()>0&&port()<=65535)sock->connectToHost(QHostAddress::LocalHost,port());
  else{checks->local=2;local->setText("SOCKS5 выключен · для App TUN не требуется");}
  window->fluxTest();
  connect(job,&QTimer::timeout,d,[=,this]{
   auto a=property("fluxLastTest").toList();
   if(checks->server<0&&a.size()==3&&a[0].toInt()==id&&a[2].toLongLong()>=started){
    checks->server=a[1].toInt()>0;server->setText(checks->server?QString("Сервер   •   %1 мс").arg(a[1].toInt()):"Сервер   •   тест не прошёл, проверьте профиль и тестовый URL");display();
   }
   if((checks->server<0||checks->dns<0||checks->local<0)&&QDateTime::currentMSecsSinceEpoch()-started<12000)return;
   if(checks->server<0)server->setText("Сервер   •   истекло время проверки");
   if(checks->dns<0)dns->setText("DNS   •   время ожидания истекло");
   if(checks->local<0)local->setText("SOCKS5   •   время ожидания истекло");
   job->stop();job->deleteLater();run->setEnabled(true);copy->setEnabled(true);exportBtn->setEnabled(true);
  });job->start(200);
 });
 connect(ip,&QPushButton::clicked,d,[=,this]{
  if(Configs::dataStore->started_id<0||port()<1||port()>65535){result->setText("Нужен подключённый сервер с локальным SOCKS5.");return;}
  const QString host=ipv6->isChecked()?"api6.ipify.org":"api.ipify.org";
  if(QMessageBox::question(d,"Внешний запрос",host+" получит два HTTPS-запроса и увидит ваш прямой IP и IP выхода. Первый запрос обходит прокси приложения. VPN и правила маршрутов могут менять результат. Продолжить?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
  ip->setEnabled(false);result->setText("Сравнение…");
  auto values=std::make_shared<QStringList>(QStringList{"",""});
  for(int i:{0,1}){
   auto*m=new QNetworkAccessManager(d);m->setProxy(i?QNetworkProxy(QNetworkProxy::Socks5Proxy,"127.0.0.1",port()):QNetworkProxy(QNetworkProxy::NoProxy));
   QNetworkRequest req(QUrl("https://"+host+"/"));req.setTransferTimeout(9000);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
   auto*r=m->get(req);
   connect(r,&QNetworkReply::finished,d,[m,r,i,values,result,ip]{
    QHostAddress addr;(*values)[i]=!r->error()&&r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200&&addr.setAddress(QString::fromLatin1(r->read(128)).trimmed())?addr.toString():"нет ответа";
    if(!values->contains("")){result->setText("Прямой   "+values->first()+"\nПрокси   "+values->last());ip->setEnabled(true);}m->deleteLater();
   });
  }
 });
 auto report=[=,this]{return QJsonDocument(Fluxy::report(Configs::dataStore->started_id>=0,selection().size(),checks->dns,checks->local,checks->server,checks->total,checks->good)).toJson();};
 connect(copy,&QPushButton::clicked,d,[=,this]{QApplication::clipboard()->setText(QString::fromUtf8(report()));copy->setText("Отчёт скопирован");});
 if(runNow)QTimer::singleShot(0,run,&QPushButton::click);
 connect(exportBtn,&QPushButton::clicked,d,[=,this]{
  auto path=QFileDialog::getSaveFileName(d,"Без адресов, имён и ключей","Fluxy-report.json","JSON (*.json)");
  if(!path.isEmpty()&&!writeFile(path,report()))QMessageBox::warning(d,"Fluxy","Не удалось записать файл");
 });
}

#include <nekobox/ui/FluxCopy.hpp>
namespace {
QString freshFolder(QWidget*owner,QString label,QString avoid){
 auto base=QFileDialog::getExistingDirectory(owner,"Где создать новую папку "+label+"?");
 if(base.isEmpty())return {};
 base=QFileInfo(base).canonicalFilePath();
 if(base.isEmpty()||base.startsWith("//")||insidePath(base,folder())||insidePath(base,avoid)||insidePath(base,QDir::currentPath())){
  QMessageBox::warning(owner,"Fluxy","Выберите отдельный локальный каталог вне программы и профиля.");return {};
 }
 auto path=base+"/"+label+"-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
 if(!QDir().mkdir(path)||!QDir().mkdir(path+"/settings")){
  QMessageBox::warning(owner,"Fluxy","Не удалось создать новую папку.");return {};
 }
 return path;
}
}
bool AppProxyPanel::backupProfile(){
 auto*owner=QApplication::activeModalWidget();if(!owner)owner=window;
 if(QMessageBox::question(owner,"Резервная копия","В копии будут ключи и адреса серверов. Выберите закрытую локальную папку и не публикуйте её.",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
 auto path=freshFolder(owner,"Fluxy-Backup",QDir::currentPath());if(path.isEmpty())return false;
 auto db=dynamic_cast<Configs::FileDatabaseManager*>(Configs::databaseManager.get());
 Configs::windowSettings->Save();fluxPrefs().sync();
 if(!db||!db->snapshotTo(path+"/settings/iblis.leveldb")||!Fluxy::settingsCopy(QDir::currentPath(),path+"/settings",selectionPath())){
  QMessageBox::warning(owner,"Fluxy","Снимок не завершён. Не используйте неполную копию.\n"+path);return false;
 }
 QMessageBox::information(owner,"Копия сохранена",path);return true;
}
void AppProxyPanel::importProfile(){
 auto*owner=QApplication::activeModalWidget();if(!owner)owner=window;
 if(QMessageBox::question(owner,"Импорт в отдельную папку","Укажите папку своей закрытой предыдущей версии или резервной копии с settings. Используйте только доверенный профиль — он может содержать скрипты, настройки сети и секреты. Текущие данные сохранятся. Продолжить?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
 auto src=QFileDialog::getExistingDirectory(owner,"Папка старой версии или копии");if(src.isEmpty())return;
 auto dir=src+"/settings",db=dir+"/iblis.leveldb";
 if(src.startsWith("//")||!QFileInfo(dir+"/window.ini").isFile()||!QFileInfo(db+"/CURRENT").isFile()||QFileInfo(dir).isJunction()||QFileInfo(dir).isSymLink()||equalPath(QFileInfo(dir).canonicalFilePath(),QDir::current().canonicalPath())){
  QMessageBox::warning(owner,"Fluxy","Требуется другой локальный профиль с window.ini и базой iblis.leveldb.");return;
 }
 auto path=freshFolder(owner,"Fluxy-Imported",src);if(path.isEmpty())return;
 auto lock=db+"/LOCK";HANDLE handle=CreateFileW(reinterpret_cast<LPCWSTR>(lock.utf16()),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(handle==INVALID_HANDLE_VALUE&&GetLastError()!=ERROR_FILE_NOT_FOUND){
  QMessageBox::warning(owner,"Fluxy","База занята или недоступна. Закройте старую версию либо импортируйте резервную копию.");return;
 }
 bool ok=Fluxy::importDb(db,path+"/settings/iblis.leveldb")&&Fluxy::settingsCopy(dir,path+"/settings",src+"/AppProxySelection.json");
 if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
 if(ok){
  QSettings imported(path+"/settings/window.ini",QSettings::IniFormat);imported.setValue("flux/welcome",true);
  for(auto k:{"showybox/appStartupProfile","flux/trigger","flux/appsKey","flux/check","flux/privateGh","flux/desktopPet"})imported.remove(k);
  imported.setValue("flux/importReview",true);imported.setValue("remember_last_profile",false);imported.sync();ok=imported.status()==QSettings::NoError;
 }
 if(!ok||!Fluxy::runtimeCopy(folder(),path)){
  QMessageBox::warning(owner,"Fluxy","Импорт не завершён. Не запускайте неполную копию.\n"+path);return;
 }
 QMessageBox::information(owner,"Импорт завершён","После выхода из текущей версии откройте Fluxy.exe в новой папке. Проверьте прежние режимы сети перед подключением.\n"+path);
}
#include <nekobox/ui/FluxGh.hpp>
namespace {
FluxUpdate::Job pendingUpdate;
bool autoInstallEnabled(){
 auto prefs=fluxPrefs();
 return prefs.value("flux/check",true).toBool()&&prefs.value("flux/autoInstall",true).toBool();
}
}
void AppProxyPanel::installPendingUpdate(){
 if(!pendingUpdate||(!pendingUpdate->restart&&!autoInstallEnabled()))return;
 if(!pendingUpdate->launch())QMessageBox::warning(window,"Fluxy","Не удалось запустить установку. Файлы программы не изменены.");
}
void AppProxyPanel::checkFluxy(bool manual){
 if(property("fluxChecking").toBool()||pendingUpdate){
  if(manual && pendingUpdate){
   if(QMessageBox::question(window,"Fluxy","Обновление уже загружено. Установить его и перезапустить Fluxy?")==QMessageBox::Yes){
    pendingUpdate->restart=true;window->on_menu_exit_triggered();
   }
  }else if(manual)QMessageBox::information(window,"Fluxy","Идёт проверка или загрузка обновления.");
  return;
 }
 setProperty("fluxChecking",true);
 auto complete=[this,manual](QJsonObject obj,QString error){
  setProperty("fluxChecking",false);
  auto tag=obj["tag_name"].toString();
  if(!error.isEmpty()||Fluxy::version(tag).isNull()){
   if(error.isEmpty())error="GitHub не вернул корректный номер версии релиза.";
   if(manual)QMessageBox::warning(window,"Fluxy",error);else Fluxy::toast(window,error);
   return;
  }
  fluxPrefs().setValue("flux/lastCheck",QDate::currentDate());
  auto link=Fluxy::release(obj,NKR_DEFAULT_VERSION);
  if(link.isEmpty()){if(manual)QMessageBox::information(window,"Fluxy","Установлена " NKR_DEFAULT_VERSION "\nПоследняя стабильная версия на GitHub: "+tag+"\nБолее новой стабильной версии нет.");return;}
  auto asset=FluxUpdate::package(obj,NKR_DEFAULT_VERSION);
  const bool portable=equalPath(QDir::current().canonicalPath(),QFileInfo(folder()+"/settings").canonicalFilePath()) &&
    QFileInfo(folder()+"/FluxyUpdate.exe").isFile() && equalPath(QCoreApplication::applicationFilePath(),folder()+"/Fluxy.exe");
  auto download=[this,asset,tag](bool restart){
   if(property("fluxChecking").toBool()||pendingUpdate)return;
   setProperty("fluxChecking",true);
   Fluxy::toast(window,"Загрузка Fluxy "+tag+"…");
   FluxUpdate::fetch(this,asset,[this,restart,tag](FluxUpdate::Job job){
    setProperty("fluxChecking",false);
    if(!job){
     fluxPrefs().remove("flux/lastCheck");
     if(restart){
      if(QMessageBox::question(window,"Fluxy","Не удалось загрузить или проверить обновление. Открыть страницу релиза для ручной установки?")==QMessageBox::Yes)
       QDesktopServices::openUrl(QUrl("https://github.com/SeepTM/Fluxy/releases/tag/"+tag));
     }else Fluxy::toast(window,"Не удалось загрузить или проверить обновление.");
     return;
    }
    if(!restart&&!autoInstallEnabled())return;
    job->restart=restart;
    pendingUpdate=job;
    if(restart)window->on_menu_exit_triggered();
    else Fluxy::toast(window,"Fluxy "+tag+" установится при выходе из программы.");
   });
  };
  if(!manual&&portable&&asset.size&&autoInstallEnabled()){download(false);return;}
  auto*d=new QDialog(window);d->setAttribute(Qt::WA_DeleteOnClose);d->setWindowTitle("Доступна Fluxy "+tag);d->resize(480,380);
  auto*v=new QVBoxLayout(d);explain(v,"Новая версия "+tag+"   •   Установлена " NKR_DEFAULT_VERSION);
  auto*text=new QPlainTextEdit;text->setReadOnly(true);text->setPlainText(obj["body"].toString().left(16000));v->addWidget(text);
  if(portable&&asset.size){
   explain(v,"После загрузки Fluxy закроет соединения, сохранит резервную копию и перезапустится. Настройки останутся на месте.");
   connect(actionButton(v,"Обновить и перезапустить"),&QPushButton::clicked,d,[download,d]{d->accept();download(true);});
  }else explain(v,!portable?"Для автоустановки нужна полная portable-версия с FluxyUpdate.exe и папкой settings рядом с Fluxy.exe.":"В релизе нет подходящего ZIP для Windows x64 с контрольной суммой.");
  connect(actionButton(v,"Открыть страницу релиза"),&QPushButton::clicked,d,[link]{QDesktopServices::openUrl(QUrl(link));});
  connect(actionButton(v,"Создать копию и открыть релиз"),&QPushButton::clicked,d,[this,link,d]{
   if(backupProfile()&&QDesktopServices::openUrl(QUrl(link)))d->accept();
  });d->show();
 };
 if(fluxPrefs().value("flux/privateGh",false).toBool()){FluxGh::check(this,complete);return;}
 auto*m=new QNetworkAccessManager(this);
 QNetworkRequest req(QUrl("https://api.github.com/repos/SeepTM/Fluxy/releases/latest"));
 req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
 req.setTransferTimeout(12000);req.setRawHeader("Accept","application/vnd.github+json");req.setRawHeader("User-Agent","Fluxy-Windows");
 auto*r=m->get(req);
 connect(r,&QNetworkReply::readyRead,r,[r]{if(r->bytesAvailable()>2097152)r->abort();});
 connect(r,&QNetworkReply::finished,this,[r,m,complete]{
  m->deleteLater();int code=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if(code!=200||r->error())return complete({},code==404?"В SeepTM/Fluxy нет доступного релиза.":"Не удалось получить версию GitHub Releases. Проверьте сеть.");
  complete(QJsonDocument::fromJson(r->readAll()).object(),{});
 });
}
void AppProxyPanel::toolsDialog(){
 auto *d=StudioDesign::detail(window,"Обслуживание");
 if(!d)return;
 auto*v=new QVBoxLayout(d);
 connect(actionButton(v,"Диагностика подключения"),&QPushButton::clicked,d,[this,d]{diagnostics();});
 explain(v,"Обновления   •   SeepTM/Fluxy");
 auto*priv=new QCheckBox("Использовать авторизованный GitHub CLI");priv->setChecked(fluxPrefs().value("flux/privateGh",false).toBool());v->addWidget(priv);
 explain(v,"По умолчанию запрос анонимный. Для проверки через свой аккаунт войдите в GitHub CLI через gh auth login. Fluxy не получает токен.");
 connect(priv,&QCheckBox::toggled,d,[](bool on){auto s=fluxPrefs();s.setValue("flux/privateGh",on);s.remove("flux/lastCheck");s.sync();});
  auto*c=new QCheckBox("Проверять раз в день");c->setChecked(fluxPrefs().value("flux/check",true).toBool());v->addWidget(c);
  auto*automatic=new QCheckBox("Загружать и устанавливать при выходе из Fluxy");
  automatic->setChecked(fluxPrefs().value("flux/autoInstall",true).toBool());automatic->setEnabled(c->isChecked());v->addWidget(automatic);
  explain(v,"При ошибке установки Fluxy откатывает изменения. Последняя копия предыдущей версии сохраняется рядом с программой и может содержать личные настройки.");
  connect(actionButton(v,"Открыть копию предыдущей версии"),&QPushButton::clicked,d,[this,d]{
    for(auto entry:QDir(folder()).entryInfoList({"Fluxy-Backup-*"},QDir::Dirs|QDir::NoSymLinks,QDir::Name|QDir::Reversed)){
      if(QFileInfo(entry.filePath()+"/Fluxy.exe").isFile()){
        QDesktopServices::openUrl(QUrl::fromLocalFile(entry.filePath()));return;
      }
    }
    QMessageBox::information(d,"Fluxy","Нет сохранённой предыдущей версии.");
  });
  connect(c,&QCheckBox::toggled,automatic,&QWidget::setEnabled);
  connect(automatic,&QCheckBox::toggled,d,[](bool on){fluxPrefs().setValue("flux/autoInstall",on);});
 connect(c,&QCheckBox::toggled,d,[](bool on){fluxPrefs().setValue("flux/check",on);});
 connect(actionButton(v,"Проверить обновления"),&QPushButton::clicked,d,[this,d]{checkFluxy(true);});
 connect(actionButton(v,"Создать резервную копию"),&QPushButton::clicked,this,&AppProxyPanel::backupProfile);
 connect(actionButton(v,"Импортировать прежний профиль"),&QPushButton::clicked,this,&AppProxyPanel::importProfile);
 v->addStretch();
}
void AppProxyPanel::welcome(bool fresh){
 auto *store=Configs::dataStore;
 auto prefs=fluxPrefs();
 QDialog setup(window);setup.setWindowTitle("Fluxy  •  Быстрая настройка");
 auto *layout=new QVBoxLayout(&setup);layout->setContentsMargins(22,20,22,20);layout->setSpacing(12);
 auto *heading=explain(layout,fresh?"Добро пожаловать в Fluxy":"Быстрая настройка");heading->setObjectName("studioPageTitle");
 explain(layout,"Выберите, как будет работать Fluxy. Эти параметры можно изменить в настройках.");
 auto option=[&](QString title,QString hint,bool on){
  auto *card=new QFrame;card->setObjectName("fluxOptionCard");layout->addWidget(card);
  auto *row=new QVBoxLayout(card);row->setContentsMargins(14,9,14,11);row->setSpacing(2);
  auto *box=new QCheckBox(title);box->setChecked(on);row->addWidget(box);
  auto *info=explain(row,hint);info->setObjectName("fluxHint");info->setIndent(23);return box;
 };
#ifndef USE_CPP_PROXY_CONFIGURATOR
 auto *mixed=option("Локальный Mixed-прокси  •  127.0.0.1:2080","Для программ с ручной настройкой HTTP или SOCKS5. Для режима «Приложения» включать не нужно.",
   !fresh && store->inbound_proxy_type->value==2 && store->inbound_socks_port==2080 && store->inbound_address=="127.0.0.1");
 const bool initial=mixed->isChecked();
 mixed->setEnabled(!busy() && store->started_id<0 && !store->spmode_system_proxy && (fresh || !store->proxyInboundEnabled() || initial));
 if(!mixed->isEnabled())explain(layout,"Для изменения текущего прокси отключитесь и откройте «Настройки → Основные».");
#endif
 auto *tray=option("Сворачивать в трей","При сворачивании окно скроется. Открыть его можно через значок рядом с часами.",prefs.value("flux/minimize",false).toBool());
 auto *check=option("Проверять обновления","Раз в день искать стабильную версию Fluxy на GitHub.",prefs.value("flux/check",true).toBool());
 auto *automatic=option("Устанавливать при выходе","Скачать проверенный пакет и сохранить резервную копию перед заменой файлов.",prefs.value("flux/autoInstall",true).toBool());
 automatic->setEnabled(check->isChecked());connect(check,&QCheckBox::toggled,automatic,&QWidget::setEnabled);
 auto *buttons=new QHBoxLayout;layout->addLayout(buttons);
 auto *skip=actionButton(buttons,fresh?"Пропустить":"Отмена");buttons->addStretch();
 auto *apply=actionButton(buttons,fresh?"Сохранить и продолжить":"Сохранить");apply->setDefault(true);apply->setObjectName("fluxApply");
 connect(skip,&QPushButton::clicked,&setup,&QDialog::reject);connect(apply,&QPushButton::clicked,&setup,&QDialog::accept);
 setup.resize(540,480);
 if(setup.exec()!=QDialog::Accepted)return;
#ifndef USE_CPP_PROXY_CONFIGURATOR
 if(mixed->isEnabled() && (fresh || mixed->isChecked()!=initial) && !busy() && store->started_id<0 && !store->spmode_system_proxy){
  *store->inbound_proxy_type=mixed->isChecked()?2:0;
  if(mixed->isChecked()){store->inbound_address="127.0.0.1";store->inbound_socks_port=2080;store->random_inbound_port=false;}
  store->Save();window->refresh_status();
 }
#endif
 prefs.setValue("flux/minimize",tray->isChecked());window->setProperty("fluxMinimize",tray->isChecked());
 if(auto *box=window->findChild<QCheckBox*>("fluxMinimize"))box->setChecked(tray->isChecked());
 prefs.setValue("flux/check",check->isChecked());prefs.setValue("flux/autoInstall",automatic->isChecked());prefs.sync();
 fluxPrefs().setValue("flux/welcome",true);
 if(!fresh)return;
 QDialog d(window);d.setWindowTitle("Добро пожаловать в Fluxy");d.resize(438,394);auto*v=new QVBoxLayout(&d);
 if(Fluxy::petOn())v->addWidget(new Fluxy::PetView,0,Qt::AlignCenter);
 auto*title=explain(v,"");title->setStyleSheet("font-size:20px;font-weight:bold;");
 auto*desc=explain(v,"");desc->setMinimumHeight(66);
 auto*go=actionButton(v,"");auto*next=actionButton(v,"Далее");auto*old=actionButton(v,"У меня уже есть профиль");
 int step=0;
 auto showStep=[&]{
  title->setText(QStringList{"1 / 3    Добавьте сервер","2 / 3    Выберите приложения","3 / 3    Подключитесь"}[step]);
  desc->setText(QStringList{"На странице «Серверы» добавьте профиль или импортируйте ссылку от провайдера. Проверьте задержку и выберите нужную строку.","Для выборочного прокси добавьте EXE, работающий процесс или программу из библиотеки. Там же можно назначить отдельный сервер.","На главной проверьте сервер и режим. Нажмите «Подключить». Для перехвата приложений Windows может запросить права администратора."}[step]);
  go->setText(QStringList{"Открыть серверы","Открыть приложения","Перейти на главную"}[step]);next->setText(step==2?"Сначала":"Далее");
 };showStep();
 connect(next,&QPushButton::clicked,&d,[&]{step=(step+1)%3;showStep();});
 connect(go,&QPushButton::clicked,&d,[&]{d.accept();StudioDesign::navigate(window,QStringList{"servers","apps","home"}[step]);});
 connect(old,&QPushButton::clicked,&d,[&]{d.accept();importProfile();});d.exec();
}

#include <nekobox/ui/setting/AppProxyPanel.h>
#include <nekobox/ui/FluxRoutes.hpp>
#include <nekobox/ui/StudioAppProxyVisual.hpp>
#include <nekobox/ui/mainwindow.h>
#include <nekobox/dataStore/Database.hpp>
#include <nekobox/dataStore/DataStore.hpp>
#include <nekobox/sys/Settings.h>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QInputDialog>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QColorDialog>
#include <QKeySequenceEdit>
#include <QCryptographicHash>
#include <QSettings>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTcpSocket>
#include <QUuid>
#include <QVBoxLayout>
#include <QtAlgorithms>
#include <string>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <nekobox/ui/setting/ProcessPicker.hpp>
#endif

namespace {
constexpr quint16 Port = 20868;
constexpr int PathRole = Qt::UserRole;
constexpr int FolderRole = Qt::UserRole + 1;
bool writeFile(const QString &p, const QByteArray &v) {
    QSaveFile f(p);
    return f.open(QIODevice::WriteOnly) && f.write(v) == v.size() && f.commit();
}
QString folder() { return QCoreApplication::applicationDirPath(); }
QString cleanPath(const QFileInfo &info) {
    const auto canonical = info.canonicalFilePath();
    return QDir::cleanPath(QDir::fromNativeSeparators(canonical.isEmpty() ? info.absoluteFilePath() : canonical));
}
bool equalPath(QString a, QString b) { return a.compare(b,Qt::CaseInsensitive)==0; }
bool insidePath(const QString &candidate, QString parent) {
    if (equalPath(candidate,parent)) return true;
    if (!parent.endsWith('/')) parent += '/';
    return candidate.startsWith(parent,Qt::CaseInsensitive);
}
bool prohibitedSelection(const QString &path, bool directory) {
    const auto app = cleanPath(QFileInfo(folder()));
    const auto appExe = cleanPath(QFileInfo(QCoreApplication::applicationFilePath()));
    const auto win = cleanPath(QFileInfo(qEnvironmentVariable("SystemRoot","C:/Windows")));
    if (equalPath(path, appExe) || insidePath(path, app) || insidePath(path, win)) return true;
    if (directory && (QDir(path).isRoot() || insidePath(app,path) || insidePath(win,path))) return true;
    return false;
}
bool selectedPortReady() {
    QTcpSocket socket;
    socket.connectToHost("127.0.0.1",Port);
    const bool ready=socket.waitForConnected(80);
    socket.abort();
    return ready;
}
}

QString AppProxyPanel::selectionPath() { return folder()+"/AppProxySelection.json"; }
QString AppProxyPanel::stopPath() { return folder()+"/AppProxyStop.signal"; }
QString AppProxyPanel::statusPath() { return folder()+"/AppProxyWorkerStatus.json"; }

AppProxyPanel::AppProxyPanel(MainWindow *w): QWidget(w), window(w),history(QFileInfo(Configs::windowSettings->settings().fileName()).absolutePath()+"/fluxy-history.json") {
    const auto visual=StudioDesign::buildAppProxyPanel(this);
    list=visual.list; add=visual.add; addFolder=visual.addFolder; remove=visual.remove;
    start=visual.start; restart=visual.restart; stop=visual.stop;
    status=visual.status; selectionStatus=visual.selectionStatus;
    connect(findChild<QPushButton*>("studioAddProcess"),&QPushButton::clicked,this,&AppProxyPanel::pickProcess);

    QFile f(selectionPath());
    if(f.open(QIODevice::ReadOnly)){
        const auto entries=QJsonDocument::fromJson(f.readAll()).array();
        for(const auto &v:entries){
            const QFileInfo info(v.toString());
            if(info.exists()) insertSelection(v.toString(),info.isDir());
        }
    }
    connect(add,&QPushButton::clicked,this,[this]{
        const auto paths=QFileDialog::getOpenFileNames(this,tr("Выбор приложений"),{},tr("Программы (*.exe)"));
        for(const auto &p:paths) insertSelection(p,false);
        if(!writeSelection()) QMessageBox::warning(this,tr("Прокси приложений"),tr("Не удалось сохранить список."));
        updateSelectionStatus();
    });
    connect(addFolder,&QPushButton::clicked,this,[this]{
        auto path=QFileDialog::getExistingDirectory(this,tr("Выбор папки приложения"),{},QFileDialog::ShowDirsOnly);
        if(path.isEmpty()) return;
        if(!insertSelection(path,true)) {
            QMessageBox::warning(this,tr("Прокси приложений"),tr("Выберите папку программы. Нельзя добавить корень диска, системную папку, папку Fluxy или уже выбранную папку."));
            return;
        }
        if(!writeSelection()) QMessageBox::warning(this,tr("Прокси приложений"),tr("Не удалось сохранить список."));
        updateSelectionStatus();
    });
    connect(remove,&QPushButton::clicked,this,[this]{
        changeRows(true);
    });
    connect(list,&QListWidget::itemSelectionChanged,this,[this]{updateSelectionStatus();});
    connect(start,&QPushButton::clicked,this,[this]{requestStart();});
    connect(restart,&QPushButton::clicked,this,[this]{requestRestart();});
    connect(stop,&QPushButton::clicked,this,[this]{requestStop();});
    monitor.setInterval(500); connect(&monitor,&QTimer::timeout,this,[this]{tick();});
    setPhase(Idle,tr("Не подключено"));
    optionsSetup();
}

void AppProxyPanel::pickProcess(){
#ifdef Q_OS_WIN
    ShowyProcess::pick(this,[this](QString exe)->QString{
        if(state!=Idle && state!=Active)return tr("Дождитесь завершения переключения режима.");
        if(!insertSelection(exe,false))return tr("Приложение уже добавлено, недоступно или находится в системной папке.");
        if(!writeSelection()){
            delete list->takeItem(list->count()-1);return tr("Не удалось сохранить список.");
        }
        updateSelectionStatus();return {};
    });
#endif
}

AppProxyPanel::~AppProxyPanel() {
    qApp->removeNativeEventFilter(this);
    if(history.session.isValid()){collect(true);history.end(tr("Выход из Fluxy"));}
    history.save();
    monitor.stop();
    if(workerHandle && !token.isEmpty() && !workerExited()) writeFile(stopPath(),token.toUtf8());
    closeWorkerHandle();
}

QStringList AppProxyPanel::selection() const {
    QStringList paths;
    for(int i=0;i<list->count();++i) paths.append(list->item(i)->data(PathRole).toString());
    return paths;
}
bool AppProxyPanel::insertSelection(const QString &path,bool directory) {
    const QFileInfo info(path);
    if(!info.exists() || (directory?!info.isDir():(!info.isFile() || info.suffix().compare("exe",Qt::CaseInsensitive)))) return false;
    const auto p=cleanPath(info);
    if(prohibitedSelection(p,directory)) return false;
    for(const auto &existing:selection()) if(equalPath(existing,p)) return false;
    auto *item=new QListWidgetItem((directory?tr("Папка: "):tr("Приложение: "))+QDir::toNativeSeparators(p),list);
    item->setData(PathRole,p);
    item->setData(FolderRole,directory);
    if(Fluxy::animate(list))changeRows(false);
    item->setToolTip(directory?tr("Все EXE в этой папке и её подпапках"):QDir::toNativeSeparators(p));
    return true;
}
bool AppProxyPanel::writeSelection() {
    QJsonArray a;
    for(const auto &p:selection()) a.append(QDir::toNativeSeparators(p));
    return writeFile(selectionPath(),QJsonDocument(a).toJson(QJsonDocument::Compact));
}
bool AppProxyPanel::validateSelection() {
    if(list->count()==0){ status->setText(tr("Добавь хотя бы одно приложение или папку.")); return false; }
    for(int i=0;i<list->count();++i){
        auto *item=list->item(i);
        const auto p=item->data(PathRole).toString();
        const bool directory=item->data(FolderRole).toBool();
        const QFileInfo f(p);
        if(!f.exists() || (directory?!f.isDir():(!f.isFile() || f.suffix().compare("exe",Qt::CaseInsensitive)))
            || !equalPath(cleanPath(f),p) || prohibitedSelection(p,directory)){
            status->setText(tr("Проверь путь приложения или папки в строке %1.").arg(i+1)); return false;
        }
    }
    if(!writeSelection()){status->setText(tr("Не удалось сохранить список приложений.")); return false;}
    return true;
}
void AppProxyPanel::updateSelectionStatus() {
    const auto paths=selection();
    int folders=0;
    for(int i=0;i<list->count();++i) if(list->item(i)->data(FolderRole).toBool()) ++folders;
    QString message=tr("Приложений: %1 · Папок: %2").arg(paths.size()-folders).arg(folders);
    if((state==Active || state==WaitingWorker) && appliedSelection!=paths)
        message+=tr(" · Список изменён. Нажми «Перезапустить», чтобы применить изменения.");
    selectionStatus->setText(message);
    const bool editable=state==Idle || state==Active;
    add->setEnabled(editable); addFolder->setEnabled(editable);
    findChild<QPushButton*>("studioAddProcess")->setEnabled(editable);
    remove->setEnabled(editable && !list->selectedItems().isEmpty());
    start->setEnabled(state==Idle && !recovering() && !paths.isEmpty());
    restart->setEnabled(state==Active && !paths.isEmpty());
    stop->setEnabled(recovering() || (state==Starting && !cancelStarting) || state==WaitingWorker || state==Active || state==Switching || state==Guarded || state==StopPending);
}
void AppProxyPanel::setPhase(Phase p,const QString &message) {
    window->setProperty("fluxError",p==StopPending||(p==Idle&&!manualStop&&message!=tr("Не подключено")));
    if(p==Active||p==StopPending||(p==Idle&&message!=tr("Не подключено")))Fluxy::toast(window,message);
    Fluxy::busy(start,p==Starting||p==WaitingWorker);
    if(p==Active){
        lastServer=Configs::dataStore->started_id;wasActive=true;failures=0;testTicks=0;
        if(!history.session.isValid())history.begin();
    }
    if(p==StopPending || p==Active || (p==Idle && message!=tr("Не подключено")))MW_show_log(QStringLiteral("[Fluxy] ")+message);
    state=p; status->setText(message); StudioDesign::setAppProxyVisualState(status,p==Active?"active":p==Idle?"idle":"pending"); StudioDesign::setAppModeState(window,p==Active,p!=Idle); updateSelectionStatus();
    if(p==Idle) monitor.stop(); else if(!monitor.isActive()) monitor.start();
}
void AppProxyPanel::requestStart() {
    retries=0;pendingServer=-1;
    window->setProperty("studioStartupHandled",true);
    beginStart(Configs::dataStore->started_id,false);
}
void AppProxyPanel::startupFailed(){
    if(state==Starting)finishSession(tr("Ядро не смогло запустить профиль."),false);
}
void AppProxyPanel::startConfigured(int id){
    if(state!=Idle || Configs::dataStore->prepare_exit || Configs::dataStore->started_id>=0)return;
    manualStop=false;
    auto profile=Configs::profileManager->GetProfile(id);
    if(!profile || profile->chain_link || !Configs::profileManager->GetGroup(profile->gid)
       || Configs::profileManager->GetGroup(profile->gid)->archive){
        setPhase(Idle,tr("Сервер автоподключения недоступен. Выберите его заново в настройках."));return;
    }
    if(retries==0&&Configs::windowSettings->settings().value("flux/fastest",false).toBool()){
        int bestMs=profile->latencyInt>0?profile->latencyInt:INT_MAX;
        for(const auto &[gid,group]:Configs::profileManager->groups){
            if(!group||group->archive)continue;
            for(int candidate:group->profiles){
                auto p=Configs::profileManager->GetProfile(candidate);
                if(p&&!p->chain_link&&p->latencyInt>0&&p->latencyInt<bestMs){
                    id=candidate;bestMs=p->latencyInt;
                }
            }
        }
        MW_show_log(tr("[Fluxy] Автоматический выбор сервера • №%1").arg(id));
    }
    beginStart(id,true);
}
void AppProxyPanel::beginStart(int id,bool automatic) {
#ifdef Q_OS_WIN
    if(state!=Idle)return;
    if(!validateSelection()){setPhase(Idle,status->text());return;}
    auto *d=Configs::dataStore;
    if(d->spmode_vpn || d->spmode_system_proxy || d->system_dns_set) {
        if(automatic){setPhase(Idle,tr("Автоподключение пропущено из-за TUN, системного прокси или System DNS."));return;}
        QMessageBox::warning(this,tr("Прокси приложений"),tr("Сначала отключи TUN, системный прокси и System DNS."));
        return;
    }
    auto prefs=Configs::windowSettings->settings();
    const bool tunMode=FluxRoutes::useTunEngine(prefs);
    if(tunMode){
        if(!window->get_elevated_permissions()){
            setPhase(Idle,tr("Для запуска App-Only TUN нужны права администратора Windows.")); return;
        }
    } else {
        if(!QFileInfo::exists(folder()+"/WinDivert.dll") || !QFileInfo::exists(folder()+"/WinDivert64.sys")){
            setPhase(Idle,tr("Отсутствуют файлы встроенного сетевого перехвата (WinDivert).")); return;
        }
        if(selectedPortReady() && !d->app_proxy_mode) {
            setPhase(Idle,tr("Локальный порт 20868 уже занят. Освободи его перед подключением.")); return;
        }
        if(!automatic && QMessageBox::question(this,tr("Прокси приложений"),
            tr("Будет запущен встроенный сетевой перехват (WinDivert) для выбранных путей. Windows может запросить права администратора. "
               "Другие приложения не выбираются автоматически. Уже открытые подключения могут потребовать перезапуска приложения."),
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
    }
    auto plan=FluxRoutes::make(selection(),prefs);
    plan.tunMode=tunMode;
    if(plan.ports.size()>64||plan.ids.values().contains(-2)){setPhase(Idle,tr("Проверьте правила серверов. Допускается до 64 разных серверов."));return;}
    FluxRoutes::publish(plan);
    sessionTunMode=tunMode;
    manualStop=false;requestedProfile=id;window->setProperty("fluxError",false);
    cancelStarting=false; restartPending=false; workerReportedStopped=false; stopMessage.clear();
    appliedSelection=selection();
    d->app_proxy_mode=true; elapsed.restart();
    setPhase(Starting,tunMode
        ?tr("Запускаю App-Only TUN для выбранных приложений…")
        :tr("Запускаю выбранный профиль и локальный SOCKS5 127.0.0.1:20868…"));
    window->profile_start(id,true);
#else
    status->setText(tr("Этот режим доступен только в Windows."));
#endif
}
void AppProxyPanel::launchWorker() {
#ifdef Q_OS_WIN
    if(!validateSelection()){ finishSession(status->text()); return; }
    closeWorkerHandle();
    token=QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto prefs=Configs::windowSettings->settings();auto plan=FluxRoutes::make(selection(),prefs);
    if(plan.ports!=FluxRoutes::current().ports){finishSession(tr("Изменены серверы приложений. Подключитесь заново."));return;}
    auto raw=plan.data();
    if(!writeFile(folder()+"/FluxySession.json",raw)){finishSession(tr("Не удалось сохранить маршруты сеанса."));return;}
    workerReportedStopped=false;
    const auto executable=QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QString args="--app-proxy-worker "+QString::number(QCoreApplication::applicationPid())+" "+token;
    args+=" "+QString::fromLatin1(QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex());
    auto path=executable.toStdWString(), argv=args.toStdWString(), dir=QDir::toNativeSeparators(folder()).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize=sizeof(info); info.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
    info.lpVerb=L"runas"; info.lpFile=path.c_str(); info.lpParameters=argv.c_str(); info.lpDirectory=dir.c_str(); info.nShow=SW_HIDE;
    monitor.stop(); // The elevation prompt can dispatch nested timer events.
    if(!ShellExecuteExW(&info)){finishSession(tr("Запуск встроенного перехвата отменён или не удался (Windows: %1).").arg(GetLastError()));return;}
    workerHandle=info.hProcess;
    appliedSelection=selection();
    elapsed.restart(); setPhase(WaitingWorker,tr("Ожидаю запуска встроенного сетевого перехвата…"));
    if(cancelStarting || manualStop)signalStop(false);
#endif
}
bool AppProxyPanel::workerExited() const {
#ifdef Q_OS_WIN
    return workerHandle && WaitForSingleObject(static_cast<HANDLE>(workerHandle),0)==WAIT_OBJECT_0;
#else
    return true;
#endif
}
void AppProxyPanel::closeWorkerHandle(){
#ifdef Q_OS_WIN
    if(workerHandle) CloseHandle(static_cast<HANDLE>(workerHandle));
#endif
    workerHandle=nullptr;
}
void AppProxyPanel::finishSession(const QString &message, bool stopCore) {
    change={};dispatchSwitch=false;monitor.setInterval(500);
    collect(true);
    if(history.session.isValid())history.end(message);
    if(wasActive&&!manualStop&&!Configs::dataStore->prepare_exit&&!restartPending)scheduleRecovery();
    wasActive=false;
    closeWorkerHandle(); restartPending=false; cancelStarting=false; workerReportedStopped=false; sessionTunMode=false;
    appliedSelection.clear(); token.clear();
    const bool had=Configs::dataStore->app_proxy_mode;
    Configs::dataStore->app_proxy_mode=false;
    setPhase(Idle,recovering()?message+tr(" Ожидаю восстановления. Для отмены нажмите «Отключить»."):message);
    if(stopCore && had && Configs::dataStore->started_id>=0) window->profile_stop(false,false,true);
}
bool AppProxyPanel::signalStop(bool relaunch,const QString &message) {
    if(token.isEmpty()) return false;
    if(!writeFile(stopPath(),token.toUtf8())){
        restartPending=false;
        status->setText(tr("Не удалось записать сигнал остановки. Повтори попытку."));
        return false;
    }
    restartPending=relaunch;
    stopMessage=message;
    elapsed.restart();
    setPhase(Stopping,relaunch?tr("Перезапускаю встроенный перехват с новым списком…"):tr("Останавливаю встроенный перехват…"));
    return true;
}
void AppProxyPanel::switchServer(int id){
    if(state!=Active || manualStop || Configs::dataStore->prepare_exit)return;
    const auto current=Configs::dataStore->started_id;
    if(id==current){Fluxy::toast(window,tr("Этот сервер уже подключён."));return;}
    const auto profile=Configs::profileManager->GetProfile(id);
    const auto group=profile?Configs::profileManager->GetGroup(profile->gid):nullptr;
    if(profile && profile->IsFullConfig()){
        Fluxy::toast(window,tr("Полный конфиг несовместим с режимом приложений. Выберите отдельный сервер."));return;
    }
    if(!group || group->archive || profile->chain_link || !Configs::dataStore->core_running || current<0){
        Fluxy::toast(window,tr("Выберите доступный сервер или целую цепочку."));return;
    }
    if(sessionTunMode){
        requestedProfile=id;
        Configs::windowSettings->settings().setValue("flux/miniServer",requestedProfile);
        elapsed.restart();
        setPhase(Starting,tr("Меняю сервер App-Only TUN…"));
        window->profile_start(id,true);
        return;
    }
    advanceSwitch(change.begin(current,id));
}

bool AppProxyPanel::consumeSwitchStart(int id){
    if(!dispatchSwitch || change.target!=id || manualStop || state!=Switching)return false;
    dispatchSwitch=false;
    return true;
}

void AppProxyPanel::switchFinished(int id){
    if(state==Switching)advanceSwitch(change.started(id));
}

void AppProxyPanel::advanceSwitch(Fluxy::ProfileSwitch::Action action){
    using S=Fluxy::ProfileSwitch;
    switch(action){
    case S::None:return;
    case S::Pause:
    case S::Resume:{
        const bool pause=action==S::Pause;
        if(pause)changeNonce=QUuid::createUuid().toString(QUuid::Id128);
        const auto command=token+"|"+changeNonce+(pause?"|pause":"|resume");
        if(!writeFile(folder()+"/FluxySwitch.signal",command.toUtf8())){
            if(pause && !change.restoring){
                change={};Fluxy::toast(window,tr("Не удалось приостановить перехват. Сервер не изменён."));return;
            }
            advanceSwitch(S::Hold);return;
        }
        elapsed.restart();
        setPhase(Switching,change.restoring?tr("Возвращаю прежний сервер…"):tr("Меняю сервер приложений…"));
        monitor.setInterval(125);
        if(pause)Fluxy::toast(window,status->text());
        return;
    }
    case S::Start:
        if(!Configs::dataStore->core_running || Configs::dataStore->prepare_exit){advanceSwitch(S::Hold);return;}
        elapsed.restart();dispatchSwitch=true;
        window->profile_start(change.target,true);
        if(dispatchSwitch){dispatchSwitch=false;switchFinished(-1);}
        return;
    case S::Connected:
    case S::Restored:
        monitor.setInterval(500);
        requestedProfile=change.target;
        Configs::windowSettings->settings().setValue("flux/miniServer",requestedProfile);
        setPhase(Active,action==S::Connected?tr("Сервер приложений изменён."):tr("Новый сервер недоступен. Возвращён прежний сервер."));
        return;
    case S::Hold:
        monitor.setInterval(500);change.phase=S::Held;holdRoutes();return;
    case S::Stop:
        monitor.setInterval(500);signalStop(false);return;
    }
}

void AppProxyPanel::requestRestart() {
    if(state!=Active || !validateSelection()) return;
    auto prefs=Configs::windowSettings->settings();
    if(sessionTunMode){
        const int id=requestedProfile>=0?requestedProfile:Configs::dataStore->started_id;
        auto plan=FluxRoutes::make(selection(),prefs);
        plan.tunMode=true;
        if(plan.ports.size()>64||plan.ids.values().contains(-2)){Fluxy::toast(window,tr("Проверьте правила серверов."));return;}
        FluxRoutes::publish(plan);
        appliedSelection=selection();
        elapsed.restart();
        setPhase(Starting,tr("Перезапускаю App-Only TUN с новым списком…"));
        window->profile_start(id,true);
        return;
    }
    if(FluxRoutes::make(selection(),prefs).ports!=FluxRoutes::current().ports){
        Fluxy::toast(window,tr("Для смены серверов отключите и подключите приложения заново."));return;
    }
    signalStop(true);
}
void AppProxyPanel::requestStop() {
    manualStop=true;pendingServer=-1;resumed=false;wasSleeping=false;
    window->setProperty("studioStartupHandled",true);
    if(state==Idle){setPhase(Idle,tr("Отключено пользователем."));return;}
    restartPending=false;
    if(sessionTunMode){
        finishSession(tr("Отключено пользователем."),true);
        return;
    }
    if(state==Stopping)return;
    if(state==Switching){
        status->setText(tr("Отменяю смену сервера…"));
        advanceSwitch(change.cancel());return;
    }
    if(state==Starting){
        cancelStarting=true; restartPending=false;
        setPhase(Starting,tr("Отменяю подключение при завершении запуска профиля…"));
        return;
    }
    signalStop(false);
}
void AppProxyPanel::holdRoutes(){
    if(state==Guarded)return;
    const auto message=tr("Сервер недоступен. Перехват сохранён. Закройте приложения перед отключением.");
    writeFile(folder()+"/FluxyHold.signal",token.toUtf8());
    if(history.session.isValid()){collect(true);history.end(message);}
    wasActive=false;window->setProperty("fluxError",true);
    setPhase(Guarded,message);Fluxy::toast(window,message);MW_show_log(message);
}
void AppProxyPanel::backendStopped(){
    if(sessionTunMode){
        if(state==Starting)finishSession(tr("Профиль остановился до запуска App-Only TUN."),false);
        else if(state!=Idle)finishSession(tr("Профиль остановился. App-Only TUN отключён."),false);
        return;
    }
    if(state==Switching){
        if(manualStop)advanceSwitch(Fluxy::ProfileSwitch::Stop);
        else advanceSwitch(Fluxy::ProfileSwitch::Hold);
        return;
    }
    restartPending=false;
    if(state==Active&&!manualStop&&!Configs::dataStore->prepare_exit&&!FluxRoutes::current().ports.isEmpty()){holdRoutes();return;}
    if(state==Starting){finishSession(tr("Профиль остановился до запуска перехвата."),false);return;}
    if(state==Active || state==WaitingWorker || state==StopPending || state==Stopping)
        signalStop(false,tr("Профиль остановился. Перехват отключён."));
}
void AppProxyPanel::tick(){
    if(state==Starting){
        const auto running=Configs::dataStore->started_id;
        const bool ready=running>=0 && (requestedProfile<0 || requestedProfile==running) && (sessionTunMode || selectedPortReady());
        if(ready){
            if(cancelStarting) finishSession(tr("Подключение отменено."));
            else if(sessionTunMode){
                appliedSelection=selection();
                setPhase(Active,tr("Подключено: App-Only TUN активен. Выбранные приложения идут через прокси, остальные — напрямую."));
            } else launchWorker();
        }else if(elapsed.elapsed()>20000){
            finishSession(cancelStarting?tr("Подключение отменено."):(sessionTunMode
                ?tr("App-Only TUN не запустился. Проверьте профиль и права администратора в журнале Fluxy.")
                :tr("Локальный SOCKS5 не запустился. Проверьте выбранный профиль в журнале Fluxy.")));
        }
        return;
    }
    if(sessionTunMode){
        if(state==Active && Configs::dataStore->started_id<0) backendStopped();
        return;
    }

    QFile f(statusPath()); QJsonObject msg;
    if(f.open(QIODevice::ReadOnly)) msg=QJsonDocument::fromJson(f.readAll()).object();
    const bool matching=msg["token"].toString()==token;
    const auto outcome=matching?msg["status"].toString():QString();
    const auto detail=matching?msg["detail"].toString():QString();
    if(outcome=="guarded"&&(state==Active||state==WaitingWorker))holdRoutes();
    if(outcome=="active" && state==WaitingWorker && !workerExited()){
        setPhase(Active,tr("Подключено: встроенный прокси приложений активен. TUN и системный прокси выключены.")
                       +(detail.isEmpty()?QString():"\n"+detail));
        return;
    }
    if(outcome=="stopped") workerReportedStopped=true;
    if(outcome=="error" && state!=Stopping && state!=StopPending){
        stopMessage=detail.isEmpty()?tr("Встроенный перехват сообщил об ошибке."):detail;
        // Worker failure must not silently mark the session idle while its process is alive.
        if(workerExited()){finishSession(stopMessage);return;}
        signalStop(false,stopMessage);
        return;
    }
    // A worker's process exit means its WinDivert handles are closed. If the
    // shell did not return a handle, only the matching final status is accepted.
    if(workerExited() || (workerReportedStopped && !workerHandle) || (outcome=="error" && !workerHandle)){
        if(restartPending && (state==Stopping || state==StopPending) && (outcome=="stopped" || workerReportedStopped)){
            collect(true);closeWorkerHandle(); restartPending=false;
            if(Configs::dataStore->started_id<0 || !selectedPortReady()){
                finishSession(tr("Профиль SOCKS5 остановился. Снова подключи приложения.")); return;
            }
            launchWorker(); return;
        }
        QString message=stopMessage;
        if(message.isEmpty()){
            if(outcome=="error") message=detail.isEmpty()?tr("Ошибка встроенного перехвата."):detail;
            else if(manualStop) message=tr("Отключено пользователем.");
            else {
                message=tr("Перехват неожиданно завершился.");
#ifdef Q_OS_WIN
                DWORD code=0;
                if(workerHandle && GetExitCodeProcess(static_cast<HANDLE>(workerHandle),&code))
                    message+=tr(" Код Windows %1.").arg(code);
#endif
            }
        }
        finishSession(message);return;
    }

    if(state==Switching){
        using S=Fluxy::ProfileSwitch;
        if(outcome=="guarded"){advanceSwitch(S::Hold);return;}
        if(change.phase==S::Starting){
            if(elapsed.elapsed()>20000)status->setText(tr("Ожидаю завершения запроса ядра. Перехват приостановлен."));
            return;
        }
        if(outcome=="paused" && detail==changeNonce && change.phase==S::Pausing)
            advanceSwitch(change.paused());
        else if(outcome=="active" && detail==changeNonce && change.phase==S::Probing)
            advanceSwitch(Configs::dataStore->started_id==change.target?change.ready():change.failed());
        else if(elapsed.elapsed()>10000)advanceSwitch(change.failed());
        return;
    }
    if(state==Active && Configs::dataStore->started_id<0){
        backendStopped();return;
    }
    if(state==WaitingWorker && elapsed.elapsed()>35000){
        signalStop(false,tr("Нет подтверждения запуска перехвата. Подключение отменено."));
    }else if(state==Stopping && elapsed.elapsed()>35000){
        setPhase(StopPending,tr("Нет подтверждения остановки. Повтори «Отключить»; новый сеанс пока не запускается."));
    }
}

namespace {
auto fluxPrefs(){return Configs::windowSettings->settings();}
QString shellCommand(){
    auto exe=QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    auto *data=Configs::dataStore;
    QString profile=data->flag_use_appdata?" -appdata":" -portable";
    if(data->flag_use_appdata&&!data->appdataDir.isEmpty())profile+=" \""+QDir::cleanPath(data->appdataDir)+"\"";
    return "\""+exe+"\""+profile+" -deeplink \"fluxy-local-add:%1\"";
}
QString shellBranch(QString kind){
    auto hash=QCryptographicHash::hash(shellCommand().toUtf8(),QCryptographicHash::Sha256).toHex().left(12);
    return "HKEY_CURRENT_USER\\Software\\Classes\\"+kind+"\\shell\\Fluxy-"+hash;
}
bool shellEnabled(){
    QSettings root("HKEY_CURRENT_USER\\Software",QSettings::NativeFormat);
    auto key=shellBranch("exefile").section('\\',2).replace('\\','/');
    return root.value(key+"/command/Default")==shellCommand();
}
bool configureShell(bool on){
    for(auto kind:{"exefile","lnkfile"}){
        QSettings key(shellBranch(kind),QSettings::NativeFormat);
        const auto cmd=key.value("command/Default").toString();
        if(!cmd.isEmpty()&&cmd!=shellCommand())return false;
        if(on){
            key.setValue("Default","Добавить в Fluxy");
            key.setValue("Icon",QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
            key.setValue("command/Default",shellCommand());
        }else if(cmd==shellCommand()){
            key.remove("command/Default");key.remove("Icon");key.remove("Default");key.sync();
            if(key.allKeys().isEmpty()){
                auto path=shellBranch(kind);QSettings parent(path.left(path.lastIndexOf('\\')),QSettings::NativeFormat);
                parent.remove(path.mid(path.lastIndexOf('\\')+1));parent.sync();
            }
        }
        key.sync();if(key.status()!=QSettings::NoError)return false;
    }
    return shellEnabled()==on;
}
bool runningProgram(QString path){
    if(path.isEmpty())return false;
    HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(h==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W e{};e.dwSize=sizeof(e);bool found=false;auto name=QFileInfo(path).fileName();
    if(Process32FirstW(h,&e))do{
        if(name.compare(QString::fromWCharArray(e.szExeFile),Qt::CaseInsensitive))continue;
        HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID);if(!proc)continue;
        std::wstring buf(32768,0);DWORD n=DWORD(buf.size());
        if(QueryFullProcessImageNameW(proc,0,buf.data(),&n))found=equalPath(cleanPath(QFileInfo(QString::fromWCharArray(buf.data(),n))),path);
        CloseHandle(proc);
        if(found)break;
    }while(Process32NextW(h,&e));
    CloseHandle(h);return found;
}
}
void AppProxyPanel::changeRows(bool removing){
    QList<QPersistentModelIndex> targets;
    if(removing){for(auto *item:list->selectedItems())targets<<list->indexFromItem(item);}
    else if(list->count())targets<<list->model()->index(list->count()-1,0);
    auto step=[this,targets](QVariant height){
        for(const auto &idx:targets)if(idx.isValid())list->model()->setData(idx,height,Qt::UserRole+2);
        list->doItemsLayout();
    };
    auto finish=[this,targets]{
        for(auto idx:targets)if(idx.isValid())delete list->takeItem(idx.row());
        if(!writeSelection())QMessageBox::warning(this,"Fluxy",tr("Не удалось сохранить список."));
        updateSelectionStatus();
    };
    if(!Fluxy::animate(list)){if(removing)finish();return;}
    step(removing?52:1);
    auto *a=Fluxy::tween(list,removing?52:1,removing?1:52,step);
    if(removing)connect(a,&QVariantAnimation::finished,this,finish);
}
void AppProxyPanel::restoreSet(QStringList paths){
    auto old=selection();list->clear();
    for(auto path:paths)if(!insertSelection(path,QFileInfo(path).isDir())){
        list->clear();for(auto p:old)insertSelection(p,QFileInfo(p).isDir());
        Fluxy::toast(window,tr("Набор не применён. Проверьте пути."));return;
    }
    if(!writeSelection()){
        list->clear();for(auto p:old)insertSelection(p,QFileInfo(p).isDir());
        Fluxy::toast(window,tr("Не удалось сохранить набор."));
    }
    updateSelectionStatus();
}
void AppProxyPanel::importFiles(QStringList files){
    if(state!=Idle&&state!=Active)return;
    int count=list->count();
    for(QString path:files){
        if(!QDir::isAbsolutePath(path)||QDir::fromNativeSeparators(path).startsWith("//"))continue;
        if(path.endsWith(".lnk",Qt::CaseInsensitive))path=QFileInfo(path).symLinkTarget();
        if(!path.endsWith(".exe",Qt::CaseInsensitive)||QDir::fromNativeSeparators(path).startsWith("//"))continue;
        insertSelection(path,false);
    }
    if(count==list->count()){Fluxy::toast(window,tr("Нет новых доступных EXE. Проверьте ярлык или список."));return;}
    if(!writeSelection()){while(list->count()>count)delete list->takeItem(count);Fluxy::toast(window,tr("Не удалось сохранить список."));}
    else Fluxy::toast(window,tr("Добавлено программ • %1").arg(list->count()-count));
    updateSelectionStatus();
}
void AppProxyPanel::addFromShell(QString path){
    if(!shellEnabled()||!QDir::isAbsolutePath(path))return;
    window->showNormal();window->raise();StudioDesign::navigate(window,"apps");
    QMessageBox box(QMessageBox::Question,"Fluxy",tr("Добавить программу в список?\n%1").arg(path),QMessageBox::Yes|QMessageBox::No,window);
    box.setTextFormat(Qt::PlainText);box.setDefaultButton(QMessageBox::No);
    if(box.exec()==QMessageBox::Yes)importFiles({path});
}
bool AppProxyPanel::eventFilter(QObject*obj,QEvent*e){
    if(e->type()==QEvent::DragEnter||e->type()==QEvent::Drop){
        auto *drop=static_cast<QDropEvent*>(e);QStringList files;
        for(auto url:drop->mimeData()->urls())if(url.isLocalFile()&&(url.path().endsWith(".exe",Qt::CaseInsensitive)||url.path().endsWith(".lnk",Qt::CaseInsensitive)))files<<url.toLocalFile();
        if(!files.isEmpty()){
            drop->setDropAction(Qt::CopyAction);drop->accept();if(e->type()==QEvent::Drop)importFiles(files);return true;
        }
    }
    return QWidget::eventFilter(obj,e);
}
void AppProxyPanel::collect(bool final){
    if(!token.isEmpty())history.ingest(token,Fluxy::readJson(folder()+"/FluxyTraffic.json"),final);
    for(int i=0;i<list->count();++i){
        auto *item=list->item(i);auto path=item->data(PathRole).toString();qint64 total=0;
        if(!final&&history.previous==token&&!token.isEmpty())for(auto it=history.last.constBegin();it!=history.last.constEnd();++it){
            auto name=QDir::fromNativeSeparators(it.key());
            if(equalPath(name,path)||(item->data(FolderRole).toBool()&&insidePath(name,path))){
                auto bytes=it.value().toArray();total+=bytes[0].toInteger()+bytes[1].toInteger();
            }
        }
        item->setData(Qt::UserRole+3,total?QLocale().formattedDataSize(total,1):QString());
    }
}
void AppProxyPanel::coreReady(){readyCore=true;}
void AppProxyPanel::coreLost(){readyCore=false;if(busy())backendStopped();}
void AppProxyPanel::scheduleRecovery(){
    if(manualStop||retries>=1||Configs::dataStore->prepare_exit)return;
    if(wasSleeping&&!resumed)return;
    auto prefs=fluxPrefs();
    int server=resumed?lastServer:prefs.value("flux/backup",-1).toInt();
    if(server<0||(!resumed&&server==lastServer))return;
    pendingServer=server;retryTicks=0;
    if(state==Idle)setPhase(Idle,tr("Ожидаю восстановления. Для отмены нажмите «Отключить»."));
    MW_show_log(tr("[Fluxy] Запланирована одна попытка восстановления подключения."));
}
bool AppProxyPanel::nativeEventFilter(const QByteArray&,void *msg,qintptr*){
    auto *event=static_cast<MSG*>(msg);
    if(event->message==WM_POWERBROADCAST){
        if(event->wParam==PBT_APMSUSPEND){
            wasSleeping=state==Active&&!manualStop&&fluxPrefs().value("flux/resume",false).toBool();
            if(wasSleeping){collect();history.save();}
        }
        if(event->wParam==PBT_APMRESUMEAUTOMATIC&&wasSleeping&&!manualStop){
            resumed=true;
            if(state==Idle)scheduleRecovery();
            QTimer::singleShot(30000,this,[this]{resumed=wasSleeping=false;});
        }
    }
    return false;
}
void AppProxyPanel::recordTest(int id,int latency){
    setProperty("fluxLastTest",QVariantList{id,latency,QDateTime::currentMSecsSinceEpoch()});
    history.append("ping",{Fluxy::History::time(),id,latency});history.save();
    if(state!=Active||id!=lastServer||manualStop)return;
    if(latency>0){failures=0;return;}
    auto backup=fluxPrefs().value("flux/backup",-1).toInt();
    if(backup>=0&&backup!=id&&retries==0&&++failures>=3 &&
       Configs::profileManager->GetProfile(backup) &&
       Configs::profileManager->GetGroup(Configs::profileManager->GetProfile(backup)->gid) &&
       !Configs::profileManager->GetGroup(Configs::profileManager->GetProfile(backup)->gid)->archive)
    {
        if(!FluxRoutes::current().ports.isEmpty())holdRoutes();
        else signalStop(false,tr("Сервер не ответил на три теста подряд."));
    }
}
void AppProxyPanel::smartTick(){
    if(Configs::dataStore->prepare_exit)return;
    if(state==Active){
        const int tick=property("statsTick").toInt()+1;
        if(tick>=3)collect();
        setProperty("statsTick",tick%3);
        if(++testTicks>=30){testTicks=0;
            auto backup=fluxPrefs().value("flux/backup",-1).toInt();
            if(backup>=0&&backup!=lastServer&&!manualStop&&!retries)window->fluxTest();
        }
    }
    if(manualStop)return;
    if(pendingServer>=0){
        if(++retryTicks>15){pendingServer=-1;setPhase(Idle,tr("Истекло время ожидания восстановления."));return;}
        if(retryTicks>=3&&state==Idle&&readyCore&&Configs::dataStore->core_running&&Configs::dataStore->started_id<0){
            int id=pendingServer;pendingServer=-1;++retries;resumed=wasSleeping=false;
            startConfigured(id);
        }
        return;
    }
    if(state!=Idle||Configs::dataStore->started_id>=0||!readyCore||!Configs::dataStore->core_running)return;
    auto p=fluxPrefs();auto trigger=p.value("flux/trigger").toString();
    if(trigger.isEmpty()||!selection().contains(trigger,Qt::CaseInsensitive))return;
    bool running=runningProgram(trigger);
    if(!seenTrigger&&running){int id=p.value("flux/triggerServer",-1).toInt();if(id>=0){retries=0;startConfigured(id);}}
    seenTrigger=running;
}
void AppProxyPanel::updateCompact(bool on){
    auto *side=window->findChild<QFrame*>("studioSidebar");if(!side)return;
    bool wasCompact=window->property("fluxCompact").toBool();
    window->setProperty("fluxCompact",on);
    if(on&&!wasCompact){
        if(!fluxPrefs().contains("flux/fullGeometry"))fluxPrefs().setValue("flux/fullGeometry",window->saveGeometry());
        if(window->isMaximized())window->setWindowState(window->windowState()&~Qt::WindowMaximized);
        window->resize(680,500);
    }else if(!on&&wasCompact){
        auto saved=fluxPrefs().value("flux/fullGeometry").toByteArray();
        if(saved.isEmpty()||!window->restoreGeometry(saved))window->resize(1070,610);
        fluxPrefs().remove("flux/fullGeometry");
    }
    side->setFixedWidth(on?72:194);
    for(auto*b:side->findChildren<QPushButton*>("studioNav")){
        b->setText(on?QString():QStringLiteral("  ")+b->accessibleName());b->setToolTip(b->accessibleName());
        b->setStyleSheet(on?"padding:0px;text-align:center;min-height:36px;":"");
    }
    if(auto *brand=side->findChild<QLabel*>("studioBrand"))brand->setHidden(on);
    if(auto *mark=side->findChild<QLabel*>("studioMark"))mark->setHidden(on);
}
namespace {
bool applyBackdrop(QWidget*,bool,bool);
void cleanupUpdateLeftovers(){
    const QDir root(folder());
    const QRegularExpression autoBackup(QStringLiteral("^Fluxy-Backup-\\d{8}-\\d{6}-.+$"));
    const auto entries = root.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const auto &info : entries) {
        if (info.isSymLink()) continue;
#ifdef Q_OS_WIN
        const DWORD attrs = GetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(info.absoluteFilePath()).utf16()));
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
#endif
        const QString name = info.fileName();
        if (name.startsWith(QStringLiteral(".fluxy-update-")) || autoBackup.match(name).hasMatch()) {
            QDir(info.absoluteFilePath()).removeRecursively();
        }
    }
}
}
void AppProxyPanel::optionsSetup(){
    if(fluxPrefs().value("flux/mica",false).toBool())
        QTimer::singleShot(0,this,[this]{applyBackdrop(window,true,fluxPrefs().value("flux/light").toBool());});
    QTimer::singleShot(3000,this,[]{cleanupUpdateLeftovers();});
    readyCore=window->property("studioCoreReady").toBool();
    for(QWidget*area:QList<QWidget*>{this,list->viewport(),list,window}){
        area->setAcceptDrops(true);area->installEventFilter(this);
    }
    qApp->installNativeEventFilter(this);
    connect(window->findChild<QPushButton*>("fluxActions"),&QPushButton::clicked,this,[this]{options(window->property("fluxPage")=="servers"?1:2);});
    connect(window->findChild<QPushButton*>("fluxMiniOpen"),&QPushButton::clicked,this,&AppProxyPanel::mini);
    connect(window->findChild<QPushButton*>("fluxPets"),&QPushButton::clicked,this,&AppProxyPanel::petStudio);
    connect(window->findChild<QPushButton*>("fluxTools"),&QPushButton::clicked,this,&AppProxyPanel::toolsDialog);
    connect(findChild<QPushButton*>("fluxLibrary"),&QPushButton::clicked,this,[this]{library();});
    connect(findChild<QPushButton*>("fluxBrowser"),&QPushButton::clicked,this,[this]{library(true);});
    connect(window->findChild<QPushButton*>("fluxDiagnose"),&QPushButton::clicked,this,[this]{diagnostics(true);});
    connect(window->findChild<QPushButton*>("fluxStats"),&QPushButton::clicked,this,[this]{history.display(window);});
    connect(window->findChild<QPushButton*>("fluxOptions"),&QPushButton::clicked,this,[this]{options();});
    QTimer::singleShot(0,this,[this]{updateCompact(fluxPrefs().value("flux/compact",false).toBool());});
    connect(&smart,&QTimer::timeout,this,&AppProxyPanel::smartTick);smart.start(2000);
}

#include <nekobox/ui/setting/ThemeManager.hpp>
#include <QLibrary>
namespace {
bool applyBackdrop(QWidget *w,bool on,bool light){
    using DwmFn=HRESULT(WINAPI*)(HWND,DWORD,LPCVOID,DWORD);
    static auto attr=reinterpret_cast<DwmFn>(QLibrary::resolve("dwmapi","DwmSetWindowAttribute"));
    if(!attr)return false;
    auto hwnd=reinterpret_cast<HWND>(w->winId());DWORD dark=!light,style=on?2:1;
    attr(hwnd,20,&dark,sizeof(dark));
    bool ok=SUCCEEDED(attr(hwnd,38,&style,sizeof(style)));
    w->setProperty("fluxMica",on&&ok);
    return ok;
}
}
void AppProxyPanel::options(int tab){
    auto prefs=fluxPrefs();
    QDialog d(window);d.setWindowTitle("Fluxy • Параметры");d.resize(532,432);
    auto *box=new QVBoxLayout(&d);box->setContentsMargins(15,14,15,14);box->setSpacing(12);
    auto *tabs=new QTabWidget;box->addWidget(tabs);
    auto page=[tabs](QString name){
        auto *w=new QWidget;auto *f=new QFormLayout(w);f->setSpacing(10);f->setContentsMargins(14,15,14,14);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);tabs->addTab(w,name);return f;
    };
    auto note=[](QFormLayout*f,QString text){auto*l=new QLabel(text);l->setWordWrap(true);l->setTextFormat(Qt::PlainText);f->addRow(l);return l;};
    auto choice=[](QFormLayout*f,QString name,QStringList items={}){
        auto *c=new QComboBox;c->addItems(items);c->setMinimumContentsLength(12);c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        f->addRow(name,c);return c;
    };
    auto check=[&](QFormLayout*f,QString text,QString key){
        auto*c=new QCheckBox(text);c->setChecked(prefs.value("flux/"+key,false).toBool());f->addRow(c);return c;
    };
    auto *look=page("Вид");
    auto *theme=choice(look,"Тема",{"Тёмная","Светлая"});theme->setCurrentIndex(prefs.value("flux/light",false).toBool());
    auto *motion=choice(look,"Анимации",{"Отключены","Мягкие","Полные"});motion->setCurrentIndex(Fluxy::motion());
    QColor color(prefs.value("flux/accent","#65e5bd").toString());
    auto *accent=new QPushButton(color.name());look->addRow("Акцент",accent);
    bool picked=false;
    auto *presetColor=choice(look,"Палитра",{"Свой цвет","Mint","Lavender","Ocean","Rose","Sunset"});
    connect(presetColor,&QComboBox::activated,&d,[&](int i){
        if(i>0){color=QColor(QStringList{"","#65e5bd","#b6a4ff","#64bbff","#ff8eb6","#ffa16b"}.at(i));picked=true;accent->setText(color.name());}
    });
    connect(accent,&QPushButton::clicked,&d,[&]{auto c=QColorDialog::getColor(color,&d,"Цвет Fluxy");if(c.isValid()){picked=true;color=c;accent->setText(c.name());}});
    auto *mica=check(look,"Mica в Windows 11, если поддерживается","mica");
    auto *compact=check(look,"Компактное окно и узкая боковая панель","compact");
    auto *holiday=check(look,"Праздничная шапка круглый год","holiday");
    auto *servers=page("Серверы");
    auto *server=choice(servers,"Сервер");auto *star=new QPushButton("В избранное");star->setMinimumWidth(185);
    auto *best=new QPushButton("Лучшая задержка");servers->addRow(star,best);
    auto *favOnly=new QCheckBox("Только избранные");servers->addRow(favOnly);
    auto *query=new QLineEdit;query->setPlaceholderText("Имя сервера или группы");query->setClearButtonEnabled(true);servers->insertRow(0,query);
    auto *use=new QPushButton(state==Active?"Сменить сервер":"Подключить приложения");servers->addRow(use);
    note(servers,"Выбор по последнему успешному тесту. Для новых замеров запустите тест на странице серверов.");
    auto *sets=page("Наборы");
    auto *preset=choice(sets,"Набор",{"Игры","Работа","Браузер","Общение"});
    auto *members=new QListWidget;members->setMaximumHeight(145);sets->addRow(members);
    auto *storeSet=new QPushButton("Сохранить текущие");auto *loadSet=new QPushButton("Применить");
    sets->addRow(storeSet,loadSet);
    note(sets,"Сохраняются выбранные EXE и папки. Применение заменяет список при отключённом прокси.");
    auto presetKey=[&]{return "flux/set"+QString::number(preset->currentIndex());};
    auto showSet=[&]{
        members->clear();auto paths=prefs.value(presetKey()).toStringList();
        for(auto path:paths){auto *item=new QListWidgetItem(QFileInfo(path).fileName(),members);item->setToolTip(path);}
        loadSet->setEnabled(!paths.isEmpty()&&state==Idle);storeSet->setEnabled(hasSelection());
    };
    connect(preset,&QComboBox::currentIndexChanged,&d,showSet);showSet();
    connect(storeSet,&QPushButton::clicked,&d,[&]{
        if(prefs.contains(presetKey())&&QMessageBox::question(&d,"Fluxy","Заменить сохранённый набор?")!=QMessageBox::Yes)return;
        prefs.setValue(presetKey(),selection());prefs.sync();showSet();
    });
    connect(loadSet,&QPushButton::clicked,&d,[&]{if(state==Idle){restoreSet(prefs.value(presetKey()).toStringList());d.reject();}});
    auto *autoPage=page("Автоматика");
    auto *fastest=check(autoPage,"При автозапуске выбирать наименьшую задержку","fastest");
    fastest->setToolTip("Из всех доступных серверов по последним успешным тестам. Без замеров используется заданный сервер. Резерв и восстановление после сна сохраняют свой выбор.");
    auto *backup=choice(autoPage,"Резерв");backup->addItem("Выключен",-1);
    auto *resume=check(autoPage,"Восстановить сеанс после сна","resume");
    auto *trigger=choice(autoPage,"При запуске");trigger->addItem("Выключено",QString());
    for(auto path:selection())if(QFileInfo(path).isFile())trigger->addItem(QFileInfo(path).fileName(),path);
    trigger->setCurrentIndex(qMax(0,trigger->findData(prefs.value("flux/trigger"))));
    auto *primary=choice(autoPage,"Использовать");primary->addItem("Выберите сервер",-1);
    note(autoPage,"Проверка резерва раз в минуту. Ручная остановка отменяет восстановление.");
    auto *os=page("Windows");
    auto *engine=choice(os,"Режим перехвата",{"App-Only TUN (рекомендуется)","WinDivert (классический)"});
    engine->setItemData(0,"tun");engine->setItemData(1,"windivert");
    engine->setCurrentIndex(FluxRoutes::useTunEngine(prefs)?0:1);
    note(os,"App-Only TUN использует встроенный wintun (sing-box): проксирует только выбранные приложения (TCP, UDP/голос и DNS), остальные идут напрямую и без конфликтов с античитами/Zapret. WinDivert оставлен как запасной режим без виртуального адаптера. Изменение применится при следующем подключении.");
    auto *shell=new QCheckBox("«Добавить в Fluxy» в меню EXE и ярлыков");shell->setChecked(shellEnabled());os->addRow(shell);
    auto *key=new QKeySequenceEdit(QKeySequence(prefs.value("flux/appsKey").toString()));key->setMaximumSequenceLength(1);key->setClearButtonEnabled(true);os->addRow("Прокси приложений",key);
    if(auto *field=key->findChild<QLineEdit*>())field->setPlaceholderText(tr("Нажмите сочетание"));
    note(os,"Глобальное сочетание подключает или отключает приложения. Остальные команды доступны через «Горячие клавиши». В Windows 11 пункт Проводника может находиться в расширенном меню.");
    auto stars=prefs.value("flux/stars").toStringList();
    struct Item{QString title;int id,ms;};QList<Item> rows;
    for(const auto &[gid,group]:Configs::profileManager->groups){
        if(!group||group->archive)continue;
        for(int id:group->profiles){
            auto p=Configs::profileManager->GetProfile(id);if(!p||p->chain_link)continue;
            auto title=QString("%1 • %2  №%3").arg(group->name,p->DisplayName()).arg(id);
            if(p->latencyInt>0)title+=QString(" • %1 мс").arg(p->latencyInt);
            rows.append(Item{title,id,p->latencyInt});backup->addItem(title,id);primary->addItem(title,id);
        }
    }
    backup->setCurrentIndex(qMax(0,backup->findData(prefs.value("flux/backup",-1))));
    primary->setCurrentIndex(qMax(0,primary->findData(prefs.value("flux/triggerServer",-1))));
    auto reload=[&]{
        auto initial=server->currentData();server->clear();
        for(const auto &row:rows){bool fav=stars.contains(QString::number(row.id));if((fav||!favOnly->isChecked())&&row.title.contains(query->text().trimmed(),Qt::CaseInsensitive))server->addItem((fav?"★ ":"")+row.title,row.id);}
        if(server->findData(initial)>=0)server->setCurrentIndex(server->findData(initial));
        star->setEnabled(server->count());best->setEnabled(server->count());use->setEnabled(server->count()&&(state==Active||(hasSelection()&&state==Idle&&Configs::dataStore->started_id<0)));
    };
    connect(server,&QComboBox::currentIndexChanged,&d,[&]{star->setText(stars.contains(server->currentData().toString())?"Убрать из избранного":"В избранное");});
    connect(query,&QLineEdit::textChanged,&d,reload);connect(favOnly,&QCheckBox::toggled,&d,reload);reload();
    connect(star,&QPushButton::clicked,&d,[&]{auto id=server->currentData().toString();if(!stars.removeAll(id))stars<<id;prefs.setValue("flux/stars",stars);prefs.sync();reload();});
    connect(best,&QPushButton::clicked,&d,[&]{
        int fastest=-1;
        for(auto row:rows)if(row.ms>0&&server->findData(row.id)>=0&&(fastest<0||row.ms<fastest)){fastest=row.ms;server->setCurrentIndex(server->findData(row.id));}
        if(fastest<0)QMessageBox::information(&d,"Fluxy","Нет успешных тестов в списке.");
    });
    connect(use,&QPushButton::clicked,&d,[&]{
        if(server->currentIndex()<0)return;
        if(state==Active){int id=server->currentData().toInt();d.reject();switchServer(id);return;}
        if(state==Idle&&Configs::dataStore->started_id<0){int id=server->currentData().toInt();d.reject();pendingServer=-1;retries=0;beginStart(id,false);}
    });
    tabs->setCurrentIndex(tab);
    auto *buttons=new QDialogButtonBox;box->addWidget(buttons);
    auto *apply=buttons->addButton("Применить настройки",QDialogButtonBox::AcceptRole);
    buttons->addButton("Закрыть",QDialogButtonBox::RejectRole);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    connect(apply,&QPushButton::clicked,&d,[&]{
        if(trigger->currentIndex()>0&&primary->currentIndex()==0){tabs->setCurrentWidget(autoPage->parentWidget());QMessageBox::warning(&d,"Fluxy","Выберите сервер для запуска программы.");return;}
        auto sequence=key->keySequence();auto shortcut=sequence.toString();
        auto *ds=Configs::dataStore;
        if(!shortcut.isEmpty()&&(!(sequence[0].keyboardModifiers()&(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier))||
            QStringList{ds->hotkey_mainwindow,ds->hotkey_group,ds->hotkey_route,ds->hotkey_system_proxy_menu,ds->hotkey_toggle_system_proxy}.contains(shortcut))){
            QMessageBox::warning(&d,"Fluxy","Выберите свободное сочетание с Ctrl, Alt или Win.");return;
        }
        if(shell->isChecked()!=shellEnabled()&&!configureShell(shell->isChecked())){QMessageBox::warning(&d,"Fluxy","Не удалось изменить меню Проводника.");return;}
        prefs.setValue("flux/motion",motion->currentIndex());prefs.setValue("flux/accent",color.name());prefs.setValue("flux/light",theme->currentIndex()==1);
        prefs.setValue("flux/holiday",holiday->isChecked());prefs.setValue("flux/compact",compact->isChecked());prefs.setValue("flux/mica",mica->isChecked());
        prefs.setValue("flux/fastest",fastest->isChecked());
        prefs.setValue("flux/backup",backup->currentData());prefs.setValue("flux/resume",resume->isChecked());
        prefs.setValue("flux/trigger",trigger->currentData());prefs.setValue("flux/triggerServer",primary->currentData());
        prefs.setValue("flux/engine",engine->currentData().toString());
        bool newKey=prefs.value("flux/appsKey").toString()!=shortcut;prefs.setValue("flux/appsKey",shortcut);
        prefs.sync();if(prefs.status()!=QSettings::NoError){QMessageBox::warning(&d,"Fluxy","Не удалось сохранить параметры.");return;}
        if(newKey)window->RegisterHotkey(false);
        if(picked)window->findChild<QCheckBox*>("studioAccentToggle")->setChecked(false);
        qApp->setProperty("fluxMotion",motion->currentIndex());qApp->setProperty("fluxHoliday",holiday->isChecked());
        if(auto *animal=dynamic_cast<StudioWindow::SidebarCat*>(window->findChild<QWidget*>("showySidebarCat")))animal->syncMotion();
        if(!motion->currentIndex()){
            for(auto *a:window->findChildren<QVariantAnimation*>("fluxMotion"))a->setCurrentTime(a->duration());
        }
        if(recovering()){pendingServer=-1;setPhase(Idle,tr("Восстановление отменено при изменении настроек."));}
        failures=0;
        d.accept();
        updateCompact(compact->isChecked());
        bool ok=applyBackdrop(window,mica->isChecked(),theme->currentIndex()==1);
        Configs::windowSettings->theme="Fluxy";Configs::windowSettings->Save();themeManager->ApplyTheme("Fluxy",true);
        Fluxy::toast(window,!ok&&mica->isChecked()?tr("Mica недоступна. Используется обычный фон."):tr("Настройки сохранены"));
    });
    d.exec();
}

#include <QPainter>
#include "FluxExtras.inc"

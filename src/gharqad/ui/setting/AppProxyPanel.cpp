#include <nekobox/ui/setting/AppTunGuard.hpp>
#include <nekobox/ui/setting/GuardSession.hpp>
#ifdef Q_OS_WIN
#include "GuardWorker.inc"
#include <nekobox/ui/setting/AppChildren.hpp>
#include <nekobox/sys/windows/guihelper.h>
#endif
#include <nekobox/ui/setting/AppProxyPanel.h>
#include <nekobox/ui/FluxRoutes.hpp>
#include <nekobox/ui/SettingsNavigation.hpp>
#include <QScreen>
#include <nekobox/ui/StudioAppProxyVisual.hpp>
#include <nekobox/ui/mainwindow.h>
#include <nekobox/dataStore/Database.hpp>
#include <nekobox/dataStore/DataStore.hpp>
#include <nekobox/sys/Settings.h>
#include <QMimeData>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFileIconProvider>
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
    enginePicker=visual.engine;
    connect(findChild<QPushButton*>("fluxNetworkOptions"),&QPushButton::clicked,this,[this]{options(4);});
    sessionEngine=visual.sessionEngine;
    connect(enginePicker,&QComboBox::activated,this,[this](int index){
        auto prefs=Configs::windowSettings->settings();
        const auto previous=prefs.value("flux/engine");
        prefs.setValue("flux/engine",enginePicker->itemData(index).toString());
        prefs.sync();
        if(prefs.status()!=QSettings::NoError){
            if(previous.isValid())prefs.setValue("flux/engine",previous);
            else prefs.remove("flux/engine");
            QMessageBox::warning(this,tr("Fluxy"),tr("Не удалось сохранить режим перехвата."));
        }
        refreshEngine();
    });
    connect(findChild<QPushButton*>("studioAddProcess"),&QPushButton::clicked,this,&AppProxyPanel::pickProcess);

    QFile f(selectionPath());
    if(f.open(QIODevice::ReadOnly)){
        const auto entries=QJsonDocument::fromJson(f.readAll()).array();
        for(const auto &v:entries){
            const QFileInfo info(v.toString());
            if(info.exists()) insertSelection(v.toString(),info.isDir());
        }
    }
    for(auto path:Configs::windowSettings->settings().value("flux/disabledApps").toStringList())
        if(insertSelection(path,QFileInfo(path).isDir()))list->item(list->count()-1)->setData(Qt::UserRole+4,true);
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
    for(int i=0;i<list->count();++i) if(!list->item(i)->data(Qt::UserRole+4).toBool())paths.append(list->item(i)->data(PathRole).toString());
    return paths;
}
bool AppProxyPanel::insertSelection(const QString &path,bool directory) {
    const QFileInfo info(path);
    if(!info.exists() || (directory?!info.isDir():(!info.isFile() || info.suffix().compare("exe",Qt::CaseInsensitive)))) return false;
    const auto p=cleanPath(info);
    if(prohibitedSelection(p,directory)) return false;
    for(int i=0;i<list->count();++i)if(equalPath(list->item(i)->data(PathRole).toString(),p))return false;
    auto *item=new QListWidgetItem((directory?tr("Папка: "):tr("Приложение: "))+QDir::toNativeSeparators(p),list);
    item->setData(PathRole,p);
    item->setIcon(QFileIconProvider().icon(info));
    item->setData(FolderRole,directory);
    if(Fluxy::animate(list))changeRows(false);
    item->setToolTip(directory?tr("Защита проверяет новые EXE в папке и подпапках каждые пять секунд."):QDir::toNativeSeparators(p));
    return true;
}
bool AppProxyPanel::writeSelection() {
    QJsonArray a;
    for(const auto &p:selection()) a.append(QDir::toNativeSeparators(p));
    if(!writeFile(selectionPath(),QJsonDocument(a).toJson(QJsonDocument::Compact)))return false;
    QStringList disabled;
    for(int i=0;i<list->count();++i)if(list->item(i)->data(Qt::UserRole+4).toBool())
        disabled<<list->item(i)->data(PathRole).toString();
    Configs::windowSettings->settings().setValue("flux/disabledApps",disabled);
    return true;
}
bool AppProxyPanel::validateSelection() {
    if(selection().isEmpty()){ status->setText(tr("Добавь хотя бы одно приложение или папку.")); return false; }
    for(int i=0;i<list->count();++i){
        auto *item=list->item(i);
        if(item->data(Qt::UserRole+4).toBool())continue;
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
void AppProxyPanel::refreshEngine() {
    auto prefs=Configs::windowSettings->settings();
    const bool nextTun=FluxRoutes::useTunEngine(prefs);
    enginePicker->setCurrentIndex(nextTun?0:1);
    enginePicker->setEnabled(!recovering() && (state==Idle || state==Active));
    sessionEngine->setVisible(state!=Idle);
    const auto current=enginePicker->itemText(sessionTunMode?0:1);
    sessionEngine->setText(nextTun==sessionTunMode
        ? tr("Текущий режим: %1").arg(current)
        : tr("Сейчас %1. Для смены отключитесь и подключитесь заново.").arg(current));
}

void AppProxyPanel::updateSelectionStatus() {
    const auto paths=selection();
    int folders=0;
    for(int i=0;i<list->count();++i) if(!list->item(i)->data(Qt::UserRole+4).toBool()&&list->item(i)->data(FolderRole).toBool()) ++folders;
    QString message=tr("Приложений: %1 · Папок: %2").arg(paths.size()-folders).arg(folders);
    if((state==Active || state==WaitingWorker) && appliedSelection!=paths)
        message+=paths.isEmpty()?tr(" · Действует прежний список. Нажмите «Отключить»."):
            tr(" · Действует прежний список. Нажмите «Перезапустить» для применения.");
    selectionStatus->setText(message);
    const bool editable=state==Idle || state==Active;
    add->setEnabled(editable); addFolder->setEnabled(editable);
    findChild<QPushButton*>("studioAddProcess")->setEnabled(editable);
    findChild<QPushButton*>("fluxPick")->setEnabled(editable);
    remove->setVisible(editable&&!list->selectedItems().isEmpty());
    start->setVisible(state==Idle&&!recovering());
    stop->setVisible(state!=Idle||recovering());
    restart->setVisible(state==Active&&appliedSelection!=paths&&!paths.isEmpty());
    remove->setEnabled(editable && !list->selectedItems().isEmpty());
    start->setEnabled(state==Idle && !recovering() && !paths.isEmpty());
    restart->setEnabled(state==Active && !paths.isEmpty());
    stop->setEnabled(recovering() || (state==Starting && !cancelStarting) || state==WaitingWorker || state==Active || state==Switching || state==Guarded || state==StopPending);
}
void AppProxyPanel::setPhase(Phase p,const QString &text) {
    auto message=text;
    if(p==Idle && tunGuard && pendingServer<0)
        message+=tr(" Прямой доступ выбранных программ заблокирован. Чтобы снять защиту, нажмите «Отключить».");
    window->setProperty("fluxError",p==StopPending||(p==Idle&&!manualStop&&message!=tr("Не подключено")));
    if(p==Active||p==StopPending||(p==Idle&&message!=tr("Не подключено")))Fluxy::toast(window,message);
    Fluxy::busy(start,p==Starting||p==WaitingWorker);
    if(p==Active){
        if(state!=Active){
            ++sampleEpoch;
            networkSignature.clear();setProperty("networkSampled",false);
            setProperty("trafficSession",QUuid::createUuid().toString());
            samplePending=false;
            lastCoreReply.start();warnedCore=false;watchTicks=0;
            lastCounters.clear();sessionTotals.clear();liveTraffic={};sampleTime.start();
        }
        lastServer=Configs::dataStore->started_id;wasActive=true;testTicks=0;
        if(!history.session.isValid())history.begin();
    }
    if(p==StopPending || p==Active || (p==Idle && message!=tr("Не подключено")))MW_show_log(QStringLiteral("[Fluxy] ")+message);
    state=p; refreshEngine(); status->setText(message); StudioDesign::setAppProxyVisualState(status,p==Active?"active":p==Idle?"idle":"pending"); StudioDesign::setAppModeState(window,p==Active,p!=Idle); updateSelectionStatus();
    if(p==Idle) monitor.stop(); else if(!monitor.isActive()) monitor.start();
}
void AppProxyPanel::requestStart() {
    if(lockedIdle())return;
    retries=0;pendingServer=-1;restoringCore=false;
    window->setProperty("studioStartupHandled",true);
    beginStart(Configs::dataStore->started_id,false);
}
void AppProxyPanel::startupFinished(bool success){
    awaitingStart=false;
    if(state!=Starting)return;
    if(cancelStarting){
        finishSession(tr("Подключение отменено."),true);
    }else if(!success){
        if(sessionTunMode && wasActive && Configs::dataStore->started_id==lastServer && lastServer>=0){
#ifdef Q_OS_WIN
            if(tunGuard && !tunGuard->hasTunnel()){
                finishSession(tr("Не удалось применить новый список App TUN."),true);
                return;
            }
#endif
            requestedProfile=lastServer;
            setPhase(Active,tr("Не удалось сменить сервер. Сохранено прежнее подключение."));
        }else{
            if(sessionTunMode && wasActive && lastServer>=0 && !manualStop &&
               !Configs::dataStore->prepare_exit && requestedProfile!=lastServer){
                // A failed switch already stopped the old profile. Restore it
                // once, without applying fastest-server or backup preferences.
                pendingServer=lastServer;
                recoveryTunMode=true;
                restoringCore=true;
                retryTicks=0;
            }
            finishSession(tr("Ядро не смогло запустить профиль."),false);
        }
    }else elapsed.restart();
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
        int bestMs=serverScore(id,profile->latencyInt);
        for(const auto &[gid,group]:Configs::profileManager->groups){
            if(!group||group->archive)continue;
            for(int candidate:group->profiles){
                auto p=Configs::profileManager->GetProfile(candidate);
                if(p&&!p->chain_link&&!p->IsFullConfig()&&p->latencyInt>0){
                    const int score=serverScore(candidate,p->latencyInt);
                    if(score<bestMs){id=candidate;bestMs=score;}
                }
            }
        }
        MW_show_log(tr("[Fluxy] Автоматический выбор сервера • №%1").arg(id));
    }
    beginStart(id,true);
}
bool AppProxyPanel::protectTun(const QStringList &paths,QString &alias){
#ifdef Q_OS_WIN
    auto next=std::make_unique<GuardSession>();
    auto settings=Configs::windowSettings->settings();
    if(auto error=next->arm(paths,settings.value("flux/exclusions").toStringList(),settings.value("flux/guardDns",false).toBool())){
        const auto message=tr("Не удалось включить защиту App TUN. Этап — %1. %2 (Windows %3). Подключение отменено.")
            .arg(next->failureStage(),error==ERROR_ACCESS_DENIED?tr("Отказано в доступе"):tr("Ошибка")).arg(error);
        if(state==Idle)setPhase(Idle,message);
        else Fluxy::toast(window,message);
        return false;
    }
    tunGuard=std::move(next);
    setProperty("guardLost",false);
    alias="tun_"+QUuid::createUuid().toString(QUuid::Id128).left(10);
    return true;
#else
    return false;
#endif
}
void AppProxyPanel::beginStart(int id,bool automatic) {
#ifdef Q_OS_WIN
    if(state!=Idle)return;
    if(tunGuard && (!automatic || selection()!=appliedSelection)){
        setPhase(Idle,tr("Список приложений изменился. Автозапуск отменён."));
        return;
    }
    if(!validateSelection()){setPhase(Idle,status->text());return;}
    auto *d=Configs::dataStore;
    const bool conflict=d->spmode_vpn||d->spmode_system_proxy||d->system_dns_set;
    if(conflict&&automatic){setPhase(Idle,tr("Автозапуск пропущен, уже выбран другой режим."));return;}
    auto prefs=Configs::windowSettings->settings();
    const bool tunMode=tunGuard || (restoringCore ? recoveryTunMode : FluxRoutes::useTunEngine(prefs));
    if(id<0)id=window->selectedAppProfile();
    if(id<0){setPhase(Idle,tr("Сначала выберите сервер."));return;}
    if(tunMode){
        // The guard inherits the client's token. An elevated core alone
        // cannot give the separate WFP process permission to add filters.
        if(!Windows_IsInAdmin()){
            setPhase(Idle,tr("Для защиты App TUN нужны права администратора. Закройте Fluxy через трей, откройте снова и подтвердите запрос Windows."));
            return;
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
    auto plan=FluxRoutes::sharedServer(selection(),prefs,tunMode);
    if(!tunGuard)setProperty("fluxChildren",QVariant());
    if(tunMode && !protectTun(selection()+FluxRoutes::appendChildren(plan,property("fluxChildren").toMap()),plan.tunAlias))return;
    if(conflict&&!window->prepareAppMode()){
        tunGuard.reset();setPhase(Idle,tr("Не удалось отключить предыдущий режим."));return;
    }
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
    auto prefs=Configs::windowSettings->settings();auto plan=FluxRoutes::sharedServer(selection(),prefs,sessionTunMode);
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
    info.lpVerb=Windows_IsInAdmin()?L"open":L"runas"; info.lpFile=path.c_str(); info.lpParameters=argv.c_str(); info.lpDirectory=dir.c_str(); info.nShow=SW_HIDE;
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
    if(!tunGuard)appliedSelection.clear();
    token.clear();
    const bool had=Configs::dataStore->app_proxy_mode;
    Configs::dataStore->app_proxy_mode=false;
    setPhase(Idle,pendingServer>=0?message+tr(" Ожидаю восстановления. Для отмены нажмите «Отключить»."):message);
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
        auto plan=FluxRoutes::sharedServer(selection(),prefs,sessionTunMode);
        if(plan.ports.size()>64||plan.ids.values().contains(-2)){Fluxy::toast(window,tr("Проверьте правила серверов."));return;}
        if(!prefs.value("flux/tunChildren").toBool())setProperty("fluxChildren",QVariant());
        if(!protectTun(selection()+FluxRoutes::appendChildren(plan,property("fluxChildren").toMap()),plan.tunAlias))return;
        FluxRoutes::publish(plan);
        appliedSelection=selection();
        elapsed.restart();
        setPhase(Starting,tr("Перезапускаю App-Only TUN с новым списком…"));
        window->profile_start(id,true);
        return;
    }
    if(FluxRoutes::sharedServer(selection(),prefs,sessionTunMode).ports!=FluxRoutes::current().ports){
        Fluxy::toast(window,tr("Для смены серверов отключите и подключите приложения заново."));return;
    }
    signalStop(true);
}
bool AppProxyPanel::usesProfiles(const QList<int> &ids) const {
    if (recovering() && ids.contains(pendingServer)) return true;
    if (!busy()) return false;
    if (ids.contains(requestedProfile) || ids.contains(Configs::dataStore->started_id)) return true;
    if (state==Switching && (ids.contains(change.previous) || ids.contains(change.target))) return true;
    const auto plan=FluxRoutes::current();
    for (int id:ids) if (plan.ports.contains(id)) return true;
    return false;
}
void AppProxyPanel::requestStop() {
    tunGuard.reset();
    manualStop=true;pendingServer=-1;resumed=false;wasSleeping=false;restoringCore=false;
    window->setProperty("studioStartupHandled",true);
    if(state==Idle){setPhase(Idle,tr("Отключено пользователем."));return;}
    restartPending=false;
    if(state==Starting && awaitingStart){
        cancelStarting=true;
        setPhase(Starting,tr("Отменяю подключение при завершении запуска профиля…"));
        return;
    }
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
    // The core thread can clear started_id before its queued loss event runs.
    // Let coreLost capture the active mode before ordinary stop handling.
    if(state==Active && !manualStop && !Configs::dataStore->core_running &&
       Configs::dataStore->started_id<0 && readyCore)return;
    if(state==Starting){
        // The previous ID can remain visible during a same-server restart.
        // Wait for the RPC completion before checking the local listener.
        if(awaitingStart)return;
        const auto running=Configs::dataStore->started_id;
        const bool ready=running>=0 && (requestedProfile<0 || requestedProfile==running) && (sessionTunMode || selectedPortReady());
        if(ready){
            if(cancelStarting) finishSession(tr("Подключение отменено."));
            else if(sessionTunMode){
#ifdef Q_OS_WIN
                auto error=tunGuard?tunGuard->bindTun(FluxRoutes::current().tunAlias):ERROR_INVALID_HANDLE;
                if(error){
                    finishSession(tr("Не удалось привязать защиту к App TUN. Этап — %1 (Windows %2).")
                        .arg(tunGuard?tunGuard->failureStage():tr("запуск защиты")).arg(error));
                    return;
                }
#endif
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
    auto old=selection();
    auto disabled=fluxPrefs().value("flux/disabledApps").toStringList();
    auto rollback=[&]{
        list->clear();for(auto p:old)insertSelection(p,QFileInfo(p).isDir());
        for(auto p:disabled)if(insertSelection(p,QFileInfo(p).isDir()))list->item(list->count()-1)->setData(Qt::UserRole+4,true);
        updateSelectionStatus();
    };
    list->clear();
    for(auto path:paths)if(!insertSelection(path,QFileInfo(path).isDir())){
        rollback();
        Fluxy::toast(window,tr("Набор не применён. Проверьте пути."));return;
    }
    if(!writeSelection()){
        rollback();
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
    if((obj==list->viewport()&&e->type()==QEvent::MouseButtonPress)||(obj==list&&e->type()==QEvent::KeyPress)){
        QListWidgetItem *item=nullptr;
        if(obj==list){
            auto *key=static_cast<QKeyEvent*>(e);
            if(key->key()==Qt::Key_Space&&!key->isAutoRepeat())item=list->currentItem();
        }else{
            auto *mouse=static_cast<QMouseEvent*>(e);
            auto pos=mouse->position().toPoint();
            if(mouse->button()==Qt::LeftButton&&pos.x()>list->viewport()->width()-66)item=list->itemAt(pos);
        }
        if(item&&!item->isHidden()){
            if(state!=Idle&&state!=Active)return true;
            const bool disabled=item->data(Qt::UserRole+4).toBool();
            item->setData(Qt::UserRole+4,!disabled);
            if(!writeSelection()){
                item->setData(Qt::UserRole+4,disabled);Fluxy::toast(window,tr("Не удалось сохранить выбор"));
            }
            updateSelectionStatus();return true;
        }
    }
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
void AppProxyPanel::coreLost(){
    readyCore=false;
    if(busy()&&!manualStop)setProperty("fluxIncident","core-exit");
#ifdef Q_OS_WIN
    // Reauthorize existing flows against an all-external-traffic block.
    // Failed replacement leaves the old interface restriction in force.
    if(tunGuard && tunGuard->seal())
        MW_show_log(tr("App TUN: не удалось обновить блокировку. Сохранены предыдущие фильтры."));
#endif
    if(!busy())return;
    if(!manualStop && !Configs::dataStore->prepare_exit && lastServer>=0 &&
       (state==Active || state==Guarded || (wasActive && (state==Starting || state==Switching)) ||
        (state==Starting && retries>0 && requestedProfile==lastServer))){
        pendingServer=lastServer;
        recoveryTunMode=sessionTunMode;
        restoringCore=true;
        retryTicks=0;
        wasSleeping=resumed=false;
        MW_show_log(tr("[Fluxy] После перезапуска ядра повторно подключу сервер №%1.").arg(lastServer));
        if(sessionTunMode){
            finishSession(tr("Ядро остановилось. Восстанавливаю прежний сервер."),false);
        }else if(state==Active || state==Switching || state==Starting){
            backendStopped();
        }
        return;
    }
    backendStopped();
}
void AppProxyPanel::scheduleRecovery(){
    if(restoringCore)return;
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
    setProperty("fluxScoreCache",QVariant());
    setProperty("fluxLastTest",QVariantList{id,latency,QDateTime::currentMSecsSinceEpoch()});
    history.append("ping",{Fluxy::History::time(),id,latency});history.save();
    // A failed URL check does not imply the local core or adapter stopped.
}
void AppProxyPanel::smartTick(){
    if(Configs::dataStore->prepare_exit)return;
    if(state==Active){
        const int tick=property("statsTick").toInt()+1;
        if(tick>=3)collect();
        setProperty("statsTick",tick%3);
    }
    const auto *store=Configs::dataStore;
    const bool monitoring=(state==Active && !manualStop) || (state==Idle && store->spmode_vpn);
    if(!monitoring || store->started_id<0 || !store->core_running)testTicks=0;
    else if(++testTicks>=30){
        testTicks=0;
        // A minute of continuous operation ends the previous recovery episode.
        if(state==Active)retries=0;
        window->fluxTest();
    }
    if(manualStop)return;
    if(pendingServer>=0){
        if(++retryTicks>15){
            pendingServer=-1;restoringCore=false;
            const auto message=tr("Истекло время ожидания восстановления.");
            if(state==Idle)setPhase(Idle,message);
            else {status->setText(message);MW_show_log(message);}
            return;
        }
        if(restoringCore && readyCore && store->core_running && state==Guarded){
            signalStop(false,tr("Перезапускаю перехват после сбоя ядра."));
            return;
        }
        if(!awaitingStart && (restoringCore||retryTicks>=3)&&state==Idle&&readyCore&&Configs::dataStore->core_running&&Configs::dataStore->started_id<0){
            int id=pendingServer;pendingServer=-1;retries=1;resumed=wasSleeping=false;
            startConfigured(id);
            restoringCore=false;
        }
        return;
    }
    if(tunGuard||state!=Idle||Configs::dataStore->started_id>=0||!readyCore||!Configs::dataStore->core_running)return;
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
    const auto entries = root.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot,QDir::Name|QDir::Reversed);
    bool retained=false;
    for (const auto &info : entries) {
        if (info.isSymLink()) continue;
#ifdef Q_OS_WIN
        const DWORD attrs = GetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(info.absoluteFilePath()).utf16()));
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
#endif
        const QString name = info.fileName();
        if(autoBackup.match(name).hasMatch()){
            if(!QFileInfo(info.filePath()+"/Fluxy.exe").isFile())continue;
            if(!retained){retained=true;continue;}
        }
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
    connect(window->findChild<QPushButton*>("fluxStats"),&QPushButton::clicked,this,[this]{safetyDialog(true);});
    connect(window->findChild<QPushButton*>("fluxSecurity"),&QPushButton::clicked,this,[this]{safetyDialog(false);});
    connect(&smart,&QTimer::timeout,this,&AppProxyPanel::safetyTick);
    auto *optionLink=window->findChild<QPushButton*>("fluxOptions");
    connect(optionLink,&QPushButton::clicked,this,[this,optionLink]{options(optionLink->property("section").toInt());});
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
    const QStringList titles{"Внешний вид","Выбор сервера","Наборы программ","Подключение","Приложения"};
    auto *d=StudioDesign::detail(window,titles.value(tab),false,false);
    if(!d)return;
    auto *body=new QVBoxLayout(d);body->setContentsMargins(0,0,0,0);
    auto *tabs=new QStackedWidget;body->addWidget(tabs,1);
    auto *hint=new QLabel("Изменения сохраняются автоматически");hint->setObjectName("studioHelp");
    hint->setWordWrap(true);body->addWidget(hint);
    auto page=[tabs](QString name){
        auto *scroll=new QScrollArea;scroll->setObjectName("fluxSettingsPage");
        scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        auto *content=new QWidget;auto *column=new QVBoxLayout(content);
        column->setContentsMargins(0,0,8,0);
        auto *card=new QFrame;card->setObjectName("fluxOptionCard");column->addWidget(card);column->addStretch();
        auto *f=new QFormLayout(card);f->setSpacing(14);f->setContentsMargins(18,18,18,18);
        f->setRowWrapPolicy(QFormLayout::WrapLongRows);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        scroll->setWidget(content);content->setAutoFillBackground(false);scroll->setAccessibleName(name);tabs->addWidget(scroll);return f;
    };
    auto note=[](QFormLayout*f,QString text){auto*l=new QLabel(text);l->setObjectName("fluxHint");l->setWordWrap(true);l->setTextFormat(Qt::PlainText);f->addRow(l);return l;};
    auto choice=[](QFormLayout*f,QString name,QStringList items={}){
        auto *c=new QComboBox;c->addItems(items);c->setMinimumContentsLength(12);c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        f->addRow(name,c);return c;
    };
    auto check=[&](QFormLayout*f,QString text,QString key){
        auto*c=new QCheckBox(text);c->setChecked(prefs.value("flux/"+key,false).toBool());f->addRow(c);return c;
    };
    auto *look=page("Оформление");
    auto *theme=choice(look,"Тема",{"Тёмная","Светлая"});theme->setCurrentIndex(prefs.value("flux/light",false).toBool());
    auto *motion=choice(look,"Анимации",{"Отключены","Мягкие","Полные"});motion->setCurrentIndex(Fluxy::motion());
    QColor color(prefs.value("flux/accent","#65e5bd").toString());
    auto *accent=new QPushButton(color.name());look->addRow("Акцент",accent);
    auto *presetColor=choice(look,"Палитра",{"Свой цвет","Mint","Lavender","Ocean","Rose","Sunset"});
    auto *mica=check(look,"Mica в Windows 11, если поддерживается","mica");
    auto *compact=check(look,"Компактное окно и узкая боковая панель","compact");
    auto *holiday=check(look,"Праздничная шапка круглый год","holiday");
    auto *servers=page("Серверы");
    auto *server=choice(servers,"Сервер");auto *star=new QPushButton("В избранное");star->setMinimumWidth(185);
    auto *best=new QPushButton("Рекомендовать");servers->addRow(star,best);
    auto *favOnly=new QCheckBox("Только избранные");servers->addRow(favOnly);
    auto *query=new QLineEdit;query->setPlaceholderText("Имя сервера или группы");query->setClearButtonEnabled(true);servers->insertRow(0,query);
    auto *use=new QPushButton(state==Active?"Сменить сервер":"Подключить приложения");servers->addRow(use);
    note(servers,"Учитываются задержка, разброс времени ответа, сбои и доступные замеры скорости. Без замеров запустите тест на странице серверов.");
    auto *sets=page("Наборы программ");
    auto *preset=choice(sets,"Набор",{"Игры","Работа","Браузер","Общение"});
    auto *members=new QListWidget;members->setMaximumHeight(145);sets->addRow(members);
    auto *storeSet=new QPushButton("Сохранить текущие");auto *loadSet=new QPushButton("Применить");
    sets->addRow(storeSet,loadSet);
    note(sets,"Сохраняются выбранные EXE и папки. Применение заменяет список при отключённом прокси.");
    auto presetKey=[preset]{return "flux/set"+QString::number(preset->currentIndex());};
    auto showSet=[=,this]{auto prefs=fluxPrefs();
        members->clear();auto paths=prefs.value(presetKey()).toStringList();
        for(auto path:paths){auto *item=new QListWidgetItem(QFileInfo(path).fileName(),members);item->setToolTip(path);}
        loadSet->setEnabled(!paths.isEmpty()&&state==Idle);storeSet->setEnabled(hasSelection());
    };
    connect(preset,&QComboBox::currentIndexChanged,d,showSet);showSet();
    connect(storeSet,&QPushButton::clicked,d,[=,this]{auto prefs=fluxPrefs();
        if(prefs.contains(presetKey())&&QMessageBox::question(d,"Fluxy","Заменить сохранённый набор?")!=QMessageBox::Yes)return;
        prefs.setValue(presetKey(),selection());prefs.sync();showSet();
    });
    connect(loadSet,&QPushButton::clicked,d,[=,this]{if(state==Idle){restoreSet(fluxPrefs().value(presetKey()).toStringList());StudioDesign::navigate(window,"apps");}});

    auto *autoPage=page("Автозапуск и резерв");
    auto *fastest=check(autoPage,"При автозапуске выбирать стабильный сервер","fastest");
    fastest->setToolTip("Без замеров используется заданный сервер. При восстановлении сохраняется прежний сервер.");
    auto *backup=choice(autoPage,"Резерв");backup->addItem("Выключен",-1);
    auto *resume=check(autoPage,"Восстановить сеанс после сна","resume");
    auto *trigger=choice(autoPage,"При запуске");trigger->addItem("Выключено",QString());
    for(auto path:selection())if(QFileInfo(path).isFile())trigger->addItem(QFileInfo(path).fileName(),path);
    trigger->setCurrentIndex(qMax(0,trigger->findData(prefs.value("flux/trigger"))));
    auto *primary=choice(autoPage,"Использовать");primary->addItem("Выберите сервер",-1);
    note(autoPage,"При потере сети Fluxy уведомит о сбое и сохранит сеанс. После падения ядра Fluxy подключится к прежнему серверу. Резерв используется при потере перехвата. Нажмите «Отключить», чтобы отменить восстановление.");
    auto *os=page("Сеть и Windows");
    auto *engine=choice(os,"Режим приложений",{"App-Only TUN","WinDivert"});
    engine->setItemData(0,"tun");engine->setItemData(1,"windivert");
    engine->setCurrentIndex(FluxRoutes::useTunEngine(prefs)?0:1);
    auto *separateUdp=new QCheckBox("Разделять UDP-сеансы для голоса и видео");
    separateUdp->setChecked(prefs.value("flux/separateUdp",true).toBool());
    separateUdp->setEnabled(engine->currentIndex()==0);
    os->addRow(separateUdp);
    connect(engine,&QComboBox::currentIndexChanged,separateUdp,[separateUdp](int i){
        separateUdp->setEnabled(i==0);
    });
    note(os,"В App-Only TUN каждый адрес и порт получают отдельный сеанс. Если возникнут проблемы с играми или P2P, снимите галочку и переподключитесь.");
    note(os,"App-Only TUN направляет выбранные приложения через выбранный сервер. Если Windows не определит программу, туннель заблокирует соединение. После отключения туннеля эта защита перестаёт действовать.");
    note(os,"Для прямого подключения Discord оставьте его EXE и папку вне списка. Голос и видео идут без прокси через виртуальный адаптер. Изменения применятся после переподключения.");
    auto *shell=new QCheckBox("«Добавить в Fluxy» в меню EXE и ярлыков");shell->setChecked(shellEnabled());os->addRow(shell);
    auto *key=new QKeySequenceEdit(QKeySequence(prefs.value("flux/appsKey").toString()));key->setMaximumSequenceLength(1);key->setClearButtonEnabled(true);os->addRow("Прокси приложений",key);
    if(auto *field=key->findChild<QLineEdit*>())field->setPlaceholderText(tr("Нажмите сочетание"));
    note(os,"Глобальное сочетание подключает или отключает приложения. Остальные команды доступны через «Горячие клавиши». В Windows 11 пункт Проводника может находиться в расширенном меню.");
    auto stars=std::make_shared<QStringList>(prefs.value("flux/stars").toStringList());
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
    auto reload=[=,this]{
        auto initial=server->currentData();server->clear();
        for(const auto &row:rows){bool fav=stars->contains(QString::number(row.id));if((fav||!favOnly->isChecked())&&row.title.contains(query->text().trimmed(),Qt::CaseInsensitive))server->addItem((fav?"★ ":"")+row.title,row.id);}
        if(server->findData(initial)>=0)server->setCurrentIndex(server->findData(initial));
        star->setEnabled(server->count());best->setEnabled(server->count());use->setEnabled(server->count()&&(state==Active||(hasSelection()&&state==Idle&&Configs::dataStore->started_id<0)));
    };
    connect(server,&QComboBox::currentIndexChanged,d,[=,this]{star->setText(stars->contains(server->currentData().toString())?"Убрать из избранного":"В избранное");});
    connect(query,&QLineEdit::textChanged,d,reload);connect(favOnly,&QCheckBox::toggled,d,reload);reload();
    connect(star,&QPushButton::clicked,d,[=,this]{auto id=server->currentData().toString();if(!stars->removeAll(id))*stars<<id;fluxPrefs().setValue("flux/stars",*stars);reload();});
    connect(best,&QPushButton::clicked,d,[=,this]{
        int fastest=-1;
        for(auto row:rows)if(row.ms>0&&server->findData(row.id)>=0){
            int score=serverScore(row.id,row.ms);
            if(fastest<0||score<fastest){fastest=score;server->setCurrentIndex(server->findData(row.id));}
        }
        if(fastest<0)QMessageBox::information(d,"Fluxy","Нет успешных тестов в списке.");
    });
    connect(use,&QPushButton::clicked,d,[=,this]{
        if(server->currentIndex()<0)return;
        if(state==Active){int id=server->currentData().toInt();StudioDesign::navigate(window,"apps");switchServer(id);return;}
        if(state==Idle&&Configs::dataStore->started_id<0){int id=server->currentData().toInt();StudioDesign::navigate(window,"apps");pendingServer=-1;retries=0;beginStart(id,false);}
    });
    tabs->setCurrentIndex(tab);
    auto save=[=,this]{
        auto prefs=fluxPrefs();
        if(tab==3){
            if(trigger->currentIndex()>0&&primary->currentIndex()==0){
                hint->setText("Выберите сервер для запуска программы, чтобы сохранить правило.");return;
            }
            prefs.setValue("flux/fastest",fastest->isChecked());
            prefs.setValue("flux/backup",backup->currentData());prefs.setValue("flux/resume",resume->isChecked());
            prefs.setValue("flux/trigger",trigger->currentData());prefs.setValue("flux/triggerServer",primary->currentData());
        }
        if(tab==4){
        auto sequence=key->keySequence();auto shortcut=sequence.toString();
        auto *ds=Configs::dataStore;
        if(!shortcut.isEmpty()&&(!(sequence[0].keyboardModifiers()&(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier))||
            QStringList{ds->hotkey_mainwindow,ds->hotkey_group,ds->hotkey_route,ds->hotkey_system_proxy_menu,ds->hotkey_toggle_system_proxy}.contains(shortcut))){
            QMessageBox::warning(d,"Fluxy","Выберите свободное сочетание с Ctrl, Alt или Win.");return;
        }
        if(shell->isChecked()!=shellEnabled()&&!configureShell(shell->isChecked())){shell->setChecked(shellEnabled());QMessageBox::warning(d,"Fluxy","Не удалось изменить меню Проводника.");return;}
        prefs.setValue("flux/engine",engine->currentData().toString());
        prefs.setValue("flux/separateUdp",separateUdp->isChecked());
        bool newKey=prefs.value("flux/appsKey").toString()!=shortcut;prefs.setValue("flux/appsKey",shortcut);
        if(newKey)window->RegisterHotkey(false);
        }
        if(tab==0){
        prefs.setValue("flux/motion",motion->currentIndex());prefs.setValue("flux/accent",accent->text());prefs.setValue("flux/light",theme->currentIndex()==1);
        prefs.setValue("flux/holiday",holiday->isChecked());prefs.setValue("flux/compact",compact->isChecked());prefs.setValue("flux/mica",mica->isChecked());
        qApp->setProperty("fluxMotion",motion->currentIndex());qApp->setProperty("fluxHoliday",holiday->isChecked());
        if(auto *animal=dynamic_cast<StudioWindow::SidebarCat*>(window->findChild<QWidget*>("showySidebarCat")))animal->syncMotion();
        if(!motion->currentIndex()){
            for(auto *a:window->findChildren<QVariantAnimation*>("fluxMotion"))a->setCurrentTime(a->duration());
        }
        updateCompact(compact->isChecked());
        bool ok=applyBackdrop(window,mica->isChecked(),theme->currentIndex()==1);
        Configs::windowSettings->theme="Fluxy";Configs::windowSettings->Save();themeManager->ApplyTheme("Fluxy",true);
        if(!ok&&mica->isChecked())Fluxy::toast(window,tr("Mica недоступна. Используется обычный фон."));
        }
        prefs.sync();
        if(tab==4)refreshEngine();
        hint->setText(prefs.status()!=QSettings::NoError?"Не удалось записать настройки":
            tab==4?"Сохранено. Сетевые параметры применятся при следующем подключении.":"Сохранено");
    };
    auto setColor=[=,this](QColor c){
        if(!c.isValid())return;
        accent->setText(c.name());window->findChild<QCheckBox*>("studioAccentToggle")->setChecked(false);save();
    };
    connect(presetColor,&QComboBox::activated,d,[setColor](int i){
        if(i>0)setColor(QColor(QStringList{"","#65e5bd","#b6a4ff","#64bbff","#ff8eb6","#ffa16b"}.at(i)));
    });
    connect(accent,&QPushButton::clicked,d,[=]{setColor(QColorDialog::getColor(QColor(accent->text()),d,"Цвет Fluxy"));});
    for(auto *c:{mica,compact,holiday,fastest,resume,separateUdp,shell}){
        if(c->toolTip().isEmpty())c->setToolTip(c->text());
        connect(c,&QCheckBox::clicked,d,save);
    }
    for(auto *c:{theme,motion,backup,trigger,primary,engine})connect(c,&QComboBox::activated,d,save);
    connect(key,&QKeySequenceEdit::editingFinished,d,save);
    hint->setVisible(tab!=1&&tab!=2);

}

#include <QPainter>
#include "FluxExtras.inc"
#include "FluxSafety.inc"

#pragma once
#include <QWidget>
#include "ProfileSwitch.hpp"
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QElapsedTimer>
#include <nekobox/ui/FluxyHistory.hpp>
#include <QAbstractNativeEventFilter>

class MainWindow;
class QListWidget;
class QPushButton;
class QLabel;

// Native controller: elevated worker is another invocation of this same binary.
class AppProxyPanel : public QWidget, public QAbstractNativeEventFilter {
public:
    explicit AppProxyPanel(MainWindow *window);
    ~AppProxyPanel() override;
    bool active() const { return state == Active; }
    bool hasSelection() const { return !selection().isEmpty(); }
    bool busy() const { return state != Idle; }
    bool recovering() const {return pendingServer>=0;}
    bool startingCore() const { return state == Starting; }
    void requestStart();
    void switchServer(int id);
    bool consumeSwitchStart(int id);
    void switchFinished(int id);
    void startConfigured(int profileId);
    void startupFailed();
    void requestStop();
    void backendStopped();
    void options(int tab=0);
    void addFromShell(QString path);
    void recordTest(int id,int latency);
    void coreLost();
    void coreReady();
    void startExtras(bool first);
    void checkFluxy(bool manual);
    void installPendingUpdate();
    void library(bool browsers=false);
    void diagnostics(bool runNow=false);
    void welcome();
    void toolsDialog();
    void mini();
    void petStudio();
    void desktopPet();
    bool backupProfile();
    void importProfile();
    bool nativeEventFilter(const QByteArray&,void*,qintptr*) override;
    bool eventFilter(QObject*,QEvent*) override;

private:
    enum Phase { Idle, Starting, WaitingWorker, Active, Switching, Guarded, Stopping, StopPending };
    void holdRoutes();
    Fluxy::ProfileSwitch change;
    QString changeNonce;
    bool dispatchSwitch=false;
    void advanceSwitch(Fluxy::ProfileSwitch::Action action);
    MainWindow *window;
    Fluxy::History history;
    bool resumed=false,wasActive=false,seenTrigger=false,readyCore=false,wasSleeping=false;
    int lastServer=-1,failures=0,pendingServer=-1,retryTicks=0,retries=0,testTicks=0;
    QTimer smart;
    void smartTick();
    void collect(bool final=false);
    void importFiles(QStringList files);
    void restoreSet(QStringList paths);
    void changeRows(bool remove);
    void optionsSetup();
    void updateCompact(bool on);
    void scheduleRecovery();
    QListWidget *list;
    QPushButton *add, *addFolder, *remove, *start, *restart, *stop;
    QLabel *status, *selectionStatus;
    QTimer monitor;
    QElapsedTimer elapsed;
    Phase state = Idle;
    int requestedProfile=-1;
    bool manualStop=false;
    void beginStart(int id, bool automatic);
    void pickProcess();
    QString token, stopMessage;
    QStringList appliedSelection;
    bool restartPending = false;
    bool cancelStarting = false;
    bool workerReportedStopped = false;
    bool sessionTunMode = false;
    void *workerHandle = nullptr;

    void tick();
    void setPhase(Phase next, const QString &message);
    void updateSelectionStatus();
    bool insertSelection(const QString &path, bool directory);
    QStringList selection() const;
    bool writeSelection();
    bool validateSelection();
    void requestRestart();
    bool signalStop(bool relaunch, const QString &message = {});
    void finishSession(const QString &message, bool stopCore = true);
    void launchWorker();
    void closeWorkerHandle();
    bool workerExited() const;
    static QString selectionPath();
    static QString stopPath();
    static QString statusPath();
};

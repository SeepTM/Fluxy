#include <QApplication>
#include <QFile>
#include <QStyleFactory>
#include <QStandardItemModel>
#include <QPointer>
#include <QScrollBar>
#include <QAbstractButton>
#include <QTextStream>
#include <nekobox/ui/StudioDesign.hpp>
#include <nekobox/ui/StudioAppProxyVisual.hpp>
#include "ui_mainwindow.h"

int main(int argc,char **argv){
    QApplication app(argc,argv);
    app.setStyle(QStyleFactory::create("Fusion"));
    app.setPalette(StudioDesign::palette());
    app.setFont(QFont("Segoe UI",10));
    if(argc>1){QFile f(QString::fromLocal8Bit(argv[1])); if(!f.open(QIODevice::ReadOnly)) return 3; app.setStyleSheet(QString::fromUtf8(f.readAll()));}
    QTextStream out(stdout);int total=0,passed=0;
    auto verify=[&](bool ok,const char* text){++total;if(ok)++passed;out<<(ok?"PASS ":"FAIL ")<<text<<Qt::endl;};
    QMainWindow w;Ui::MainWindow ui;ui.setupUi(&w);
    QPointer<QWidget> origTable(ui.proxyListTable),origTun(ui.checkBox_VPN),origSystem(ui.checkBox_SystemProxy),origDns(ui.system_dns),origStart(ui.start_stop_button),origStats(ui.stats_widget),origServerTabs(ui.tabWidget),origSearch(ui.searchBox),origTest(ui.url_test_button);
    auto originalMenus=w.menuBar()->actions();
    int startClicks=0,tunClicks=0,sysClicks=0,dnsClicks=0,actionsTriggered=0;
    QObject::connect(ui.start_stop_button,&QToolButton::clicked,&w,[&]{++startClicks;});
    QObject::connect(ui.checkBox_VPN,&QCheckBox::toggled,&w,[&]{++tunClicks;});
    QObject::connect(ui.checkBox_SystemProxy,&QCheckBox::toggled,&w,[&]{++sysClicks;});
    QObject::connect(ui.system_dns,&QCheckBox::toggled,&w,[&]{++dnsClicks;});
    QObject::connect(ui.menu_start,&QAction::triggered,&w,[&]{++actionsTriggered;});
    verify(StudioDesign::applyMainWindow(&w),"native mainwindow.ui successfully redesigned");
    verify(!StudioDesign::applyMainWindow(&w),"second layout apply safely rejected");
    auto *model=new QStandardItemModel(&w); model->setHorizontalHeaderLabels({"Type","Address","Name","Test","Traffic"});
    model->appendRow({new QStandardItem("VLESS"),new QStandardItem("example.invalid"),new QStandardItem("Mock Profile"),new QStandardItem("Unknown"),new QStandardItem("0 B")});
    ui.proxyListTable->setModel(model);ui.proxyListTable->setSelectionBehavior(QAbstractItemView::SelectRows);ui.proxyListTable->selectRow(0);
    StudioDesign::serverCards(ui.proxyListTable);
    auto *panel=new QWidget(&w);auto v=StudioDesign::buildAppProxyPanel(panel);
    auto *page=new QScrollArea(&w);page->setObjectName("studioAppPage");page->setWidgetResizable(true);page->setWidget(panel);ui.stats_widget->addTab(page,"Applications");
    StudioDesign::syncAppSummary(&w,panel);
    auto *item=new QListWidgetItem(v.list);item->setText("Mock.exe");item->setData(Qt::UserRole,"C:/Mock/Mock.exe");item->setData(Qt::UserRole+1,false);
    auto *folder=new QListWidgetItem(v.list);folder->setText("Mock folder");folder->setData(Qt::UserRole,"C:/Mock/Other");folder->setData(Qt::UserRole+1,true);
    w.resize(1080,790);w.show();app.processEvents();
    auto *stack=w.findChild<QStackedWidget*>("studioPages");auto *summary=w.findChild<QLabel*>("studioAppSummary");auto *selected=w.findChild<QLabel*>("studioSelectedProfile");auto *primary=w.findChild<QPushButton*>("studioConnect");
    auto getNav=[&](const QString& name){for(auto *b:w.findChildren<QPushButton*>())if(b->property("studioPage").toString()==name)return b;return static_cast<QPushButton*>(nullptr);};
    auto nav=[&](const QString& name){auto *b=getNav(name);if(!b){StudioDesign::navigate(&w,name);app.processEvents();return w.property("fluxPage")==name;}b->click();app.processEvents();return b->property("studioNavActive").toBool();};
    auto isSame=[&](const QPointer<QWidget>& p,const char *name){return p && p==w.findChild<QWidget*>(name);};
    verify(isSame(origTable,"proxyListTable")&&isSame(origStart,"start_stop_button")&&isSame(origTun,"checkBox_VPN")&&isSame(origSystem,"checkBox_SystemProxy")&&isSame(origDns,"system_dns"),"original start/mode/table widgets preserved");
    verify(isSame(origStats,"stats_widget")&&isSame(origServerTabs,"tabWidget")&&isSame(origSearch,"searchBox")&&isSame(origTest,"url_test_button"),"original server/stats/search/test widgets preserved");
    auto buttonByText=[](QWidget *parent,const QString &text)->QPushButton*{
        if(parent)for(auto *button:parent->findChildren<QPushButton*>())
            if(button->text()==text && button->isVisible())return button;
        return nullptr;
    };
    auto *modes=w.findChild<QFrame*>("studioModeBar");
    verify(nav("home") && stack->currentWidget()->objectName()=="studioDashboard"
           && modes && modes->isVisible(),"home exposes the mode selector");
    auto *tun=buttonByText(modes,"TUN");
    auto *system=buttonByText(modes,"Системный прокси");
    auto *apps=modes?modes->findChild<QPushButton*>("appProxyNav"):nullptr;
    verify(tun && system && apps && apps->isVisible() && apps->isCheckable()
           && tun->isCheckable() && system->isCheckable() && !ui.checkBox_VPN->isVisible()
           && !ui.checkBox_SystemProxy->isVisible() && !ui.system_dns->isVisible(),
           "home shows three mode buttons without duplicate legacy checkboxes");
    verify(selected&&selected->text()=="Mock Profile","home selected label uses true profile name column");
    auto *brand=w.findChild<QLabel*>("studioBrand");verify(brand&&brand->text()=="Fluxy","current Fluxy brand");
    auto *protocol=w.findChild<QLabel*>("studioProtocol");verify(protocol&&protocol->text()=="VLESS","idle protocol follows selected row");
    auto visibleApps=[&] {
        QList<StudioDesign::ApplicationRow*> rows;
        if(summary)for(auto *child:summary->parentWidget()->children())
            if(auto *row=dynamic_cast<StudioDesign::ApplicationRow*>(child);row && row->isVisible())
                rows.append(row);
        return rows;
    };
    auto rows=visibleApps();
    verify(rows.size()==2 && !summary->isVisible() && rows[0]->accessibleName()=="Mock"
           && rows[0]->toolTip()=="C:/Mock/Mock.exe" && rows[1]->accessibleName()=="Other"
           && rows[1]->toolTip()=="C:/Mock/Other","home displays executable and folder from list roles");
    item->setData(Qt::UserRole,"C:/Mock/Updated.exe");
    rows=visibleApps();
    verify(rows.size()==2 && rows[0]->accessibleName()=="Updated" && rows[0]->toolTip()=="C:/Mock/Updated.exe",
           "editing the path updates the displayed application without changing item text");
    item->setData(Qt::UserRole,"C:/Mock/Mock.exe");
    if(apps)apps->click();
    app.processEvents();
    verify(apps && !apps->isChecked() && page->isVisible() && ui.stats_widget->currentWidget()==page,
           "idle applications segment opens the real app page without starting proxy mode");
    verify(nav("servers")&&ui.tabWidget->isVisible()&&!ui.stats_widget->isVisible()&&ui.searchBox->isVisible()&&!ui.url_test_button->isVisible() && ui.proxyListTable->isColumnHidden(0) && !ui.proxyListTable->isColumnHidden(2) && !ui.proxyListTable->selectionModel()->selectedRows().isEmpty(),"server cards retain search and row selection");
    verify(nav("apps")&&ui.stats_widget->isVisible()&&ui.stats_widget->currentWidget()==page&&v.start->isVisible()&&!v.restart->isVisible()&&!v.stop->isVisible(),"idle apps page only offers start");
    verify(nav("routes")&&ui.stats_widget->currentWidget()==ui.routes_tab&&ui.routes_tab->isVisible(),"routes page exposes original routes widget");
    auto *views=w.findChild<QFrame*>("studioLogViews");
    verify(nav("logs") && ui.stats_widget->currentWidget()==ui.Logs && ui.Logs->isVisible()
           && !ui.stats_widget->tabBar()->isVisible() && views && views->isVisible(),
           "journal opens events with dedicated view controls");
    auto checkLogView=[&](const QString &text,QWidget *target){
        auto *button=buttonByText(views,text);
        if(!button || !button->isEnabled())return false;
        button->click();app.processEvents();
        for(auto *other:views->findChildren<QPushButton*>())
            if(other->isChecked()!=(other==button))return false;
        return ui.stats_widget->currentWidget()==target && target->isVisible();
    };
    verify(checkLogView(QStringLiteral("Соединения"),ui.connections_tab),"connections opens the original connections tab");
    verify(checkLogView(QStringLiteral("График"),ui.graph_tab),"graph opens the original traffic chart tab");
    verify(checkLogView(QStringLiteral("События"),ui.Logs),"events returns to the original log tab");
    verify(nav("settings") && stack->currentWidget()->objectName()=="studioSettings"
           && !ui.system_dns->isVisible() && stack->currentWidget()->isAncestorOf(ui.system_dns)
           && views && !views->isVisible(),"settings contains the original optional DNS control and no journal selectors");
    auto *settings=stack->currentWidget();
    auto *query=settings->findChild<QLineEdit*>("fluxLookup");
    if(query)query->setText("UDP");
    verify(query&&buttonByText(settings,"Приложения")&&!buttonByText(settings,"Основные"),"search matches setting descriptions");
    if(query)query->clear();
    auto *advanced=settings->findChild<QCheckBox*>("fluxAdvanced");
    verify(advanced&&!advanced->isChecked()&&!buttonByText(settings,"Общий TUN"),"advanced controls hidden by default");
    if(auto *basic=buttonByText(settings,"Основные"))basic->click();
    verify(settings->findChild<QCheckBox*>("studioLogin")->isVisible(),"launch controls under general tile");
    if(auto *back=buttonByText(settings,"‹  Назад"))back->click();
    if(advanced)advanced->click();
    auto *more=buttonByText(settings,QStringLiteral("Все меню"));
    verify(more && more->isEnabled() && more->menu() && !originalMenus.isEmpty()
           && more->menu()->actions()==originalMenus,"visible settings menu preserves every original top-level QAction in order");
    QList<QAction*> triggered;
    QObject actionObserver;
    for(auto *action:w.findChildren<QAction*>())
        QObject::connect(action,&QAction::triggered,&actionObserver,[&triggered,action]{triggered.append(action);});
    const QList<QPair<QString,QAction*>> shortcuts={
        {QStringLiteral("Системные параметры"),ui.menu_basic_settings},{QStringLiteral("Общий TUN"),ui.menu_vpn_settings},
        {QStringLiteral("Горячие клавиши"),ui.menu_hotkey_settings},{QStringLiteral("О программе"),ui.menu_about}
    };
    for(const auto &[text,action]:shortcuts){
        auto *option=buttonByText(settings,text);
        if(option)option->click();
        verify(option && option->isEnabled() && triggered==QList<QAction*>{action},action->objectName().toUtf8().constData());
        triggered.clear();
    }
    auto *editor=new QDialog(&w);
    auto *field=new QLineEdit(editor);
    StudioDesign::embedEditor(&w,editor,"Test");
    field->setText("test");
    verify(!editor->isWindow()&&editor->isVisible()&&stack->currentWidget()->isAncestorOf(editor),"editor embedded in workspace");
    verify(nav("settings")&&editor->result()==QDialog::Accepted,"dirty editor saves on navigation");
    if(advanced)advanced->setChecked(false);
    if(argc>2){
        app.setProperty("fluxMotion",0);
        for(QString key:{"servers","apps","settings"}){
            nav(key);app.processEvents();w.grab().save(QString::fromLocal8Bit(argv[2])+"/"+key+".png");
        }
    }
    StudioDesign::detail(&w,"Мониторинг",true);
    verify(stack->currentWidget()->objectName()=="fluxDetail"&&getNav("stats")->property("studioNavActive").toBool(),"monitoring is a stack page");
    verify(nav("settings")&&stack->count()==3,"temporary pages released when leaving");
    verify(startClicks==0&&tunClicks==0&&sysClicks==0&&dnsClicks==0&&actionsTriggered==0,"navigation did not dispatch any network controls/actions");
    nav("home");StudioDesign::syncPrimaryButton(&w,0,true);verify(primary&&primary->isEnabled(),"idle play enabled");
    primary->click();verify(startClicks==1,"custom primary click forwards exactly once to original control");
    StudioDesign::syncPrimaryButton(&w,1,true);primary->click();verify(!primary->isEnabled()&&startClicks==1,"connecting disables primary, prevents duplicate Start");
    StudioDesign::syncPrimaryButton(&w,2,true);primary->click();verify(primary->isEnabled()&&startClicks==2,"running primary forwards one stop dispatch");
    StudioDesign::syncPrimaryButton(&w,3,true);primary->click();verify(!primary->isEnabled()&&startClicks==2,"disconnecting prevents duplicate stop");
    StudioDesign::syncPrimaryButton(&w,0,false);verify(!primary->isEnabled(),"disabled original start state represented");
    StudioDesign::syncPrimaryButton(&w,0,true);StudioDesign::setProfileState(&w,true);verify(!selected->isVisible()&&ui.label_running->isVisible(),"connected badge shows real running label");
    StudioDesign::setProtocol(&w,"RunningProtocol");nav("servers");ui.proxyListTable->selectRow(0);nav("home");
    verify(protocol&&protocol->text()=="RunningProtocol","active protocol not overwritten by selected row or home navigation");
    StudioDesign::setProfileState(&w,false);verify(selected->isVisible()&&!ui.label_running->isVisible(),"idle badge shows selected profile rather than running label");
    verify(protocol&&protocol->text()=="VLESS","after disconnect protocol returns to selected row");
    auto *sidebar=w.findChild<QWidget*>("studioSidebar");
    auto *productionCat=w.findChild<QWidget*>("showySidebarCat");
    verify(sidebar && productionCat && productionCat->parentWidget()==sidebar,
           "cat is a direct child of the navigation sidebar");
    verify(productionCat && !productionCat->testAttribute(Qt::WA_TransparentForMouseEvents)
           && productionCat->focusPolicy()==Qt::NoFocus,
           "interactive pet responds to mouse without taking keyboard focus");
    auto catClearOfNavigation=[&] {
        if(!sidebar || !productionCat || !productionCat->isVisible()) return false;
        const QRect bounds=productionCat->geometry();
        if(!sidebar->rect().contains(bounds) || bounds.bottom()!=sidebar->rect().bottom()) return false;
        bool foundButton=false;
        for(auto *button:sidebar->findChildren<QAbstractButton*>()){
            if(!button->isVisible()) continue;
            foundButton=true;
            const QRect buttonBounds(button->mapTo(sidebar,QPoint()),button->size());
            if(bounds.intersects(buttonBounds)) return false;
        }
        return foundButton;
    };
    verify(catClearOfNavigation(),"visible sidebar cat sits below navigation at normal window size");
    w.resize(680,500);app.processEvents();verify(w.width()>=680&&w.height()>=500,"window minimum geometry respected");
    verify(catClearOfNavigation(),"sidebar cat remains visible without overlap at minimum window size");
    auto *dash=qobject_cast<QScrollArea*>(stack->findChild<QWidget*>("studioDashboard"));
    verify(dash&&dash->widget()->width()<=dash->viewport()->width()+1,"narrow dashboard has no horizontal clipping");
    if(dash){dash->verticalScrollBar()->setValue(dash->verticalScrollBar()->maximum());app.processEvents();}
    verify(nav("apps")&&v.start->isVisible()&&!v.restart->isVisible()&&!v.stop->isVisible(),"narrow app page retains essential controls");
    v.start->setFocus();app.processEvents();verify(v.start->hasFocus(),"app start remains keyboard-focusable");
    verify(startClicks==2&&tunClicks==0&&sysClicks==0&&dnsClicks==0&&actionsTriggered==0,"resize/focus/navigation did not dispatch additional network actions");
    {
        // Exercise the production overlay when a shorter sidebar runs out of space.
        QWidget host;
        host.resize(194,240);
        QPushButton navButton("Settings",&host);
        navButton.setGeometry(10,100,174,40);
        StudioWindow::SidebarCat cat(&host);
        host.show();app.processEvents();
        verify(cat.isVisible() && host.rect().contains(cat.geometry())
               && !cat.geometry().intersects(navButton.geometry()),
               "cat fits in free space below the last sidebar button");
        verify(host.childAt(cat.geometry().center())==&cat,"sidebar pet receives clicks within its own bounds");
        host.resize(194,navButton.geometry().bottom()+1+cat.height()-1);app.processEvents();
        verify(!cat.isVisible() && host.childAt(navButton.geometry().center())==&navButton,
               "cat hides before overlapping the last button, which stays reachable");
        host.resize(194,240);app.processEvents();
        verify(cat.isVisible() && !cat.geometry().intersects(navButton.geometry()),
               "cat reappears when the sidebar has room again");
        host.hide();app.processEvents();
        verify(!cat.isVisible(),"cat hides with sidebar");
    }
    // Run explicit mode clicks only after checking that navigation dispatched none.
    nav("home");
    auto checkMode=[&](QPushButton *button,QCheckBox *source,int &changes){
        if(!button || !button->isVisible() || !button->isEnabled())return false;
        int clicks=0;
        QObject observer;
        QObject::connect(source,&QCheckBox::clicked,&observer,[&clicks]{++clicks;});
        const bool initial=source->isChecked();
        if(button->isChecked()!=initial)return false;
        button->click();
        const bool forwarded=changes==1 && source->isChecked()!=initial && button->isChecked()==source->isChecked();
        source->setChecked(initial);
        return forwarded && clicks==1 && changes==2 && button->isChecked()==initial;
    };
    verify(checkMode(tun,ui.checkBox_VPN,tunClicks) && sysClicks==0,"TUN forwards once and reflects a source rollback");
    verify(checkMode(system,ui.checkBox_SystemProxy,sysClicks) && tunClicks==2,"system proxy forwards once and reflects a source rollback");
    verify(startClicks==2 && dnsClicks==0 && actionsTriggered==0,"mode tests do not activate unrelated actions");
    v.list->clear();app.processEvents();
    verify(summary && summary->isVisible() && summary->text()==QStringLiteral("Нет выбранных приложений")
           && visibleApps().isEmpty(),"clearing selected apps restores the empty state and hides old rows");
    out<<"TOTAL "<<passed<<"/"<<total<<Qt::endl;
    return passed==total?0:1;
}

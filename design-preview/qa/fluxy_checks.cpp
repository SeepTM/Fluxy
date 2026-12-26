#include <nekobox/ui/FluxyHistory.hpp>
#include <nekobox/ui/FluxServices.hpp>
#include <nekobox/ui/FluxCopy.hpp>
#include <nekobox/ui/FluxRoutes.hpp>
#include <nekobox/ui/FluxyLight.hpp>
#include <QTemporaryDir>
#include <QProcess>
#include <QThread>
#include <nekobox/ui/setting/ProcessPicker.hpp>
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
    if(argc==2 && QByteArray(argv[1])=="--sleep"){QThread::sleep(12);return 0;} QApplication app(argc,argv);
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
    model->appendRow({new QStandardItem("VLESS"),new QStandardItem("example.invalid"),new QStandardItem("Амстердам"),new QStandardItem("42 мс"),new QStandardItem("0 B")});
    ui.proxyListTable->setModel(model);ui.proxyListTable->setSelectionBehavior(QAbstractItemView::SelectRows);ui.proxyListTable->selectRow(0);
    auto *panel=new QWidget(&w);auto v=StudioDesign::buildAppProxyPanel(panel);
    auto *page=new QScrollArea(&w);page->setObjectName("studioAppPage");page->setWidgetResizable(true);page->setWidget(panel);ui.stats_widget->addTab(page,"Applications");
    StudioDesign::syncAppSummary(&w,panel);
    auto *item=new QListWidgetItem(v.list);item->setText("Firefox.exe");item->setData(Qt::UserRole,"C:/Program Files/Mozilla Firefox/Firefox.exe");item->setData(Qt::UserRole+1,false);
    auto *folder=new QListWidgetItem(v.list);folder->setText("Telegram Desktop");folder->setData(Qt::UserRole,"D:/Apps/Telegram Desktop");folder->setData(Qt::UserRole+1,true);
    w.resize(1080,790);w.show();app.processEvents();
    auto *stack=w.findChild<QStackedWidget*>("studioPages");auto *summary=w.findChild<QLabel*>("studioAppSummary");auto *selected=w.findChild<QLabel*>("studioSelectedProfile");auto *primary=w.findChild<QPushButton*>("studioConnect");
    auto getNav=[&](const QString& name){for(auto *b:w.findChildren<QPushButton*>())if(b->property("studioPage").toString()==name)return b;return static_cast<QPushButton*>(nullptr);};
    auto nav=[&](const QString& name){auto *b=getNav(name);if(!b)return false;b->click();app.processEvents();return b->property("studioNavActive").toBool();};
    auto wait=[](){QEventLoop loop;QTimer::singleShot(285,&loop,&QEventLoop::quit);loop.exec();};
    auto base=app.applicationDirPath()+"/next-";
    auto *pet=w.findChild<QComboBox*>("fluxPet");verify(pet&&pet->count()==7,"seven pets");
    if(!pet)return 1;
    QTemporaryDir config;if(!config.isValid())return 1;
    QSettings prefs(config.filePath("window.ini"),QSettings::IniFormat);StudioWindow::bindPet(pet,prefs);
    auto *animal=dynamic_cast<StudioWindow::SidebarCat*>(w.findChild<QWidget*>("showySidebarCat"));
    if(!animal)return 1;
    auto render=[&](QList<int> ids,int scale,QString name){
        QPixmap pix(116*ids.size()*scale,130*scale);pix.fill(QColor("#151b21"));QPainter p(&pix);p.scale(scale,scale);p.translate(8,10);
        for(auto id:ids){Fluxy::draw(p,id);p.translate(116,0);}p.end();pix.save(base+name+".png");
    };
    render({1,6},4,"pair");render({0,1,2,3,4,5,6},2,"pets");
    QPixmap states(960,300);states.fill(QColor("#151b21"));QPainter painter(&states);
    for(int i=0;i<7;++i){
        pet->setCurrentIndex(i);wait();prefs.sync();QComboBox restored;restored.addItems(Fluxy::petLabels());
        QSettings reopened(prefs.fileName(),QSettings::IniFormat);StudioWindow::bindPet(&restored,reopened);
        verify(restored.currentIndex()==i,"pet restored");
        if(i!=1&&i!=6)continue;
        w.resize(1070,610);nav("settings");wait();w.grab().save(base+Fluxy::pets().at(i)+"-window.png");
        for(int compact:{0,1}){
            animal->parentWidget()->setFixedWidth(compact?72:194);wait();
            verify(animal->isVisible()&&animal->width()==(compact?66:88),"pet fits sidebar");
            for(int mood:{0,2,3,4}){animal->react(mood);wait();painter.drawPixmap((i==1?0:480)+(mood?mood-1:0)*120,compact*135,animal->grab());}
        }
        animal->parentWidget()->setFixedWidth(194);
    }
    painter.end();states.save(base+"states.png");
    QTimer::singleShot(240,&w,[&]{
        auto*dlg=qobject_cast<QDialog*>(app.activeModalWidget());if(!dlg)return;
        auto cards=dlg->findChildren<QPushButton*>();for(auto*b:cards)if(b->isCheckable()){verify(b->height()>=126,"card fits");b->click();}
        dlg->findChild<QLineEdit*>()->setText("Бамбук");
        dlg->grab().save(base+"cards.png");dlg->accept();
    });
    Fluxy::petDialog(&w,pet,prefs,[]{});
    verify(Fluxy::petName(6)=="Бамбук"&&pet->currentIndex()==6,"cards saved");
    Fluxy::Mini mini(&w);mini.server->setText("Амстердам");mini.ping->setText("42 мс");mini.speed->setText("↓ 3 МБ/с  ↑ 12 КБ/с");mini.toggle->setText("Подключить приложения");mini.show();wait();
    mini.grab().save(base+"mini.png");mini.hide();
    verify(Fluxy::category("C:/Steam/f.exe")=="Игры"&&Fluxy::category("firefox.exe")=="Браузеры","categories");
    verify(!Fluxy::release({{"tag_name","v5.11.29"}},"5.11.28.7").isEmpty()&&Fluxy::release({{"tag_name","v9.1/../../x"}},"5.11.28.7").isEmpty(),"release allowlist");
    verify(Fluxy::release({{"tag_name","v5.11.28.7"}},"5.11.28.7").isEmpty(),"no downgrade");
    auto report=Fluxy::report(true,2,1,1,1,3,2);bool safe=report.size()==8;for(auto val:report)safe&=val.isDouble()||val.isBool();verify(safe,"report scalar whitelist");
    prefs.setValue(FluxRoutes::key("C:/a.exe"),12);prefs.setValue("flux/children",true);
    auto plan=FluxRoutes::make({"C:/A.exe","C:/b.exe"},prefs);FluxRoutes::Plan copyPlan;
    verify(copyPlan.load(plan.data())&&copyPlan.children&&copyPlan.port("c:/a.exe")==20869&&copyPlan.port("C:/b.exe")==20868,"per app routing");
    verify(copyPlan.inbound(12)["listen"]=="127.0.0.1"&&copyPlan.rule(12,"out")["outbound"]=="out","loopback only");
    verify(!copyPlan.load("{}"),"reject empty plan");
    app.setProperty("fluxMotion",0);animal->syncMotion();pet->setCurrentIndex(1);
    auto still=animal->grab().toImage();wait();verify(still==animal->grab().toImage(),"disabled motion");
    app.setProperty("fluxMotion",2);animal->syncMotion();
    pet->setCurrentIndex(0);
    for(auto size:{QSize(680,500),QSize(1070,610)}){
      w.resize(size);
      for(QString name:{"home","servers","apps","settings"}){
        nav(name);wait();verify(w.size()==size,"layout fits");
        w.grab().save(base+name+QString::number(size.width())+".png");
      }
    }
    nav("home");ui.proxyListTable->clearSelection();primary->click();
    verify(w.property("fluxPage")=="servers","empty selection opens server picker");
    verify(w.findChild<QPushButton*>("fluxStar")->isVisible()&&w.findChild<QPushButton*>("fluxLatency")->isVisible(),"server shortcuts visible");
    ui.proxyListTable->selectRow(0);nav("apps");verify(panel->findChild<QPushButton*>("fluxBrowser")->isVisible(),"browser shortcut visible");
    nav("settings");verify(w.findChild<QCheckBox*>("fluxMinimize")->isVisible()&&w.findChild<QPushButton*>("fluxDiagnose")->isVisible(),"tray and diagnostic shortcuts");
    app.setProperty("fluxAccent",QColor("#e53340"));
    nav("home");nav("servers");nav("apps");
    auto bands=w.findChildren<QWidget*>("fluxHighlight");
    verify(bands.size()==1 && w.findChildren<QWidget*>("fluxPageFade").size()==1,"rapid navigation replaces previous transitions");
    if(!bands.isEmpty()){
        auto pixel=[&]{auto image=bands.first()->grab().toImage();return image.pixelColor(image.rect().center());};
        auto red=pixel();app.setProperty("fluxAccent",QColor("#3456ed"));auto blue=pixel();
        verify(red.red()>red.green()&&blue.blue()>blue.green(),"highlight follows current accent while moving");
    }
    Fluxy::clearTransitions(&w);wait();
    verify(!w.findChild<QWidget*>("fluxHighlight")&&!w.findChild<QWidget*>("fluxPageFade"),"theme change clears animation layers");
    app.setProperty("fluxMotion",0);
    nav("home");nav("apps");verify(!w.findChild<QVariantAnimation*>("fluxMotion"),"instant nav");
    auto color=QColor("#65e5bd");app.setPalette(Fluxy::lightPalette(color));app.setStyleSheet(Fluxy::lightSheet(app.styleSheet(),color));
    for(auto *b:w.findChildren<QPushButton*>("studioNav"))b->setIcon(StudioDesign::navigationIcon(b->property("studioPage").toString()));
    nav("home");wait();w.grab().save(base+"light.png");
    QTemporaryDir tmp;if(!tmp.isValid())return 2;
    auto scratch=tmp.path();QDir().mkpath(scratch+"/old/iblis.leveldb");QDir().mkpath(scratch+"/new/settings");
    auto fixture=[&](QString p,QByteArray data){QFile f(scratch+p);return f.open(QIODevice::WriteOnly)&&f.write(data)==data.size();};
    fixture("/old/iblis.leveldb/CURRENT","MANIFEST-000001");fixture("/old/iblis.leveldb/MANIFEST-000001","data");fixture("/old/iblis.leveldb/LOCK","locked");
    fixture("/old/window.ini","first_start=false");fixture("/old/unknown.exe","mock");fixture("/rules.json","[]");
    verify(Fluxy::settingsCopy(scratch+"/old",scratch+"/new/settings",scratch+"/rules.json")&&!QFile::exists(scratch+"/new/settings/unknown.exe"),"import whitelist");
    verify(Fluxy::importDb(scratch+"/old/iblis.leveldb",scratch+"/new/settings/iblis.leveldb")&&!QFile::exists(scratch+"/new/settings/iblis.leveldb/LOCK"),"copy manifest without lock");
    verify(!Fluxy::importDb(scratch+"/old/iblis.leveldb",scratch+"/new/settings/iblis.leveldb"),"no overwrite");
    Fluxy::History h(tmp.filePath("stats.json"));
    h.begin();QJsonObject snapshot{{"token","test"},{"bytes",QJsonObject{{"one.exe",QJsonArray{100,10}},{"two.exe",QJsonArray{50,20}}}}};
    h.ingest("test",snapshot);h.ingest("test",snapshot);h.ingest("test",QJsonObject{{"token","wrong"}},true);
    h.end("test");Fluxy::History copy(h.file);
    auto day=copy.days.value(h.date()).toObject();auto bytes=day.value("apps").toObject();
    verify(bytes.value("one.exe").toArray().at(0).toInteger()==100,"no double counting");
    verify(bytes.value("two.exe").toArray().at(1).toInteger()==20,"independent programs");
    verify(day.value("events").toArray().size()==1,"disconnect persisted");
    verify(day.value("speed").toArray().size()==1,"rate persisted");
    verify(passed==total,"checks");return passed==total?0:1;
}

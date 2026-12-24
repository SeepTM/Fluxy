#include <nekobox/ui/FluxyHistory.hpp>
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
    model->appendRow({new QStandardItem("VLESS"),new QStandardItem("example.invalid"),new QStandardItem("Mock Profile"),new QStandardItem("Unknown"),new QStandardItem("0 B")});
    ui.proxyListTable->setModel(model);ui.proxyListTable->setSelectionBehavior(QAbstractItemView::SelectRows);ui.proxyListTable->selectRow(0);
    auto *panel=new QWidget(&w);auto v=StudioDesign::buildAppProxyPanel(panel);
    auto *page=new QScrollArea(&w);page->setObjectName("studioAppPage");page->setWidgetResizable(true);page->setWidget(panel);ui.stats_widget->addTab(page,"Applications");
    StudioDesign::syncAppSummary(&w,panel);
    auto *item=new QListWidgetItem(v.list);item->setText("Mock.exe");item->setData(Qt::UserRole,"C:/Mock/Mock.exe");item->setData(Qt::UserRole+1,false);
    auto *folder=new QListWidgetItem(v.list);folder->setText("Mock folder");folder->setData(Qt::UserRole,"C:/Mock/Other");folder->setData(Qt::UserRole+1,true);
    w.resize(1080,790);w.show();app.processEvents();
    auto *stack=w.findChild<QStackedWidget*>("studioPages");auto *summary=w.findChild<QLabel*>("studioAppSummary");auto *selected=w.findChild<QLabel*>("studioSelectedProfile");auto *primary=w.findChild<QPushButton*>("studioConnect");
    auto getNav=[&](const QString& name){for(auto *b:w.findChildren<QPushButton*>())if(b->property("studioPage").toString()==name)return b;return static_cast<QPushButton*>(nullptr);};
    auto nav=[&](const QString& name){auto *b=getNav(name);if(!b)return false;b->click();app.processEvents();return b->property("studioNavActive").toBool();};
    auto wait=[](){QEventLoop loop;QTimer::singleShot(285,&loop,&QEventLoop::quit);loop.exec();};
    auto base=app.applicationDirPath()+"/fluxy-";
    auto *pet=w.findChild<QComboBox*>("fluxPet");verify(pet&&pet->count()==6,"six pets");
    if(!pet)return 1;
    QPixmap lineup(600,120);lineup.fill(QColor("#151b21"));QPainter painter(&lineup);
    for(int i=0;i<6;++i){pet->setCurrentIndex(i);wait();auto *animal=w.findChild<QWidget*>("showySidebarCat");painter.drawPixmap(i*100+6,10,animal->grab());}
    painter.end();lineup.save(base+"pets.png");
    pet->setCurrentIndex(0);
    for(auto size:{QSize(680,500),QSize(1070,610)}){
      w.resize(size);
      for(QString name:{"home","servers","apps","settings"}){
        nav(name);wait();verify(w.size()==size,"layout fits");
        w.grab().save(base+name+QString::number(size.width())+".png");
      }
    }
    app.setProperty("fluxMotion",0);
    nav("apps");verify(!w.findChild<QVariantAnimation*>("fluxMotion"),"instant nav");
    auto color=QColor("#65e5bd");app.setPalette(Fluxy::lightPalette(color));app.setStyleSheet(Fluxy::lightSheet(app.styleSheet(),color));
    for(auto *b:w.findChildren<QPushButton*>("studioNav"))b->setIcon(StudioDesign::navigationIcon(b->property("studioPage").toString()));
    nav("home");wait();w.grab().save(base+"light.png");
    QTemporaryDir tmp;if(!tmp.isValid())return 2;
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

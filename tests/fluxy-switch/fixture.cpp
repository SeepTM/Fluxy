// Link with the GUI objects, replacing main.cpp and GroupUpdater.cpp (see mock.cjs).
#define main fluxyUnusedMain
#include <gharqad/main.cpp>
#undef main
#include <nekobox/configs/sub/GroupUpdater.hpp>
#include <nekobox/configs/sub/SubscriptionPolicy.hpp>
#include <nekobox/configs/sub/SubscriptionId.hpp>
#include <nekobox/ui/setting/ProfileSwitch.hpp>
#include <QTemporaryDir>
#include <nekobox/ui/PasteSubscription.hpp>
#include <nekobox/configs/proxy/V2RayStreamSettings.hpp>
#include <nekobox/ui/StudioDesign.hpp>
#include "ui_mainwindow.h"
#include <QSemaphore>
#include <nekobox/ui/AppTunRules.hpp>
namespace Subscription {
extern QMap<QString,QString> captured;
extern QByteArray fixture;
extern int fixtureStatus;
extern QStringList redirects,requests;
}
#define CHECK(x) do { if(!(x)) std::_Exit(__LINE__); } while(false)

int main(int argc,char **argv){
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString&){});
    QApplication app(argc,argv);
    {
        QJsonObject selected{{"action","route"},{"process_path_regex",QJsonArray{"selected"}},{"outbound","app-specific"}};
        QJsonObject reject{{"action","reject"},{"domain_suffix","invalid"}};
        QJsonObject general{{"action","route"},{"outbound","proxy"},{"network","udp"}};
        QJsonArray routes{selected};
        FluxRoutes::appendAppTunRule(routes,reject);
        FluxRoutes::appendAppTunRule(routes,general);
        CHECK(routes.size()==4 && routes[0]==selected && routes[1]==reject && routes[3]==general);
        const auto scoped=routes[2].toObject();
        CHECK(scoped["outbound"]=="direct" && scoped["mode"]=="and");
        auto conditions=scoped["rules"].toArray();
        CHECK(conditions[0].toObject()["inbound"].toArray().contains("tun-in"));
        CHECK(conditions[0].toObject().contains("process_path_regex") && conditions[1].toObject()["network"]=="udp");
        FluxRoutes::appendAppTunRule(routes,selected);
        general["inbound"]=QJsonArray{"mixed-in"};
        FluxRoutes::appendAppTunRule(routes,general);
        CHECK(routes.size()==6 && routes[4]==selected && routes[5]==general);
    }
    QTemporaryDir tmp;
    CHECK(tmp.isValid() && QDir::setCurrent(tmp.path()));
    CHECK(QFileInfo(QCoreApplication::applicationFilePath()).fileName()=="LocalProbe.exe");
    using namespace Subscription;
    using namespace Configs;
    databaseManager=std::make_shared<FileDatabaseManager>();
    resourceManager=new class Configs::ResourceManager();
    MW_show_log=[](const QString&){};
    MW_dialog_message=[](const QString&,const QString&){};
    loadTranslate("en_US");

    const QString source="https://feed.invalid/list?a=1&b=2";
    CHECK(parsePaste("Подключить: "+source+"\n").text==source);
    CHECK(parsePaste("happ://add/"+source).text==source);
    CHECK(parsePaste("Бот https://t.me/example_bot Подписка "+source).text==source);
    CHECK(!parsePaste("https://t.me/example_bot").error.isEmpty());
    CHECK(!parsePaste("tg://resolve?domain=example_bot").error.isEmpty());
    CHECK(parsePaste("sing-box://import-remote-profile?url=https%3A%2F%2Ffeed.invalid%2Flist%3Fa%3D1%26b%3D2").text==source);
    CHECK(safeRedirect(QUrl(source),"/next")=="https://feed.invalid/next");
    CHECK(safeRedirect(QUrl(source),"https://feed.invalid:8443/path").isEmpty());
    CHECK(safeRedirect(QUrl(source),"http://feed.invalid/path").isEmpty());
    CHECK(parsePaste("v2raytun://import/https%3A%2F%2Ffeed.invalid%2Flist%3Fa%3D1%26b%3D2").text==source);
    CHECK(parsePaste("clash://install-config?url=https%3A%2F%2Ffeed.invalid%2Flist%3Fa%3D1%26b%3D2&name=A").text==source);
    CHECK(!parsePaste("happ://crypt5/synthetic").error.isEmpty());
    CHECK(!parsePaste(source+" https://other.invalid/sub").error.isEmpty());
    CHECK(!parsePaste("http://feed.invalid").error.isEmpty());
    CHECK(!parsePaste("https://user@feed.invalid/list").error.isEmpty());
    CHECK(parsePaste("Мой сервер: socks://127.0.0.1:10101#Test").text=="socks://127.0.0.1:10101#Test");
    const QDir qa(QCoreApplication::applicationDirPath());
    if(QFile::exists(qa.filePath("Studio.qss"))){
        QFile css(qa.filePath("Studio.qss"));CHECK(css.open(QIODevice::ReadOnly));
        app.setStyle("Fusion");app.setPalette(StudioDesign::palette());app.setFont(QFont("Segoe UI",10));
        app.setStyleSheet(QString::fromUtf8(css.readAll()));
        QMainWindow win;win.setAttribute(Qt::WA_DontShowOnScreen);
        Ui::MainWindow ui;ui.setupUi(&win);CHECK(StudioDesign::applyMainWindow(&win));
        win.show();StudioDesign::navigate(&win,"servers");
        win.findChild<QPushButton*>("fluxChanges")->show();
        for(int width:{680,1070}){
            win.resize(width,width==680?500:610);app.processEvents();
            CHECK(win.grab().save(qa.filePath(QString("servers%1.png").arg(width))));
        }
        Fluxy::PasteSubscription dialog(&win);dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.show();app.processEvents();CHECK(dialog.grab().save(qa.filePath("paste.png")));
        auto *entry=dialog.findChild<QPlainTextEdit*>("fluxPasteText");CHECK(entry && entry->toPlainText().isEmpty());
        entry->setPlainText("Ссылка на подписку: "+source);
        dialog.findChild<QPushButton*>("fluxPasteConfirm")->click();
        CHECK(dialog.result()==QDialog::Accepted && dialog.input.text==source);
        app.setStyleSheet("");
    }
    using S=Fluxy::ProfileSwitch;
    S s;
    CHECK(s.begin(1,1)==S::None && s.begin(1,2)==S::Pause);
    CHECK(s.begin(1,3)==S::None && s.ready()==S::None);
    CHECK(s.paused()==S::Start && s.started(2)==S::Resume && s.ready()==S::Connected);
    CHECK(s.begin(2,3)==S::Pause && s.paused()==S::Start && s.started(-1)==S::Pause);
    CHECK(s.target==2 && s.paused()==S::Start && s.started(2)==S::Resume && s.ready()==S::Restored);
    CHECK(s.begin(2,4)==S::Pause && s.paused()==S::Start && s.cancel()==S::None && s.started(4)==S::Stop);
    CHECK(s.begin(2,4)==S::Pause && s.paused()==S::Start && s.started(4)==S::Resume);
    CHECK(s.failed()==S::Pause && s.paused()==S::Start && s.failed()==S::Hold && s.cancel()==S::Stop);
    CHECK(!allowDevice(false,false,false,true) && allowDevice(false,false,true,true));
    CHECK(!allowDevice(true,true,true,true));
    CHECK(filteredHeaders({{"X-HwiD","x"},{"X-Ver-Os","x"},{"Other","ok"}},false).size()==1);
    auto count=[](const QByteArray &body){
        RawUpdater updater;
        updater.update(QString::fromUtf8(body));
        return updater.proxies.size();
    };
    const QByteArray multi=R"({"outbounds":[{"protocol":"vless","tag":"edge","settings":{"vnext":[{},{"address":"a.invalid","port":443,"users":[{},{"id":"10000000-0000-4000-8000-000000000001"},{"id":"10000000-0000-4000-8000-000000000002"}]},{"address":"b.invalid","port":443,"users":[{"id":"10000000-0000-4000-8000-000000000003"}]}]}}]})";
    CHECK(count(multi)==3);
    auto wrapped=QByteArray("socks://127.0.0.1:10101#Test").toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);
    wrapped.insert(9,"\r\n");
    CHECK(count(wrapped)==1);
    CHECK(count("proxies:\n  - {name: Example, type: socks5, server: a.invalid, port: 1080}")==1);
    CHECK(count("proxies: &a [*a]")==0);
    CHECK(count("happ://crypt5/invalid")==0);
    CHECK(count(R"([{"type":"socks","server":"a.invalid","server_port":80}])")==1);
    RawUpdater transport;
    transport.update(R"({"outbounds":[{"protocol":"vless","settings":{"vnext":[{"address":"edge.invalid","port":443,"users":[{"id":"10000000-0000-4000-8000-000000000001"}]}]},"streamSettings":{"network":"ws","security":"reality","realitySettings":{"serverName":"example.invalid","publicKey":"test-key","shortId":"01","fingerprint":"chrome"},"wsSettings":{"headers":{"Host":"host.invalid","X-Example":"example"},"path":"/ws"}}}]})");
    CHECK(transport.proxies.size()==1);
    auto bean=transport.proxies.front()->bean();
    auto stream=Configs::GetStreamSettingsConst(bean.get());
    CHECK(stream && stream->sni=="example.invalid" && stream->reality_pbk=="test-key" && stream->reality_sid=="01");
    CHECK(stream->headers.contains("X-Example"));
    CHECK(stream->path=="/ws" && stream->host=="host.invalid" && stream->utlsFingerprint=="chrome");
    CHECK(count(R"({"outbounds":[{"protocol":"socks","settings":{"servers":[{"address":"a.invalid","port":1080,"users":[{},{"user":"a","pass":"1"},{"user":"b","pass":"2"}]},{"address":"b.invalid","port":1081}]}}]})")==3);
    CHECK(count(R"({"outbounds":[{"protocol":"trojan","settings":{"servers":[{"address":"a.invalid","port":443,"password":"test"},{"address":"b.invalid","port":443,"password":"test"}]}}]})")==2);
    CHECK(count(R"({"type":"tor","tag":"tor"})")==1);
    CHECK(count("[{\"inbounds\":[],"+multi.mid(1)+"]")==3);
    CHECK(count(R"({"outbounds":[{"protocol":"shadowsocks","settings":{"servers":[{},{"address":"a.invalid","port":123,"method":"aes-128-gcm","password":"test"},{"address":"b.invalid","port":124,"method":"aes-128-gcm","password":"test"}]}}]})")==2);
    CHECK(count(R"({"type":"socks","server":"a.invalid","server_port":80})")==1);
    CHECK(count(R"({"inbounds":[],"outbounds":[{"type":"socks","server":"a.invalid","server_port":80}]})")==1);
    CHECK(count(QByteArray("socks://127.0.0.1:10101#Test").toBase64())==1);
    auto group=ProfileManager::NewGroup();
    group->name="Previous";group->is_subscription=true;profileManager->AddGroup(group);
    const QString endpoint="https://api.buzzz.ink/api/sub/fixture";
    bool applied=false;
    auto update=[&](bool deny=false){
        applied=false;
        groupUpdater->Update([&](auto){applied=true;},endpoint,group->id,true,true,{{"X-HWID","forbidden"}},{},deny);
    };
    dataStore->sub_send_hwid=false;
    fixture="socks://127.0.0.1:10101#Test";
    update();
    CHECK(applied && group->profiles.size()==1 && captured.size()==1 && captured["User-Agent"].startsWith("Fluxy/"));
    const auto ids=group->profiles;
    dataStore->user_agent="Happ";
    update();
    CHECK(applied && group->profiles==ids && captured["User-Agent"]=="Happ" && !captured.contains("x-hwid"));
    dataStore->user_agent="bad\r\nX-Extra: header";
    CHECK(dataStore->GetUserAgent()==dataStore->GetUserAgent(true));
    dataStore->user_agent="Incy";
    group->name="Unchanged";
    const auto timestamp=group->getExtra()->sub_last_update;
    for(bool clear:{true,false}){
        dataStore->sub_clear=clear;
        for(auto bad:{"","<html>","{","[]","{}","not a subscription",R"({"type":"error","message":"expired"})",R"({"inbounds":[],"outbounds":[]})",R"({"type":"socks","server":"broken"})",R"({"outbounds":[{"type":"http"}]})",
                      R"({"status":"error","outbounds":[{"type":"socks","server":"bad.invalid","server_port":80}]})"}){
            fixture=bad;update();
            CHECK(!applied && group->profiles==ids && group->name=="Unchanged");
            CHECK(group->getExtra()->sub_last_update==timestamp);
        }
    }
    windowSettings->settings().setValue("flux/buzzId",true);
    fixtureStatus=403;
    update();
    CHECK(!applied && captured["x-hwid"].size()==32 && group->profiles==ids);
    auto originalBuzzId=captured["x-hwid"];
    auto store=windowSettings->settings();
    CHECK(saveSharedHwid(store,"Office-A_42"));
    update();
    CHECK(captured["x-hwid"]=="Office-A_42" && captured["x-device-model"]=="Desktop");
    CHECK(captured["User-Agent"]=="Incy");
    update(true);
    CHECK(!applied && captured.size()==1);
    windowSettings->settings().setValue("flux/buzzId",false);
    update();
    CHECK(!captured.contains("x-hwid"));
    CHECK(saveSharedHwid(store,{}));
    dataStore->sub_send_hwid=true;
    fixtureStatus=302;update(true);
    CHECK(!applied && captured.size()==1 && group->profiles==ids);
    update();
    auto id=captured.value("x-hwid");
    CHECK(!applied && id==originalBuzzId && captured.size()==5 && group->profiles==ids);
    fixtureStatus=200;fixture=multi;update();
    CHECK(applied && captured["x-hwid"]==id && group->profiles.size()==3);
    update();
    CHECK(applied && group->profiles.size()==3);
    CHECK(usageText(group->getExtra()->info).contains("Лимит устройств  3"));
    CHECK(usageText(group->getExtra()->info).contains("Осталось"));
    auto paste=[&](QString text){
        auto input=parsePaste(text);CHECK(input.error.isEmpty());
        QSemaphore done;
        groupUpdater->ImportPaste(input.text,input.remote,[](auto){},[&]{done.release();});
        CHECK(done.tryAcquire(1,10000));
    };
    const auto initial=profileManager->groups.size();
    fixtureStatus=403;
    paste(source);
    CHECK(profileManager->groups.size()==initial);
    fixtureStatus=200;fixture=multi;
    dataStore->user_agent="  Custom Client/2.0 (Windows)  ";
    paste("happ://add/"+source);
    CHECK(profileManager->groups.size()==initial+1 && !captured.contains("x-hwid"));
    CHECK(captured["User-Agent"]=="Custom Client/2.0 (Windows)");
    const auto existing=profileManager->GetGroup(profileManager->groupsTabOrder.last());
    const auto original=existing->profiles;
    CHECK(original.size()==3);
    paste(source+"#title");
    CHECK(profileManager->groups.size()==initial+1 && existing->profiles==original && !captured.contains("x-hwid"));
    requests.clear();redirects={"/next","/final"};
    paste(source);
    CHECK(requests.size()==3 && requests.last()=="https://feed.invalid/final" && existing->profiles==original);
    CHECK(captured["User-Agent"]=="Custom Client/2.0 (Windows)");
    dataStore->user_agent.clear();
    requests.clear();redirects={"https://other.invalid/new"};
    paste(source);
    CHECK(requests.size()==1 && existing->profiles==original);
    requests.clear();redirects={"/x","/y","/z","/four"};
    paste(source);
    CHECK(requests.size()==4 && existing->profiles==original);
    requests.clear();redirects={"/next"};update();
    CHECK(requests.size()==1 && !applied);
    fixtureStatus=302;paste(source);
    CHECK(existing->profiles==original);
    fixtureStatus=200;fixture=QByteArray(MaxPayload+1,'x');paste(source);
    CHECK(existing->profiles==original);
    dataStore->current_group=existing->id;
    paste("socks://127.0.0.1:20202#One");
    paste("socks://127.0.0.1:20202#One");
    CHECK(profileManager->groups.size()==initial+2);
    CHECK(profileManager->GetGroup(profileManager->groupsTabOrder.last())->profiles.size()==1);
    std::_Exit(0);
}

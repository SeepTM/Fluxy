// Link with the GUI objects, replacing main.cpp and GroupUpdater.cpp (see mock.cjs).
#define main fluxyUnusedMain
#include <gharqad/main.cpp>
#undef main
#include <nekobox/configs/sub/GroupUpdater.hpp>
#include <nekobox/configs/sub/SubscriptionPolicy.hpp>
#include <nekobox/ui/setting/ProfileSwitch.hpp>
#include <QTemporaryDir>
namespace Subscription {
extern QMap<QString,QString> captured;
extern QByteArray fixture;
extern int fixtureStatus;
}
#define CHECK(x) do { if(!(x)) std::_Exit(__LINE__); } while(false)

int main(int argc,char **argv){
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString&){});
    QApplication app(argc,argv);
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
    update();
    CHECK(applied && group->profiles==ids);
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
    update(true);
    CHECK(!applied && captured.size()==1);
    windowSettings->settings().setValue("flux/buzzId",false);
    dataStore->sub_send_hwid=true;
    fixtureStatus=302;update(true);
    CHECK(!applied && captured.size()==1 && group->profiles==ids);
    update();
    auto id=captured.value("x-hwid");
    CHECK(!applied && id.size()==32 && captured.size()==5 && group->profiles==ids);
    fixtureStatus=200;fixture=multi;update();
    CHECK(applied && captured["x-hwid"]==id && group->profiles.size()==3);
    update();
    CHECK(applied && group->profiles.size()==3);
    std::_Exit(0);
}

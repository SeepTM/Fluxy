#include <nekobox/ui/setting/GuardSession.hpp>
#include <nekobox/ui/setting/AppTunLaunch.hpp>
#include <nekobox/ui/ServerQuality.hpp>
#include <nekobox/ui/setting/AppChildren.hpp>
#include <cassert>
#include <QTemporaryDir>
#include <nekobox/ui/FluxRoutes.hpp>
#define FLUXY_CHANNEL_TEST
#include "../../src/gharqad/ui/setting/GuardWorker.inc"

struct Fake {
    QString failureStage()const{return "проверка доступа";}
    bool sealed=false;
    DWORD arm(QStringList paths,QStringList exclusions,bool dns){
        return paths==QStringList{"папка с пробелами"}&&exclusions==QStringList{"Discord.exe"}&&dns?0:5;
    }
    DWORD bindTun(QString name){return name=="test"?0:2;}
    DWORD seal(){sealed=true;return 0;}
    DWORD refresh(QStringList){return 0;}
};
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    if(argc==2){
        Fake guard;
        bool orphan=false;
        auto rc=guardChannel(GetStdHandle(STD_INPUT_HANDLE),GetStdHandle(STD_OUTPUT_HANDLE),
            GetStdHandle(STD_ERROR_HANDLE),guard,[&](DWORD e){assert(!e&&guard.sealed);orphan=true;});
        return orphan?12:rc;
    }
    {
        using namespace Fluxy;
        for(int id:{-1,42}){
            assert(startupMode({},true,id)==StartupMode::Idle);
            assert(startupMode({"-tray"},false,id)==StartupMode::Idle);
            assert(startupMode({"-tray","-deeplink"},true,id)==StartupMode::Idle);
        }
        assert(startupMode({"-tray","-portable"},true,42)==StartupMode::Apps);
        assert(startupMode({"-tray"},true,-1)==StartupMode::Restore);
        QTemporaryDir tmp;assert(tmp.isValid());
        QSettings prefs(tmp.filePath("test.ini"),QSettings::IniFormat);
        prefs.setValue(FluxRoutes::key("C:/A.exe"),123);
        for(bool tun:{false,true}){
            auto plan=FluxRoutes::sharedServer({"C:/A.exe","C:/B.exe"},prefs,tun);
            assert(plan.ids.size()==2&&plan.ports.isEmpty()&&plan.tunMode==tun);
            for(auto id:plan.ids)assert(id==-1);
            assert(prefs.value(FluxRoutes::key("C:/A.exe")).toInt()==123);
        }
        assert(requestElevation(false,false,false,false,{}));
        for(int i=1;i<16;i++)assert(!requestElevation(i&1,i&2,i&4,i&8,{}));
        for(auto opt:{"-deeplink","-no-admin"})assert(!requestElevation(false,false,false,false,{opt}));
        assert(elevationArguments(45,false,"",{"-tray","unknown"})=="-fluxy-elevated 45 -portable -tray");
        assert(elevationArguments(7,true,"C:\\my profile",{})=="-fluxy-elevated 7 -appdata \"C:/my profile\"");
        assert(elevationArguments(0,true,"",{}).isEmpty());
        assert(elevationArguments(7,true,"bad\"path",{}).isEmpty());
        GuardSession failed;
        assert(failed.arm({}, {},false)==ERROR_ACCESS_DENIED);
        assert(failed.failureStage()=="проверка доступа");
        GuardSession guard;
        assert(!guard.arm({"папка с пробелами"},{"Discord.exe"},true));
        assert(guard.bindTun("missing")&&!guard.hasTunnel());
        assert(!guard.bindTun("test")&&guard.hasTunnel());
        assert(!guard.seal()&&!guard.hasTunnel());
    }
    for(bool release:{true,false}){
        QProcess child;
        child.start(app.applicationFilePath(),{"--app-tun-guard"});
        assert(child.waitForStarted(3000));
        child.write("{\"op\":\"ar");
        child.write("m\",\"paths\":[\"папка с пробелами\"],\"exceptions\":[\"Discord.exe\"],\"dns\":true}\n");
        assert(child.waitForReadyRead(3000)&&child.readLine()=="0 0\n");
        if(release)child.write("{\"op\":\"release\"}\n");
        child.closeWriteChannel();
        assert(child.waitForFinished(3000)&&child.exitCode()==(release?0:12));
    }
    using Fluxy::serverCost;
    assert(serverCost(0,{},"",true,true)==INT_MAX);
    assert(serverCost(35,{33,35,34},"60Mbps",false,false)<serverCost(15,{15,-1,90},"60Mbps",false,false));
    assert(serverCost(35,{},"60Mbps",true,true)<serverCost(35,{},"60Mbps",false,true));
    assert(serverCost(35,{},"2Gbps",false,false)<serverCost(35,{},"50Kbps",false,false));
    QMap<DWORD,FluxRoutes::ProcessPath> tree{
        {1,{0,10,"c:/apps/main.exe"}},{2,{1,11,"c:/bin/worker.exe"}},
        {3,{2,13,"c:/bin/grandchild.exe"}},{4,{1,2,"c:/bin/reused.exe"}},
        {5,{1,14,"c:/bin/discord.exe"}},{6,{1,14,"c:/bin/except.exe"}},
        {7,{1,16,"c:/windows/system32/svchost.exe"}}};
    auto children=FluxRoutes::childrenOf(tree,{"c:/apps"},{"c:/bin/except.exe"},{"c:/windows"});
    assert(children.size()==2);
    FluxRoutes::Plan plan;plan.ids["c:/apps"]=42;
    assert(FluxRoutes::appendChildren(plan,children).size()==2);
    assert(plan.ids.value("c:/bin/worker.exe")==42&&plan.ids.value("c:/bin/grandchild.exe")==42);
}

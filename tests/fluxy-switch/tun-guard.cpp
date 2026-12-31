// No fwpuclnt or iphlpapi linkage. All system operations use inert doubles.
#include <winsock2.h>
#include <windows.h>
#include <netioapi.h>
#include <fwpmu.h>
#include <QtCore>
#include <cassert>

namespace Fake {
struct Rule { GUID layer; QString path; UINT64 allowed; };
struct Session { QList<Rule> rules; bool live=false; };
QList<Session*> sessions;
int failAt=0, step=0;
bool fail(){return ++step==failAt;}
DWORD openEngine(void*,int,void*,const FWPM_SESSION0 *s,HANDLE *handle){
    assert(s->flags==1);
    if(fail())return 5;
    auto *session=new Session;
    sessions.append(session);
    *handle=session;
    return 0;
}
void closeEngine(HANDLE handle){
    auto *s=static_cast<Session*>(handle);
    assert(sessions.removeOne(s));
    if(s->live && !sessions.empty())assert(sessions.last()->live);
    delete s;
}
DWORD commit(HANDLE handle){
    if(fail())return 5;
    static_cast<Session*>(handle)->live=true;
    return 0;
}
DWORD lookup(const wchar_t *path,FWP_BYTE_BLOB **out){
    static FWP_BYTE_BLOB blob;
    static QString saved;
    if(fail())return 5;
    saved=QDir::fromNativeSeparators(QString::fromWCharArray(path));
    blob.data=reinterpret_cast<UINT8*>(saved.data());
    blob.size=UINT32(saved.size()*sizeof(QChar));
    *out=&blob;
    return 0;
}
DWORD adapter(const wchar_t *,NET_LUID *id){id->Value=77;return fail()?5:0;}
DWORD add(HANDLE,FWPM_FILTER0*,void*,void*);
}
#define FwpmEngineOpen0 Fake::openEngine
#define FwpmEngineClose0 Fake::closeEngine
#define FwpmTransactionBegin0(...) (Fake::fail()?5:0)
#define FwpmSubLayerAdd0(...) (Fake::fail()?5:0)
#define FwpmTransactionCommit0 Fake::commit
#define FwpmTransactionAbort0(...) ((void)0)
#define FwpmFreeMemory0(p) ((void)(p))
#define FwpmGetAppIdFromFileName0 Fake::lookup
#define FwpmFilterAdd0 Fake::add
#define ConvertInterfaceAliasToLuid Fake::adapter
#include <nekobox/ui/setting/AppTunGuard.hpp>

DWORD Fake::add(HANDLE handle,FWPM_FILTER0 *f,void*,void*){
    if(fail())return 5;
    assert(f->action.type==FWP_ACTION_BLOCK);
    auto c=f->filterCondition;
    assert(c[0].fieldKey==AppWfp::appId && c[0].matchType==FWP_MATCH_EQUAL);
    assert(c[1].fieldKey==AppWfp::flags && c[1].matchType==FWP_MATCH_FLAGS_NONE_SET);
    assert(c[1].conditionValue.uint32==FWP_CONDITION_FLAG_IS_LOOPBACK);
    auto blob=c[0].conditionValue.byteBlob;
    auto file=QString::fromUtf16(reinterpret_cast<const char16_t*>(blob->data),blob->size/2);
    auto n=f->numFilterConditions;
    if(file.endsWith("svchost.exe")){
        const auto &port=c[--n];
        assert(port.fieldKey==AppWfp::remotePort && port.matchType==FWP_MATCH_EQUAL);
        assert(port.conditionValue.type==FWP_UINT16 && port.conditionValue.uint16==53);
    }
    assert(n==2 || n==3);
    const bool output=f->layerKey==AppWfp::connect4 || f->layerKey==AppWfp::connect6;
    if(n==3){
        assert(c[2].fieldKey==(output?AppWfp::nextHop:AppWfp::local));
        assert(c[2].matchType==FWP_MATCH_NOT_EQUAL && c[2].conditionValue.type==FWP_UINT64);
    }
    static_cast<Session*>(handle)->rules.append(Rule{f->layerKey,
        file,
        n==3?*c[2].conditionValue.uint64:0});
    return 0;
}
int main(){
    using namespace Fake;
    QTemporaryDir dir;
    assert(dir.isValid());
    assert(QDir(dir.path()).mkdir("bin"));
    QString path=dir.filePath("bin/client.exe");
    QFile file(path);
    assert(file.open(QIODevice::WriteOnly));file.close();
    {
        AppTunGuard guard;
        assert(!guard.arm({dir.path()}));
        auto *initial=sessions.first();
        assert(initial->live && initial->rules.size()==4);
        for(int i=1;i<=9;++i){
            step=0;failAt=i;
            assert(guard.bindTun("test")!=0);
            assert(!guard.failureStage().isEmpty());
            if(i==2)assert(guard.failureStage().contains("WFP"));
            if(i==4)assert(guard.failureStage().contains("подуровня"));
            if(i>=5 && i<=8)assert(guard.failureStage().contains("client.exe"));
            assert(sessions.size()==1 && sessions.first()==initial && initial->live);
            for(auto &rule:initial->rules)assert(!rule.allowed);
        }
        failAt=0;
        for(int cycle=0;cycle<10000;++cycle){
            assert(!guard.bindTun("test"));
            assert(guard.hasTunnel());
            assert(sessions.size()==1 && sessions.first()->live);
            for(auto layer:{AppWfp::connect4,AppWfp::connect6,AppWfp::receive4,AppWfp::receive6}){
                auto blocked=[&](QString exe,UINT64 iface){
                    for(auto &r:sessions.first()->rules)
                        if(r.layer==layer && r.path==exe && r.allowed!=iface)return true;
                    return false;
                };
                assert(blocked(path,9) && blocked(path,13) && !blocked(path,77));
                assert(!blocked("Discord.exe",9));
            }
            assert(!guard.seal() && !guard.hasTunnel());
            for(auto &rule:sessions.first()->rules)assert(!rule.allowed);
        }
    }
    assert(sessions.empty());
    {
        AppTunGuard guard;
        auto discord=dir.filePath("bin/Discord.exe");
        QFile d(discord);assert(d.open(QIODevice::WriteOnly));d.close();
        assert(!guard.arm({dir.path()},{discord.toLower()},true));
        assert(!guard.bindTun("test")&&sessions.first()->rules.size()==8);
        QFile added(dir.filePath("bin/new.exe"));assert(added.open(QIODevice::WriteOnly));added.close();
        assert(file.remove());
        failAt=1;step=0;
        assert(guard.refresh({dir.path()})&&guard.count()==1);
        failAt=0;
        assert(!guard.refresh({dir.path()})&&guard.count()==2);
        assert(sessions.first()->rules.size()==12);
        for(auto rule:sessions.first()->rules)assert(rule.path!=discord&&rule.allowed==77);
        assert(!guard.seal());
        for(auto rule:sessions.first()->rules)assert(!rule.allowed);
    }
    assert(sessions.empty());
}

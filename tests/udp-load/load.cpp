// Standalone offline benchmark. WORKER_PATH is a source copy, never a live worker.
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>
#include <cstring>
static DWORD owner=71001, other=0;
static unsigned short testPort=31000;
static int queries=0;
static bool exact=false,mixedBind=false;
static int bad=0,tcpQueries=0;
static unsigned short tcpRemote=27015;
static int listenerCase=0;
static DWORD inaccessible=0;
static DWORD tcpStub(void* data,ULONG* size,BOOL,ULONG family,TCP_TABLE_CLASS type,ULONG){
    ++tcpQueries;
    if(family!=AF_INET)return ERROR_NOT_SUPPORTED;
    if(type==TCP_TABLE_OWNER_PID_LISTENER){
        MIB_TCPROW_OWNER_PID listener[3]{};
        const ULONG bytes=sizeof(listener)+4;
        if(!data||*size<bytes){*size=bytes;return ERROR_INSUFFICIENT_BUFFER;}
        for(int i=0;i<3;i++){
            listener[i].dwLocalAddr=htonl(INADDR_LOOPBACK);
            listener[i].dwLocalPort=htons(20868+i);
            listener[i].dwOwningPid=owner;
        }
        if(listenerCase==1)listener[1].dwLocalPort=htons(30000);
        if(listenerCase==2)listener[2].dwOwningPid=inaccessible;
        if(listenerCase==3)listener[0].dwLocalAddr=10;
        *static_cast<DWORD*>(data)=3;
        std::memcpy(static_cast<unsigned char*>(data)+4,listener,sizeof(listener));
        *size=bytes;return NO_ERROR;
    }
    static MIB_TCPROW_OWNER_PID entries[512]{};
    const auto bytes=ULONG(sizeof(entries)+4);
    if(!data || *size<bytes){*size=bytes;return ERROR_INSUFFICIENT_BUFFER;}
    auto &row=entries[511];
    row.dwOwningPid=owner;row.dwState=MIB_TCP_STATE_SYN_SENT;
    row.dwLocalPort=htons(testPort);row.dwRemotePort=htons(tcpRemote);
    row.dwLocalAddr=10;row.dwRemoteAddr=20;
    *static_cast<DWORD*>(data)=512;
    std::memcpy(static_cast<unsigned char*>(data)+4,entries,sizeof(entries));
    *size=bytes;
    return NO_ERROR;
}
#define GetExtendedTcpTable tcpStub
static DWORD tableStub(void* data,ULONG* size,BOOL,ULONG family,UDP_TABLE_CLASS,ULONG){
    ++queries;
    if(bad==1)return ERROR_ACCESS_DENIED;
    if(bad==4 && data){bad=0;*static_cast<DWORD*>(data)=0;return NO_ERROR;}
    constexpr int rows=384;
    static MIB_UDPROW_OWNER_PID ipv4[rows]{};
    static MIB_UDP6ROW_OWNER_PID ipv6[rows]{};
    static bool init=false;
    if(!init){
        for(int i=0;i<rows;i++){
            ipv4[i].dwLocalPort=ipv6[i].dwLocalPort=htons(1000+i);
            ipv4[i].dwOwningPid=ipv6[i].dwOwningPid=500+i;
        }
        init=true;
    }
    const bool v6=family==AF_INET6;
    auto bytes=v6?sizeof(ipv6):sizeof(ipv4);
    if(!data || *size<bytes+4){*size=ULONG(bytes+4);return ERROR_INSUFFICIENT_BUFFER;}
    for(int i=0;i<2;++i){
        ipv4[i].dwLocalPort=ipv6[i].dwLocalPort=htons(!i||other?testPort:10);
        ipv4[i].dwOwningPid=ipv6[i].dwOwningPid=i?other:owner;
        ipv4[i].dwLocalAddr=ipv6[i].ucLocalAddr[0]=mixedBind&&i?!exact*10:exact?10:0;
    }
    *static_cast<DWORD*>(data)=bad==2?0xffffffff:bad==3?0:rows;
    memcpy(static_cast<unsigned char*>(data)+4,v6?(void*)ipv6:(void*)ipv4,bytes);
    return NO_ERROR;
}
static HANDLE ownProcess(DWORD flags,BOOL inherit,DWORD pid){
    if(pid==inaccessible)return nullptr;
    return OpenProcess(flags,inherit,GetCurrentProcessId());
}
#define OpenProcess ownProcess
#define GetExtendedUdpTable tableStub
static SOCKET forbiddenSocket(int,int,int){std::abort();}
#define socket forbiddenSocket
#include WORKER_PATH
#undef socket
#undef OpenProcess
#undef GetExtendedUdpTable
static WINDIVERT_IPHDR incoming{};
static WINDIVERT_UDPHDR datagram{};
static BOOL parseStub(const VOID*,UINT,PWINDIVERT_IPHDR* ip,PWINDIVERT_IPV6HDR*,UINT8*,
 PWINDIVERT_ICMPHDR*,PWINDIVERT_ICMPV6HDR*,PWINDIVERT_TCPHDR*,PWINDIVERT_UDPHDR* udp,PVOID*,UINT*,PVOID*,UINT*){
    *ip=&incoming;*udp=&datagram;return TRUE;
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
#ifdef FLUX_R3
    if(argc>1 && std::strcmp(argv[1],"listeners")==0){
        Selection policy;
        policy.ownDir=Selection::pathDir(imagePath(owner));
        policy.plan.ports[11]=20869;policy.plan.ports[12]=20870;
        inaccessible=74000;
        if(!correctSocksOwner(policy,SocksPort,true))return 11;
        for(listenerCase=1;listenerCase<=3;listenerCase++)
            if(correctSocksOwner(policy,SocksPort,true))return 11+listenerCase;
        listenerCase=1;
        if(!correctSocksOwner(policy,SocksPort,false))return 15;
        puts("listeners 5/5");return 0;
    }
#endif
    Engine plain,selected;
    plain.api.parse=parseStub;
    Tuple t{};t.local.bytes[0]=10;t.remote.bytes[0]=20;t.localPort=testPort;t.remotePort=27015;
    int errors=0;
    auto check=[&](bool ok){if(!ok)++errors;};
    const auto path=imagePath(owner);
    check(!path.isEmpty());
    selected.selection.exe={path};selected.selection.plan.ids[path]=12;selected.selection.plan.index();
    auto flow=std::make_shared<UdpFlow>();flow->tuple=t;flow->port=20869;flow->pid=owner;
    selected.udpFlows.emplace(t,flow);
    // Guard on a miss: no real network operation is permitted, even if a test fails.
    bool drop=false;
    auto lookup=[&](Engine &e){drop=false;return e.findOrCreateUdp(t,drop);};
    selected.guarded=true;lookup(selected);check(drop);selected.guarded=false;
    for(bool v6:{false,true})for(bool bound:{false,true}){
        t.local.v6=t.remote.v6=v6;exact=bound;
        check(udpOwner(t)==owner);other=71002;
        auto conflict=udpOwner(t);check(conflict==0 || conflict==0xffffffff);other=0;
        ++owner;check(udpOwner(t)==owner);--owner;
    }
    t.local.v6=t.remote.v6=false;
    check(lookup(selected)==flow && !drop);
    selected.selection.plan.ports[12]=20870;lookup(selected);check(drop && flow->cancel);
    flow->cancel=false;selected.selection.plan.ports[12]=20869;
    owner++;lookup(selected);check(drop && flow->cancel);owner--;flow->cancel=false;
    for(int i=0;i<192;i++){
        auto f=std::make_shared<UdpFlow>();f->tuple=t;f->listenPort=40000+i;
        Tuple key=t;key.remotePort=100+i;plain.udpReverse.emplace(key,f);
#ifdef OPTIMIZED
        plain.listeners.emplace(f->listenPort,t.local);
#endif
    }
    incoming.DstAddr=10;datagram.DstPort=htons(40006);
    check(plain.dropExternal(nullptr,0));datagram.DstPort=htons(testPort);
    check(!plain.dropExternal(nullptr,0));
#ifndef FLUX_R3
    for(int i=0;i<1024;i++){auto k=t;k.remotePort=2000+i;plain.direct[k]={1,Clock::now()};}
#endif
    std::atomic<bool> stop=false;int cycles=0;
    auto maintain=[&]{
        auto last=plain.lastCleanup;plain.cleanup();if(last!=plain.lastCleanup)cycles++;
    };
#ifdef OPTIMIZED
    std::thread housekeeping([&]{while(!stop){maintain();std::this_thread::sleep_for(20ms);}});
#endif
    const bool churn=argc>1 && std::strcmp(argv[1],"churn")==0;
    const bool burst=argc>1 && std::strcmp(argv[1],"burst")==0;
    const int count=128000;
#ifdef OPTIMIZED
    // A signalled handle must not let an old process identity survive PID reuse.
    {
        ImageCache cache;
        auto &slot=cache.entries[(owner>>2)%cache.entries.size()];
        slot.handle=CreateEventW(nullptr,TRUE,TRUE,nullptr);
        slot.pid=owner;slot.path="expired";
        check(cache.lookup(owner)==path);
        Engine drain;
        for(int i=0;i<32;++i){
            auto f=std::make_shared<UdpFlow>();f->tuple=t;f->listenPort=42000+i;
            auto key=t;key.remotePort=300+i;
            drain.udpReverse.emplace(key,f);
            drain.udpFlows.emplace(key,f);
            drain.listeners.emplace(f->listenPort,t.local);
            f->thread=std::thread([]{});
            f->doneAt=GetTickCount64()-5000;f->done=true;
        }
        drain.lastCleanup=Clock::now()-3s;drain.cleanup();
        check(drain.udpFlows.empty()&&drain.udpReverse.empty()&&drain.listeners.empty());
        drain.stop();drain.stop();
        Engine collision;
        collision.selection.exe={path};
        auto &direct=collision.selection.images.entries[(72000>>2)%256];
        direct.handle=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        direct.pid=72000;direct.path="synthetic/direct.exe";
        collision.guarded=true;
        for(bool v6:{false,true})for(bool bound:{false,true}){
            t.local.v6=t.remote.v6=v6;exact=bound;
            for(bool mixed:{false,true}){
                mixedBind=mixed;
                other=72000;
                check(!lookup(plain)&&!drop);
                check(!lookup(collision)&&drop);
                std::swap(owner,other);
                check(!lookup(collision)&&drop);
                other=0;
                check(!lookup(collision)&&!drop);
                owner=71001;check(!lookup(collision)&&drop);
            }
            mixedBind=false;
            for(bad=1;bad<=3;bad++)check(!lookup(plain)&&drop);
            bad=0;
            inaccessible=74000;other=inaccessible;
            check(!lookup(plain)&&drop);
            owner=inaccessible;other=0;check(!lookup(plain)&&drop);
            inaccessible=0;owner=71001;
        }
        t.local.v6=t.remote.v6=false;
        SetEvent(direct.handle);
        owner=72000;check(!lookup(collision)&&drop);
        owner=71001;
        bad=3;check(!lookup(selected)&&drop);bad=0;
        check(lookup(selected)==flow&&!drop);
    }
#endif
    selected.selection.plan.children=true;
    selected.selection.refreshed=GetTickCount64();
    selected.selection.parents[owner]=owner+1;
    check(selected.selection.ruleFor(owner,"synthetic/child.exe")==path);
    selected.selection.plan.children=false;
    check(selected.selection.ruleFor(owner,"synthetic/child.exe").isEmpty());
    int lost=0,transient=0,protect=0;
#ifdef OPTIMIZED
    {
        Engine tcp;
        tcp.selection.exe={path};tcp.selection.plan=selected.selection.plan;
        drop=false;auto f=tcp.findOrCreate(t,true,100,drop);
        check(f&&!drop&&f->port==20869);
        check(tcp.findOrCreate(t,false,101,drop)==f&&!drop);
        check(!tcp.findOrCreate(t,true,102,drop)&&drop);
        tcpRemote=27016;auto next=t;next.remotePort=tcpRemote;tcp.guarded=true;drop=false;
        check(!tcp.findOrCreate(next,true,100,drop)&&drop);
        tcpRemote=27015;
#ifdef FLUX_R3
        tcp.guarded=false;
        tcpRemote=27017;drop=false;
        check(!tcp.findOrCreate(next,true,103,drop)&&drop);
        tcpRemote=27015;
#ifdef FLUX_DEFERRED
        bad=4;check(!lookup(selected)&&drop&&selected.unknown);
#else
        selected.retryOwnerAfter={};bad=4;check(lookup(selected)==flow&&!drop);
#endif
        flow->cancel=true;check(!lookup(selected)&&drop);flow->cancel=false;
        Engine stale;
        stale.udpFlows.emplace(t,flow);flow->done=true;
        other=72000;check(!lookup(stale)&&!drop);other=0;flow->done=false;
#endif
    }
#endif
    std::vector<double> backlog;backlog.reserve(count);
    std::vector<double> samples;samples.reserve(count);queries=0;tcpQueries=0;
    const auto start=Clock::now();
    for(int i=0;i<count;i++){
        const int batch=burst?400:200;
        auto arrival=start+(i/batch)*(burst?20ms:10ms);
        if(i%batch==0)std::this_thread::sleep_until(arrival);
        int k=i%10;
        if(k==7 && (churn || i%500==7))owner=73000+(i/10)%4096;
        if(k==8)t.local.v6=t.remote.v6=true;
        if(burst && k==7)owner=(i%1000==7)?73000+(i/10)%4096:71001+4*((i/10)%12);
        const auto began=Clock::now();
        if(burst && k==0){
            auto tcp=t;tcp.remotePort=tcpRemote=10000+(i/10)%30000;drop=false;
            check(!plain.findOrCreate(tcp,true,i+1,drop)&&!drop);
        }else if(burst && k==1){
            auto tcp=t;tcp.remotePort=tcpRemote;drop=false;
            check(!plain.findOrCreate(tcp,false,1,drop)&&!drop);
        }else if(burst && k==6 && i%400==6){
            bad=4;++transient;check(!lookup(plain));if(drop)lost++;bad=0;
        }else if(burst && k==5 && i%400==5){
            other=72000;check(!lookup(selected)&&drop);if(drop)++protect;other=0;
        }else if(k<4)check(!plain.dropExternal(nullptr,0));
        else if(k==4)check(lookup(selected)==flow && !drop);
        else if(k==9){auto tcp=t;tcp.remotePort=2000+i%1024;drop=false;check(!plain.findOrCreate(tcp,false,1,drop) && !drop);}
        else {t.remotePort=k==6?50000:27015;check(!lookup(plain)&&!drop);t.remotePort=27015;}
#ifndef OPTIMIZED
        maintain();
#endif
        samples.push_back(std::chrono::duration<double,std::micro>(Clock::now()-began).count());
        backlog.push_back(std::chrono::duration<double,std::micro>(began-arrival).count());
        t.local.v6=t.remote.v6=false;owner=71001;
    }
    auto elapsed=std::chrono::duration<double>(Clock::now()-start).count();
    stop=true;
#ifdef OPTIMIZED
    housekeeping.join();
#endif
    std::sort(samples.begin(),samples.end());
    std::sort(backlog.begin(),backlog.end());
    printf("%s wait99=%.3f waitMax=%.3f lost=%d/%d protect=%d tcp=%d ",burst?"burst":churn?"churn":"mixed",backlog[count*99/100],backlog.back(),lost,transient,protect,tcpQueries);
    printf("count=%d seconds=%.3f cycles=%d queries=%d errors=%d p50=%.3f p95=%.3f p99=%.3f max=%.3f us\n",
        count,elapsed,cycles,queries,errors,samples[count/2],samples[count*95/100],samples[count*99/100],samples.back());
    return errors||cycles<3 || (burst && protect!=320);
}

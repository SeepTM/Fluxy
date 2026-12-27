// No driver, sockets or system tables. Compile once with the baseline and
// once with FLUX_DEFERRED. Only handles to this test process are opened.
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <chrono>
#include <algorithm>
using TestClock=std::chrono::steady_clock;
static constexpr int limit=300;
struct Row{int delay=0,mode=0;bool v6=false,udp=false,selected=false;};
static std::array<Row,limit> rows;
static int total=0;
static TestClock::time_point start;
static LONGLONG created=0;
static constexpr DWORD proxied=71004,plain=71008;
static HANDLE own(DWORD access,BOOL inherit,DWORD){return OpenProcess(access,inherit,GetCurrentProcessId());}
template<class T,bool udp,bool v6,bool module>
static DWORD readTable(void *ptr,ULONG *length){
    int ms=int(std::chrono::duration_cast<std::chrono::milliseconds>(TestClock::now()-start).count());
    auto table=static_cast<T*>(ptr);
    auto size=ULONG(offsetof(T,table)+sizeof(table->table[0])*2*total);
    if(!ptr || *length<size){*length=size;return ERROR_INSUFFICIENT_BUFFER;}
    *length=size;table->dwNumEntries=0;
    for(int i=0;i<total;i++){
        const auto &s=rows[i];
        if(s.v6!=v6 || s.udp!=udp || s.delay>ms)continue;
        for(int duplicate=0;duplicate<=(s.mode==1);duplicate++){
            auto &r=table->table[table->dwNumEntries++];r={};
            r.dwLocalPort=htons(20000+i);
            r.dwOwningPid=(s.selected!=bool(duplicate))?proxied:plain;
            if constexpr(v6)r.ucLocalAddr[0]=10;else r.dwLocalAddr=10;
            if constexpr(!udp){
                r.dwRemotePort=htons(31000);r.dwState=MIB_TCP_STATE_SYN_SENT;
                if constexpr(v6)r.ucRemoteAddr[0]=20;else r.dwRemoteAddr=20;
            }else if(duplicate){
                if constexpr(v6)r.ucLocalAddr[0]=0;else r.dwLocalAddr=0;
            }
            if constexpr(module)r.liCreateTimestamp.QuadPart=s.mode==2?created+100000000:created;
        }
    }
    return NO_ERROR;
}
static DWORD udpTable(void *ptr,ULONG *size,BOOL,ULONG af,UDP_TABLE_CLASS c,ULONG){
    if(c==UDP_TABLE_OWNER_MODULE)return af==AF_INET?readTable<MIB_UDPTABLE_OWNER_MODULE,true,false,true>(ptr,size):readTable<MIB_UDP6TABLE_OWNER_MODULE,true,true,true>(ptr,size);
    return af==AF_INET?readTable<MIB_UDPTABLE_OWNER_PID,true,false,false>(ptr,size):readTable<MIB_UDP6TABLE_OWNER_PID,true,true,false>(ptr,size);
}
static DWORD tcpTable(void *ptr,ULONG *size,BOOL,ULONG af,TCP_TABLE_CLASS c,ULONG){
    if(c==TCP_TABLE_OWNER_MODULE_ALL)return af==AF_INET?readTable<MIB_TCPTABLE_OWNER_MODULE,false,false,true>(ptr,size):readTable<MIB_TCP6TABLE_OWNER_MODULE,false,true,true>(ptr,size);
    return af==AF_INET?readTable<MIB_TCPTABLE_OWNER_PID,false,false,false>(ptr,size):readTable<MIB_TCP6TABLE_OWNER_PID,false,true,false>(ptr,size);
}
static SOCKET forbidden(int,int,int){std::abort();}
#define OpenProcess own
#define GetExtendedTcpTable tcpTable
#define GetExtendedUdpTable udpTable
#define socket forbidden
#include WORKER_PATH
#undef socket
#undef GetExtendedTcpTable
#undef GetExtendedUdpTable
#undef OpenProcess
struct Data{
    int index=0,order=0;
    WINDIVERT_IPHDR ip{};
    WINDIVERT_IPV6HDR v6{};
    WINDIVERT_TCPHDR tcp{};
    WINDIVERT_UDPHDR udp{};
    long long sent=0;
};
static int errors=0,accepted=0,blocked=0,udpOk=0,tcpOk=0;
static int previous[limit];
static std::vector<double> latencies,cost;
static BOOL parse(const VOID* data,UINT,PWINDIVERT_IPHDR* ip,PWINDIVERT_IPV6HDR* v6,UINT8*,
 PWINDIVERT_ICMPHDR*,PWINDIVERT_ICMPV6HDR*,PWINDIVERT_TCPHDR* tcp,PWINDIVERT_UDPHDR* udp,PVOID*,UINT*,PVOID*,UINT*){
    auto &p=*static_cast<Data*>(const_cast<void*>(data));auto &r=rows[p.index];
    if(r.v6)*v6=&p.v6;else *ip=&p.ip;
    if(r.udp)*udp=&p.udp;else *tcp=&p.tcp;
    return TRUE;
}
static BOOL sent(HANDLE,const VOID* data,UINT,UINT*,const WINDIVERT_ADDRESS* addr){
    auto &p=*static_cast<const Data*>(data);const auto &r=rows[p.index];
    if(r.mode || r.selected==bool(addr->Outbound) || p.order<=previous[p.index])errors++;
    previous[p.index]=p.order;
    ++accepted;if(r.udp)++udpOk;else ++tcpOk;
    latencies.push_back((TestClock::now().time_since_epoch().count()-p.sent)*1e-6);
    return TRUE;
}
static BOOL checksums(VOID*,UINT,WINDIVERT_ADDRESS*,UINT64){return TRUE;}
static void transmit(Engine &e,int i,int order){
    Data d{};d.index=i;d.order=order;
    d.ip.SrcAddr=10;d.ip.DstAddr=20;
    d.v6.SrcAddr[0]=10;d.v6.DstAddr[0]=20;
    d.tcp.SrcPort=d.udp.SrcPort=htons(20000+i);d.tcp.DstPort=d.udp.DstPort=htons(31000);d.tcp.Syn=1;d.tcp.SeqNum=i+10;
    WINDIVERT_ADDRESS addr{};addr.Outbound=TRUE;
    LARGE_INTEGER q;QueryPerformanceCounter(&q);addr.Timestamp=q.QuadPart;
    const auto now=TestClock::now();d.sent=now.time_since_epoch().count();
#ifdef FLUX_DEFERRED
    e.process(reinterpret_cast<unsigned char*>(&d),sizeof(d),addr);
#else
    bool drop=false;e.reflect(reinterpret_cast<unsigned char*>(&d),sizeof(d),addr,drop);
    if(!drop)sent(nullptr,&d,sizeof(d),nullptr,&addr);else ++blocked;
#endif
    cost.push_back(std::chrono::duration<double,std::micro>(TestClock::now()-now).count());
}
static void setup(Engine &e){
    e.v4.port=e.v6.port=10001;e.api.parse=parse;e.api.send=sent;e.api.checksums=checksums;
    e.selection.exe={"synthetic/client.exe"};e.selection.plan.ids[e.selection.exe.first()]=7;e.selection.plan.index();
    for(DWORD pid:{proxied,plain}){
        auto &slot=e.selection.images.slotFor(pid);
        slot.pid=pid;slot.handle=own(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        slot.path=pid==proxied?"synthetic/client.exe":"synthetic/direct.exe";
    }
    std::fill_n(previous,limit,-1);
    for(int i=0;i<total;i++)if(rows[i].selected && rows[i].udp){
        Tuple t{};t.local.v6=t.remote.v6=rows[i].v6;t.local.bytes[0]=10;t.remote.bytes[0]=20;t.localPort=20000+i;t.remotePort=31000;
        auto f=std::make_shared<UdpFlow>();f->tuple=t;f->pid=proxied;f->port=20869;f->listenPort=41000+i;f->translated=42000+i;
        e.udpFlows.emplace(t,f);
    }
    FILETIME ft;GetSystemTimePreciseAsFileTime(&ft);created=(LONGLONG(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;
    start=TestClock::now();
}
#ifdef FLUX_DEFERRED
static void drain(Engine &e){
    auto until=TestClock::now()+2s;
    while(!e.pending.empty()&&TestClock::now()<until){
        WaitForSingleObject(e.resolver.ready,100);
        OwnerResult reply;
        while(e.resolver.take(reply))e.complete(reply);
    }
    if(!e.pending.empty()||e.pendingBytes||e.pendingPackets)++errors;
}
#endif
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    constexpr int bursts=60;
    unsigned recovered=0,conflicts=0,expiry=0;
    for(int b=0;b<bursts;b++){
        total=128;
        for(int i=0;i<total;i++)rows[i]={std::array<int,4>{0,4,9,16}[i/32],0,bool(i&2),bool(i&1),bool(i&4)};
        Engine e;setup(e);
#ifdef FLUX_DEFERRED
        e.resolver.start();
#endif
        for(int j=0;j<2;j++)for(int i=0;i<total;i++)transmit(e,i,j);
#ifdef FLUX_DEFERRED
        drain(e);
        blocked+=e.dropped;recovered+=e.udpRecovered+e.tcpRecovered;
#endif
        for(const auto &[_,f]:e.flows)if(f->port!=20869)++errors;
    }
    std::sort(latencies.begin(),latencies.end());std::sort(cost.begin(),cost.end());
    printf("input=%d sent=%d udp=%d tcp=%d recovered=%u drops=%d errors=%d dispatch99=%.2fus dispatchMax=%.2fus end99=%.2fms endMax=%.2fms\n",
        bursts*256,accepted,udpOk,tcpOk,recovered,blocked,errors,cost[cost.size()*99/100],cost.back(),latencies[latencies.size()*99/100],latencies.back());
#ifdef FLUX_DEFERRED
    // Mixed wildcard/exact conflicts, stale port ownership and missing rows.
    {
        total=96;for(int i=0;i<total;i++)rows[i]={i<64?6:2000,i<32?1:i<64?2:0,bool(i&2),bool(i&1),false};
        Engine e;setup(e);e.resolver.start();
        for(int i=0;i<total;i++)transmit(e,i,0);
        drain(e);conflicts=e.ambiguous;expiry=e.expired;
        if(conflicts!=64||expiry!=32||e.dropped!=96)++errors;
    }
    for(int turn=0;turn<2;turn++){
        total=280;for(int i=0;i<total;i++)rows[i]={2000,0,false,true,false};
        Engine e;setup(e);e.resolver.start();
        for(int j=0;j<3;j++)for(int i=0;i<total;i++)transmit(e,i,j);
        if(e.pendingPackets!=512 || e.pending.size()!=256 || e.overflow!=328)++errors;
        if(turn)e.stopping=true;else ++e.generation;
        drain(e);if(e.cancelled!=512||e.dropped!=840)++errors;
        e.stopping=false;e.stop();e.stop();
    }
    printf("conflict=%u expired=%u errors=%d\n",conflicts,expiry,errors);
#endif
    return errors?1:0;
}
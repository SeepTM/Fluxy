// Native application-only SOCKS5 proxy. No ProxiFyre, virtual NIC or system proxy.
// Uses the independently signed WinDivert library only for packet transport.
// Exact Windows TCP ownership is checked at the start of each new connection.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <nekobox/global/LaunchOptions.hpp>
#include <windows.h>
#include <iphlpapi.h>
#include <tlhelp32.h>
#include <nekobox/ui/FluxRoutes.hpp>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringList>
#include <QUuid>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "../../../3rdparty/windivert/windivert.h"
#include <nekobox/ui/setting/NativeAppProxyWorker.h>
#include <nekobox/ui/setting/NativeAppProxyUdpRelay.h>

namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr uint16_t SocksPort = 20868;
constexpr size_t MaxFlows = 512;
constexpr size_t MaxUdpFlows = 256;

struct Ip {
    bool v6 = false;
    std::array<unsigned char,16> bytes{};
    bool operator==(const Ip &o) const { return v6 == o.v6 && bytes == o.bytes; }
};
struct Tuple {
    Ip local, remote;
    uint16_t localPort = 0, remotePort = 0;
    bool operator==(const Tuple &o) const {
        return local == o.local && remote == o.remote &&
            localPort == o.localPort && remotePort == o.remotePort;
    }
};
struct TupleHash {
    size_t operator()(const Tuple &t) const {
        size_t h = 1469598103934665603ull;
        auto mix = [&](unsigned char b) { h = (h ^ b) * 1099511628211ull; };
        mix(t.local.v6);
        for (auto b : t.local.bytes) mix(b);
        for (auto b : t.remote.bytes) mix(b);
        mix(t.localPort & 255); mix(t.localPort >> 8);
        mix(t.remotePort & 255); mix(t.remotePort >> 8);
        return h;
    }
};
Ip ip4(const void *p) { Ip a; std::memcpy(a.bytes.data(),p,4); return a; }
Ip ip6(const void *p) { Ip a; a.v6=true; std::memcpy(a.bytes.data(),p,16); return a; }
bool isNonGlobalRoute(const Ip &a) {
    // Loopback, unspecified, multicast and link-local cannot safely be reflected.
    const auto &b=a.bytes;
    if (!a.v6) return b[0]==0 || b[0]==127 || b[0]>=224 ||
        (b[0]==169 && b[1]==254);
    bool zero=std::all_of(b.begin(),b.end()-1,[](auto x){return x==0;});
    return zero || b[0]==0xff || (b[0]==0xfe && (b[1]&0xc0)==0x80);
}
bool decodeSocket(const sockaddr_storage &a, Ip &ip, uint16_t &port) {
    if (a.ss_family==AF_INET) {
        auto &v=*reinterpret_cast<const sockaddr_in*>(&a);
        ip=ip4(&v.sin_addr); port=ntohs(v.sin_port); return true;
    }
    if (a.ss_family==AF_INET6) {
        auto &v=*reinterpret_cast<const sockaddr_in6*>(&a);
        ip=ip6(&v.sin6_addr); port=ntohs(v.sin6_port); return true;
    }
    return false;
}
QString cleanCanonical(const QString &path) {
    QFileInfo fi(path);
    QString p=fi.canonicalFilePath();
    if (p.isEmpty()) return {};
    return QDir::cleanPath(QDir::fromNativeSeparators(p)).toCaseFolded();
}
bool isBelow(const QString &path,const QString &dir) {
    return path.size()>dir.size() && path.startsWith(dir) && path[dir.size()]=='/';
}
QString imagePath(DWORD pid) {
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!p) return {};
    std::vector<wchar_t> b(32768);
    DWORD n=static_cast<DWORD>(b.size());
    BOOL ok=QueryFullProcessImageNameW(p,0,b.data(),&n);
    CloseHandle(p);
    return ok ? cleanCanonical(QString::fromWCharArray(b.data(),n)) : QString();
}
// A handle becomes signalled when its process exits, even if Windows reuses
// the PID. Only the packet thread uses this bounded, worker-local cache.
struct ImageCache {
    struct Entry {
        HANDLE handle=nullptr;
        DWORD pid=0;
        QString path;
        quint64 created=0,used=0;
        ~Entry(){if(handle)CloseHandle(handle);}
    };
    std::array<Entry,256> entries;
    quint64 clock=0;
    // Keep hot processes even when several PIDs hash to the same bucket.
    Entry &slotFor(DWORD pid){
        const auto first=(pid>>2)%entries.size();
        auto *victim=&entries[first];
        for(size_t i=0;i<4;i++){
            auto &candidate=entries[(first+64*i)%entries.size()];
            if(candidate.handle&&candidate.pid==pid)return candidate;
            if(candidate.used<victim->used)victim=&candidate;
        }
        return *victim;
    }
    QString lookup(DWORD pid,bool *hit=nullptr){
        auto &slot=slotFor(pid);
        slot.used=++clock;
        if(slot.handle && slot.pid==pid && WaitForSingleObject(slot.handle,0)==WAIT_TIMEOUT){
            if(hit)*hit=true;
            return slot.path;
        }
        if(slot.handle){CloseHandle(slot.handle);slot.handle=nullptr;}
        HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
        if(!h)return imagePath(pid);
        std::array<wchar_t,32768> buffer;
        DWORD n=DWORD(buffer.size());
        QString path;
        if(QueryFullProcessImageNameW(h,0,buffer.data(),&n))
            path=cleanCanonical(QString::fromWCharArray(buffer.data(),n));
        if(path.isEmpty() || WaitForSingleObject(h,0)!=WAIT_TIMEOUT){CloseHandle(h);return {};}
        slot.handle=h;slot.pid=pid;slot.path=path;slot.created=0;
        return path;
    }
};
struct Selection {
    mutable ImageCache images;
    FluxRoutes::Plan plan;
    mutable QMap<DWORD,DWORD> parents;
    mutable ULONGLONG refreshed=0;
    quint64 birth(DWORD pid)const{
        auto &entry=images.slotFor(pid);
        const bool cached=entry.handle && entry.pid==pid && WaitForSingleObject(entry.handle,0)==WAIT_TIMEOUT;
        if(cached && entry.created)return entry.created;
        HANDLE h=cached?entry.handle:OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!h)return 0;
        FILETIME a{},b{},c{},d{};bool ok=GetProcessTimes(h,&a,&b,&c,&d);
        if(!cached)CloseHandle(h);
        auto result=ok?(quint64(a.dwHighDateTime)<<32)|a.dwLowDateTime:0;
        if(cached)entry.created=result;
        return result;
    }
    QString match(const QString &path)const{
        if(!pathIsSelected(path))return {};
        if(exe.contains(path))return path;
        QString best;for(auto &d:dirs)if(d.size()>best.size()&&isBelow(path,d))best=d;
        return best;
    }
    QString ruleFor(DWORD pid,const QString &path,bool *known=nullptr)const{
        auto direct=match(path);
        if(!direct.isEmpty()||!plan.children||path.isEmpty()||isBelow(path,ownDir)||isBelow(path,windowsDir))return direct;
        auto now=GetTickCount64();
        if(now-refreshed>600||!refreshed||!parents.contains(pid)){
            parents.clear();refreshed=now;
            auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
            if(snapshot==INVALID_HANDLE_VALUE){if(known)*known=false;return {};}
            PROCESSENTRY32W e{};e.dwSize=sizeof(e);
            if(Process32FirstW(snapshot,&e))do{parents[e.th32ProcessID]=e.th32ParentProcessID;}while(Process32NextW(snapshot,&e));
            if(GetLastError()!=ERROR_NO_MORE_FILES)parents.clear();
            CloseHandle(snapshot);
        }
        auto created=birth(pid);
        if(!created||!parents.contains(pid)){if(known)*known=false;return {};}
        for(int i=0;i<16&&created;++i){
            auto ancestor=parents.value(pid);
            if(ancestor<=4||ancestor==pid||ancestor==parent||ancestor==GetCurrentProcessId())break;
            auto time=birth(ancestor);if(!time||time>created)break;
            auto rule=match(images.lookup(ancestor));if(!rule.isEmpty())return rule;
            pid=ancestor;created=time;
        }
        return {};
    }
    QStringList exe, dirs;
    QString ownExe, ownDir, windowsDir;
    DWORD parent=0;

    static QString pathDir(const QString &p) {
        const qsizetype i=p.lastIndexOf('/');
        return i>=0 ? p.left(i) : QString();
    }
    bool pathIsSelected(const QString &p) const {
        if(p.isEmpty() || p==ownExe || p==ownDir+"/nekobox_core.exe" ||
           p==ownDir+"/nekobox.exe" || p==ownDir+"/appproxybroker.exe") return false;
        // Never intercept system executables even if a broad ancestor was supplied.
        if(!windowsDir.isEmpty() && (p==windowsDir || isBelow(p,windowsDir))) return false;
        if(exe.contains(p)) return true;
        for(const auto &d:dirs) if(isBelow(p,d)) return true;
        return false;
    }
    QString selectedPath(DWORD pid,uint16_t &port,bool *known=nullptr) const {
        if(pid<=4 || pid==parent || pid==GetCurrentProcessId()) return {};
        bool hit=false;
        auto path=images.lookup(pid,&hit);
        if(path.isEmpty()){if(known)*known=false;return {};}
        // A new process may reuse a PID while the process tree is still cached.
        if(!hit && plan.children)parents.remove(pid);
        auto rule=ruleFor(pid,path,known);if(rule.isEmpty())return {};
        port=plan.port(rule);return path;
    }
    bool load(const QString &path, QString &error) {
        ownExe=cleanCanonical(QCoreApplication::applicationFilePath());
        ownDir=pathDir(ownExe);
        wchar_t wd[MAX_PATH];
        UINT n=GetWindowsDirectoryW(wd,MAX_PATH);
        if(n && n<MAX_PATH) windowsDir=cleanCanonical(QString::fromWCharArray(wd,n));
        QFile f(path);
        if(!f.open(QIODevice::ReadOnly) || f.size()>1024*1024) {
            error=QStringLiteral("Application selection is unreadable."); return false;
        }
        QJsonParseError pe;
        QJsonDocument data=QJsonDocument::fromJson(f.readAll(),&pe);
        if(pe.error!=QJsonParseError::NoError || !data.isArray() ||
            data.array().size()>1024) {
            error=QStringLiteral("Application selection is invalid."); return false;
        }
        for(const auto &v:data.array()) {
            if(!v.isString()) { error=QStringLiteral("Invalid selection entry."); return false; }
            const auto s=v.toString();
            QFileInfo fi(s);
            if(!fi.isAbsolute() || s.contains('*') || s.contains('?')) {
                error=QStringLiteral("Selection requires explicit absolute paths."); return false;
            }
            QString p=cleanCanonical(s);
            if(p.isEmpty() || p.startsWith("//")) {
                error=QStringLiteral("Selection is missing or not local."); return false;
            }
            if(fi.isDir()){
                if(QDir(p).isRoot() || p==ownDir || isBelow(ownDir,p) ||
                   p==windowsDir || (!windowsDir.isEmpty() &&
                   (isBelow(windowsDir,p)||isBelow(p,windowsDir)))){
                    error=QStringLiteral("System or whole-drive folders cannot be selected."); return false;
                }
                if(!dirs.contains(p)) dirs.push_back(p);
            } else if(fi.isFile() && fi.suffix().compare("exe",Qt::CaseInsensitive)==0) {
                if(p==ownExe || p==ownDir+"/nekobox_core.exe" || p==ownDir+"/nekobox.exe" ||
                   p==ownDir+"/appproxybroker.exe" ||
                   (!windowsDir.isEmpty() && isBelow(p,windowsDir))) {
                    error=QStringLiteral("The proxy engine or Windows system executable cannot be selected."); return false;
                }
                if(!exe.contains(p)) exe.push_back(p);
            } else {
                error=QStringLiteral("Select executable files or directories."); return false;
            }
        }
        if(exe.isEmpty() && dirs.isEmpty()) {
            error=QStringLiteral("Select at least one application or folder."); return false;
        }
        return true;
    }
};
bool writeJson(const QString &path,const QJsonObject &obj) {
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly)) return false;
    QByteArray b=QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return f.write(b)==b.size() && f.commit();
}
// A command applies only to its worker session and one switch attempt.
// Do not release the guard until the same resume command is still current
// after testing every route and the controller can read our acknowledgement.
struct SwitchGate {
    QString paused,completed;
    template<class Read,class Ready,class Report>
    void poll(const QString &token,std::atomic<bool> &guarded,Read read,Ready ready,Report report){
        if(guarded && paused.isEmpty())return;
        const auto command=read();
        const auto fields=QString::fromUtf8(command).split('|');
        if(fields.size()!=3 || fields[0]!=token || fields[1].size()!=32 || fields[1]==completed)return;
        if(fields[2]=="pause" && paused!=fields[1]){
            guarded=true;
            paused=fields[1];
            if(!report("paused",paused))paused.clear();
        }else if(fields[2]=="resume" && fields[1]==paused && ready() && command==read()){
            if(report("active",paused)){
                completed=paused;
                paused.clear();
                guarded=false;
            }
        }
    }
};

struct Status {
    QString dir,token;
    bool write(const QString &state,const QString &detail={}) const {
        return writeJson(dir+"/AppProxyWorkerStatus.json",
                         {{"token",token},{"status",state},{"detail",detail}});
    }
    bool stopRequested() const {
        QFile f(dir+"/AppProxyStop.signal");
        return f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.read(256)).trimmed()==token;
    }
};
struct Socket {
    SOCKET s=INVALID_SOCKET;
    Socket()=default;
    explicit Socket(SOCKET x):s(x){}
    Socket(const Socket&)=delete;
    Socket& operator=(const Socket&)=delete;
    Socket(Socket&&x) noexcept :s(x.s){x.s=INVALID_SOCKET;}
    Socket& operator=(Socket&&x) noexcept {
        if(this!=&x){reset();s=x.s;x.s=INVALID_SOCKET;} return *this;
    }
    ~Socket(){reset();}
    void reset(){if(s!=INVALID_SOCKET){closesocket(s);s=INVALID_SOCKET;}}
    explicit operator bool() const {return s!=INVALID_SOCKET;}
};
bool configureSocket(SOCKET s) {
    DWORD timeout=3000;
    return setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout))==0 &&
        setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout))==0;
}
bool recvAll(SOCKET s,void *buf,size_t n) {
    auto p=static_cast<char*>(buf);
    while(n) { int got=recv(s,p,static_cast<int>(n),0); if(got<=0)return false; p+=got;n-=got; }
    return true;
}
bool sendAll(SOCKET s,const void *buf,size_t n) {
    auto p=static_cast<const char*>(buf);
    while(n) { int sent=send(s,p,static_cast<int>(n),0); if(sent<=0)return false; p+=sent;n-=sent; }
    return true;
}
Socket connectLocal(uint16_t port) {
    Socket s(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(!s || !configureSocket(s.s))return {};
    sockaddr_in a{}; a.sin_family=AF_INET; a.sin_port=htons(port); a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    u_long nonblock=1;
    if(ioctlsocket(s.s,FIONBIO,&nonblock)!=0)return {};
    int rc=connect(s.s,reinterpret_cast<sockaddr*>(&a),sizeof(a));
    if(rc!=0){
        int err=WSAGetLastError();
        if(err!=WSAEWOULDBLOCK && err!=WSAEINPROGRESS)return {};
        fd_set wr,ex; FD_ZERO(&wr);FD_ZERO(&ex);FD_SET(s.s,&wr);FD_SET(s.s,&ex);
        timeval tv{2,0};
        if(select(0,nullptr,&wr,&ex,&tv)<=0 || FD_ISSET(s.s,&ex))return {};
        int e=0,n=sizeof(e);
        if(getsockopt(s.s,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&e),&n)!=0 || e)return {};
    }
    nonblock=0;
    if(ioctlsocket(s.s,FIONBIO,&nonblock)!=0)return {};
    return s;
}
bool socksGreeting(SOCKET s) {
    const unsigned char greeting[]{5,1,0};
    unsigned char response[2]{};
    return sendAll(s,greeting,sizeof(greeting)) && recvAll(s,response,2) &&
        response[0]==5 && response[1]==0;
}
std::vector<unsigned char> socksConnectRequest(const Tuple &t) {
    std::vector<unsigned char> msg{5,1,0,static_cast<unsigned char>(t.remote.v6?4:1)};
    msg.insert(msg.end(),t.remote.bytes.begin(),t.remote.bytes.begin()+(t.remote.v6?16:4));
    msg.push_back(static_cast<unsigned char>(t.remotePort>>8));
    msg.push_back(static_cast<unsigned char>(t.remotePort&255));
    return msg;
}
bool socksConnect(SOCKET s,const Tuple &t) {
    if(!socksGreeting(s)) return false;
    const auto msg=socksConnectRequest(t);
    if(!sendAll(s,msg.data(),msg.size())) return false;
    unsigned char h[4]{};
    if(!recvAll(s,h,sizeof(h)) || h[0]!=5 || h[1]!=0 || h[2]!=0) return false;
    unsigned int n=0;
    if(h[3]==1)n=4;
    else if(h[3]==4)n=16;
    else if(h[3]==3){unsigned char len;if(!recvAll(s,&len,1))return false;n=len;}
    else return false;
    std::array<unsigned char,257> tail{};
    return recvAll(s,tail.data(),n+2);
}
// Exact owner match. Unknown/ambiguous ownership is never redirected.
DWORD tcpOwner(const Tuple &t) {
    // Do not retain ownership decisions across SYNs, only reuse allocation.
    thread_local std::vector<unsigned char> table(65536);
    const ULONG af=t.local.v6?AF_INET6:AF_INET;
    ULONG size=0;
    DWORD r=ERROR_INSUFFICIENT_BUFFER;
    for(int i=0;i<3 && r==ERROR_INSUFFICIENT_BUFFER;++i){
        size=ULONG(table.size());
        r=GetExtendedTcpTable(table.data(),&size,FALSE,af,TCP_TABLE_OWNER_PID_ALL,0);
        if(r==ERROR_INSUFFICIENT_BUFFER){
            if(size>16*1024*1024)return 0;
            table.resize(size);
        }
    }
    const auto stride=t.local.v6?sizeof(MIB_TCP6ROW_OWNER_PID):sizeof(MIB_TCPROW_OWNER_PID);
    if(r!=NO_ERROR||size<sizeof(DWORD)||size>table.size()||
       *reinterpret_cast<const DWORD*>(table.data())>(size-sizeof(DWORD))/stride)return 0;
    DWORD pid=0;
    auto match=[&](DWORD owner){
        if(!pid)pid=owner;
        else if(pid!=owner)pid=0xffffffff;
    };
    if(!t.local.v6){
        const auto *tab=reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(table.data());
        for(DWORD i=0;i<tab->dwNumEntries;++i){
            const auto &x=tab->table[i];
            if(x.dwState==MIB_TCP_STATE_LISTEN || x.dwState==MIB_TCP_STATE_TIME_WAIT ||
               x.dwState==MIB_TCP_STATE_DELETE_TCB)continue;
            if(ntohs(static_cast<u_short>(x.dwLocalPort))==t.localPort &&
               ntohs(static_cast<u_short>(x.dwRemotePort))==t.remotePort &&
               ip4(&x.dwLocalAddr)==t.local && ip4(&x.dwRemoteAddr)==t.remote)match(x.dwOwningPid);
        }
    }else{
        const auto *tab=reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(table.data());
        for(DWORD i=0;i<tab->dwNumEntries;++i){
            const auto &x=tab->table[i];
            if(x.dwState==MIB_TCP_STATE_LISTEN || x.dwState==MIB_TCP_STATE_TIME_WAIT ||
               x.dwState==MIB_TCP_STATE_DELETE_TCB)continue;
            if(ntohs(static_cast<u_short>(x.dwLocalPort))==t.localPort &&
               ntohs(static_cast<u_short>(x.dwRemotePort))==t.remotePort &&
               ip6(x.ucLocalAddr)==t.local && ip6(x.ucRemoteAddr)==t.remote)match(x.dwOwningPid);
        }
    }
    return pid==0xffffffff?0:pid;
}
// An exact and a wildcard bind can both send from this endpoint.
DWORD udpOwner(const Tuple &t,std::vector<DWORD> *shared=nullptr) {
    // Reuse storage, not results. A newly bound port must never inherit a route.
    thread_local std::vector<unsigned char> table(16384);
    const ULONG af=t.local.v6?AF_INET6:AF_INET;
    DWORD r=ERROR_INSUFFICIENT_BUFFER;
    ULONG size=0;
    for(int attempt=0;attempt<3 && r==ERROR_INSUFFICIENT_BUFFER;++attempt){
        size=ULONG(table.size());
        r=GetExtendedUdpTable(table.data(),&size,FALSE,af,UDP_TABLE_OWNER_PID,0);
        if(r==ERROR_INSUFFICIENT_BUFFER){
            if(size>16*1024*1024)return 0xffffffff;
            table.resize(size);
        }
    }
    if(r!=NO_ERROR||size<sizeof(DWORD)||size>table.size())return 0xffffffff;
    DWORD count=0;
    std::memcpy(&count,table.data(),sizeof(count));
    const auto stride=t.local.v6?sizeof(MIB_UDP6ROW_OWNER_PID):sizeof(MIB_UDPROW_OWNER_PID);
    if(count>(size-sizeof(DWORD))/stride)return 0xffffffff;
    DWORD pid=0;
    auto match=[&](DWORD owner){
        if(!owner||owner==0xffffffff){pid=0xffffffff;return;}
        if(!pid)pid=owner;
        else if(pid!=owner && pid!=0xffffffff){
            if(!shared || shared->size()>=63){pid=0xffffffff;return;}
            if(std::find(shared->begin(),shared->end(),owner)==shared->end())shared->push_back(owner);
        }
    };
    if(!t.local.v6){
        const auto *tab=reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(table.data());
        for(DWORD i=0;i<tab->dwNumEntries;++i){
            const auto &x=tab->table[i];
            if(ntohs(static_cast<u_short>(x.dwLocalPort))==t.localPort &&
               (x.dwLocalAddr==0 || ip4(&x.dwLocalAddr)==t.local))match(x.dwOwningPid);
        }
    }else{
        const auto *tab=reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID*>(table.data());
        const unsigned char any[16]{};
        for(DWORD i=0;i<tab->dwNumEntries;++i){
            const auto &x=tab->table[i];
            if(ntohs(static_cast<u_short>(x.dwLocalPort))==t.localPort &&
               (std::memcmp(x.ucLocalAddr,any,16)==0 || ip6(x.ucLocalAddr)==t.local))match(x.dwOwningPid);
        }
    }
    return pid;
}
// Never connect selected traffic to an unrelated listener on the reserved port.
bool correctSocksOwner(const Selection &selection,uint16_t port=SocksPort,bool all=false) {
    ULONG size=0;
    DWORD r=GetExtendedTcpTable(nullptr,&size,FALSE,AF_INET,TCP_TABLE_OWNER_PID_LISTENER,0);
    if(r!=ERROR_INSUFFICIENT_BUFFER || size>16*1024*1024)return false;
    std::vector<unsigned char> table(size);
    for(int i=0;i<2;++i){
        r=GetExtendedTcpTable(table.data(),&size,FALSE,AF_INET,TCP_TABLE_OWNER_PID_LISTENER,0);
        if(r==NO_ERROR)break;
        if(r!=ERROR_INSUFFICIENT_BUFFER || size>16*1024*1024)return false;
        table.resize(size);
    }
    if(r!=NO_ERROR)return false;
    const auto *tab=reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(table.data());
    // Each health cycle verifies every required listener in one fresh
    // snapshot. Per-relay checks remain independent.
    QSet<uint16_t> required{port},found;
    if(all)for(auto p:selection.plan.ports)required.insert(p);
    DWORD verified=0;
    for(DWORD i=0;i<tab->dwNumEntries;++i){
        const auto &x=tab->table[i];
        auto p=ntohs(static_cast<u_short>(x.dwLocalPort));
        if(!required.contains(p))continue;
        if(x.dwLocalAddr!=0 && x.dwLocalAddr!=htonl(INADDR_LOOPBACK))continue;
        if(!x.dwOwningPid)return false;
        if(verified!=x.dwOwningPid){
            if(imagePath(x.dwOwningPid)!=selection.ownDir+"/nekobox_core.exe")return false;
            verified=x.dwOwningPid;
        }
        found.insert(p);
    }
    return found==required;
}
sockaddr_storage toSocketAddress(const Ip &a,uint16_t port,int &len){
    sockaddr_storage out{};
    if(a.v6){
       auto &v=*reinterpret_cast<sockaddr_in6*>(&out);
       v.sin6_family=AF_INET6;v.sin6_port=htons(port);
       std::memcpy(&v.sin6_addr,a.bytes.data(),16);len=sizeof(v);
    }else{
       auto &v=*reinterpret_cast<sockaddr_in*>(&out);
       v.sin_family=AF_INET;v.sin_port=htons(port);
       std::memcpy(&v.sin_addr,a.bytes.data(),4);len=sizeof(v);
    }
    return out;
}
Socket makeUdpListener(const Ip &local,uint16_t &port) {
    Socket s(socket(local.v6?AF_INET6:AF_INET,SOCK_DGRAM,IPPROTO_UDP));
    if(!s)return {};
    BOOL one=TRUE;
    if(setsockopt(s.s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&one),sizeof(one)))return {};
    if(local.v6 && setsockopt(s.s,IPPROTO_IPV6,IPV6_V6ONLY,reinterpret_cast<const char*>(&one),sizeof(one)))return {};
    int receiveBuffer=256*1024;
    setsockopt(s.s,SOL_SOCKET,SO_RCVBUF,reinterpret_cast<const char*>(&receiveBuffer),sizeof(receiveBuffer));
    int len=0;auto a=toSocketAddress(local,0,len);
    if(bind(s.s,reinterpret_cast<const sockaddr*>(&a),len))return {};
    sockaddr_storage found{};int n=sizeof(found);Ip ip;
    if(getsockname(s.s,reinterpret_cast<sockaddr*>(&found),&n) || !decodeSocket(found,ip,port) || ip!=local)return {};
    return s;
}

struct Divert {
    HMODULE module=nullptr;
    decltype(&WinDivertOpen) open=nullptr;
    decltype(&WinDivertRecv) recv=nullptr;
    decltype(&WinDivertSend) send=nullptr;
    decltype(&WinDivertShutdown) shutdown=nullptr;
    decltype(&WinDivertClose) close=nullptr;
    decltype(&WinDivertHelperParsePacket) parse=nullptr;
    decltype(&WinDivertHelperCalcChecksums) checksums=nullptr;
    ~Divert(){if(module)FreeLibrary(module);}
    bool load(const QString &dir){
        const auto dll=QDir::toNativeSeparators(dir+"/WinDivert.dll").toStdWString();
        module=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!module)return false;
#define LOAD_FIELD(field, symbol) field=reinterpret_cast<decltype(field)>(GetProcAddress(module,#symbol)); if(!field)return false
        LOAD_FIELD(open,WinDivertOpen);
        LOAD_FIELD(recv,WinDivertRecv);
        LOAD_FIELD(send,WinDivertSend);
        LOAD_FIELD(shutdown,WinDivertShutdown);
        LOAD_FIELD(close,WinDivertClose);
        LOAD_FIELD(parse,WinDivertHelperParsePacket);
        LOAD_FIELD(checksums,WinDivertHelperCalcChecksums);
#undef LOAD_FIELD
        return true;
    }
};
struct FluxBytes {std::atomic<qint64> up{0},down{0};};
struct Flow {
    uint16_t port=SocksPort;
    std::shared_ptr<FluxBytes> bytes;
    Tuple tuple;
    uint16_t translated=0;
    uint32_t seq=0;
    Clock::time_point last=Clock::now();
    bool claimed=false;
    std::atomic<bool> done{false};
};
struct UdpFlow {
    uint16_t port=SocksPort;
    std::shared_ptr<FluxBytes> bytes;
    Tuple tuple;
    DWORD pid=0;
    uint16_t listenPort=0,translated=0;
    Socket listener;
    std::thread thread;
    std::atomic<bool> cancel{false},done{false};
    std::atomic<ULONGLONG> doneAt{0};
};
struct RelayTask {std::shared_ptr<Flow> flow; std::thread thread;};
struct Listener {Socket sock; uint16_t port=0; std::thread thread;};
Listener makeListener(bool v6) {
    Listener listener;
    Socket s(socket(v6?AF_INET6:AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(!s)return listener;
    BOOL one=TRUE;
    if(setsockopt(s.s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&one),sizeof(one)))return listener;
    if(v6 && setsockopt(s.s,IPPROTO_IPV6,IPV6_V6ONLY,reinterpret_cast<const char*>(&one),sizeof(one)))return listener;
    if(v6){
        sockaddr_in6 a{}; a.sin6_family=AF_INET6;a.sin6_addr=in6addr_any;
        if(bind(s.s,reinterpret_cast<sockaddr*>(&a),sizeof(a)))return listener;
    }else{
        sockaddr_in a{}; a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_ANY);
        if(bind(s.s,reinterpret_cast<sockaddr*>(&a),sizeof(a)))return listener;
    }
    if(listen(s.s,SOMAXCONN))return listener;
    sockaddr_storage a{};int n=sizeof(a);Ip unused;uint16_t port;
    if(getsockname(s.s,reinterpret_cast<sockaddr*>(&a),&n) || !decodeSocket(a,unused,port))return listener;
    listener.port=port;listener.sock=std::move(s);
    return listener;
}
class Engine {
    public:
    std::mutex bytesMutex;
    QMap<QString,std::shared_ptr<FluxBytes>> totals;
    std::shared_ptr<FluxBytes> counter(const QString& path){
        std::lock_guard lock(bytesMutex);
        auto it=totals.constFind(path);if(it!=totals.cend())return it.value();
        return totals[path]=std::make_shared<FluxBytes>();
    }
    QJsonObject snapshot(){
        decltype(totals) copy;
        {std::lock_guard lock(bytesMutex);copy=totals;}
        QJsonObject result;
        for(auto it=copy.cbegin();it!=copy.cend();++it)
            result[it.key()]=QJsonArray{it.value()->down.load(),it.value()->up.load()};
        return result;
    }
    Selection selection;
    Divert api;
    Listener v4,v6;
    HANDLE handle=INVALID_HANDLE_VALUE;
    std::atomic<bool> stopping{false},broken{false},guarded{false};
    std::atomic<DWORD> error{0};
    // Only the packet thread produces samples. The worker monitor takes
    // interval maxima without making the packet path wait for the UI.
    std::atomic<quint64> packets{0},sendErrors{0},dropped{0},agePeak{0},workPeak{0};
    static void peak(std::atomic<quint64>& target,quint64 value){
        auto old=target.load(std::memory_order_relaxed);
        while(old<value && !target.compare_exchange_weak(old,value,std::memory_order_relaxed)){}
    }
    void publishMetrics(const QString &dir,const QString &token){
        LARGE_INTEGER hz{};QueryPerformanceFrequency(&hz);
        auto us=[&](auto &value){return double(value.exchange(0))*1000000.0/hz.QuadPart;};
        writeJson(dir+"/FluxyPerf.json",{{"token",token},{"time",qint64(GetTickCount64())},
            {"packets",qint64(packets.load())},{"errors",qint64(sendErrors.load())},
            {"drops",qint64(dropped.load())},{"age",us(agePeak)},{"work",us(workPeak)}});
    }
    std::thread network;
    std::mutex mapMutex,relayMutex;
    std::unordered_map<Tuple,std::shared_ptr<Flow>,TupleHash> flows;
    std::unordered_map<uint16_t,std::shared_ptr<Flow>> translated;
    std::vector<RelayTask> relays;
    std::unordered_map<Tuple,std::shared_ptr<UdpFlow>,TupleHash> udpFlows,udpReverse;
    std::unordered_multimap<uint16_t,Ip> listeners;
    uint16_t nextUdpPort=20000;
    uint16_t nextPort=20000;
    Clock::time_point lastCleanup=Clock::now();

    ~Engine(){stop();}
    bool start(const QString &dir,QString &reason) {
        // Prepare listeners before packet interception.
        v4=makeListener(false);
        v6=makeListener(true);
        if(!v6.sock&&!selection.plan.ports.isEmpty()){reason=QStringLiteral("Для отдельных серверов нужен перехват IPv6.");return false;}
        if(!v4.sock){reason=QStringLiteral("Could not start the IPv4 reflection listener.");return false;}
        if(!api.load(dir)){reason=QStringLiteral("WinDivert.dll could not be loaded (%1).").arg(GetLastError());return false;}
        // Inbound packets to our own private reflection sockets must never be
        // accepted from the real network; injected packets skip this handle.
        QString ports=QStringLiteral("tcp.DstPort == %1").arg(v4.port);
        if(v6.sock)ports+=QStringLiteral(" or tcp.DstPort == %1").arg(v6.port);
        QString filter=(v6.sock?QString():QStringLiteral("ip and "))+
            QStringLiteral("!loopback and !impostor and ((outbound and (tcp or udp)) or (inbound and (udp or (tcp and (%1)))))").arg(ports);
        // Excluding loopback prevents recapture of the NekoBox SOCKS5 client connection.
        handle=api.open(filter.toLatin1().constData(),WINDIVERT_LAYER_NETWORK,0,0);
        if(handle==INVALID_HANDLE_VALUE){
            reason=QStringLiteral("The native WinDivert driver could not start (%1).").arg(GetLastError());
            return false;
        }
        try {
            v4.thread=std::thread([this]{acceptLoop(v4);});
            if(v6.sock)v6.thread=std::thread([this]{acceptLoop(v6);});
            network=std::thread([this]{packetLoop();});
        }catch(...){reason=QStringLiteral("Could not start native proxy threads.");stop();return false;}
        return true;
    }
    void stop(){
        if(stopping.exchange(true))return;
        // Stop accepting new connections, but keep reflecting already mapped
        // packets while all relays finish. Never emit synthetic peer ports onto
        // the physical network during orderly shutdown.
        if(v4.thread.joinable())v4.thread.join();
        if(v6.thread.joinable())v6.thread.join();
        std::vector<RelayTask> tasks;
        {std::lock_guard lk(relayMutex);tasks.swap(relays);}
        for(auto &t:tasks)if(t.thread.joinable())t.thread.join();
        std::vector<std::shared_ptr<UdpFlow>> udpTasks;
        {std::lock_guard lk(mapMutex);for(auto &entry:udpReverse)udpTasks.push_back(entry.second);}
        for(auto &f:udpTasks)if(f->thread.joinable())f->thread.join();
        v4.sock.reset();v6.sock.reset();
        if(handle!=INVALID_HANDLE_VALUE)api.shutdown(handle,WINDIVERT_SHUTDOWN_RECV);
        if(network.joinable())network.join();
        if(handle!=INVALID_HANDLE_VALUE){api.close(handle);handle=INVALID_HANDLE_VALUE;}
        udpFlows.clear();udpReverse.clear();listeners.clear();
    }
    void cleanup(){
        auto now=Clock::now();
        if(now-lastCleanup<2s)return;
        lastCleanup=now;
        // Last references can close sockets. Release them outside the packet lock.
        std::vector<std::shared_ptr<UdpFlow>> finished;
        finished.reserve(2*MaxUdpFlows);
        std::vector<std::thread> retired;
        retired.reserve(2*MaxUdpFlows+MaxFlows);
        {
            std::lock_guard lk(mapMutex);
            for(auto i=flows.begin();i!=flows.end();){
                auto &f=i->second;
                if((f->done || !f->claimed) && now-f->last>90s){
                    translated.erase(f->translated);i=flows.erase(i);
                }else ++i;
            }
        }
        if(!stopping){
            std::lock_guard lk(mapMutex);
            if(stopping)return;
            for(auto i=udpFlows.begin();i!=udpFlows.end();){
                auto &f=i->second;
                if(f->done){
                    // Keep the reverse mapping and socket reserved during drain.
                    i=udpFlows.erase(i);
                }else ++i;
            }
            for(auto i=udpReverse.begin();i!=udpReverse.end();){
                const auto &f=i->second;
                if(f->done && f->thread.joinable())retired.push_back(std::move(f->thread));
                if(f->done && GetTickCount64()-f->doneAt.load()>3000){
                    auto range=listeners.equal_range(f->listenPort);
                    for(auto it=range.first;it!=range.second;++it)
                        if(it->second==f->tuple.local){listeners.erase(it);break;}
                    finished.push_back(f);
                    i=udpReverse.erase(i);
                }
                else ++i;
            }
        }
        {std::lock_guard lk(relayMutex);
        for(auto i=relays.begin();i!=relays.end();){
            if(i->flow->done){if(i->thread.joinable())retired.push_back(std::move(i->thread));i=relays.erase(i);}
            else ++i;
        }}
        for(auto &thread:retired)thread.join();
    }
    std::shared_ptr<Flow> findOrCreate(const Tuple &t,bool syn,uint32_t seq,bool &drop){
        {
            std::lock_guard lk(mapMutex);
            auto it=flows.find(t);
            if(it!=flows.end()){
                auto f=it->second;
                if(syn && f->seq!=seq){
                    if(f->done){translated.erase(f->translated);flows.erase(it);}
                    else {drop=true;return {};}
                }else {f->last=Clock::now();return f;}
            }
        }
        if(!syn || stopping || isNonGlobalRoute(t.local)||isNonGlobalRoute(t.remote))return {};
        DWORD pid=tcpOwner(t);
        bool known=true;
        uint16_t port=0;const auto program=selection.selectedPath(pid,port,&known);
        // An unresolved SYN can be retransmitted. Never persist an uncertain direct route.
        if(!pid||!known){drop=true;return {};}
        if(program.isEmpty())return {};
        std::lock_guard lk(mapMutex);
        if(guarded || stopping || flows.size()>=MaxFlows){drop=true;return {};}
        uint16_t p=0;
        for(unsigned i=0;i<40000;++i){
            uint16_t c=nextPort++;
            if(nextPort>=60000)nextPort=20000;
            if(c!=v4.port && c!=v6.port && !translated.count(c)){p=c;break;}
        }
        if(!p){drop=true;return {};}
        auto f=std::make_shared<Flow>();
        f->port=port;
        f->bytes=counter(program);
        f->tuple=t;f->translated=p;f->seq=seq;
        flows.emplace(t,f);translated.emplace(p,f);
        return f;
    }
    void acceptLoop(Listener &l){
        while(!stopping){
            fd_set rd;FD_ZERO(&rd);FD_SET(l.sock.s,&rd);timeval tv{0,200000};
            int ready=select(0,&rd,nullptr,nullptr,&tv);
            if(ready<=0)continue;
            sockaddr_storage peer{},local{};int n=sizeof(peer),m=sizeof(local);
            Socket cl(accept(l.sock.s,reinterpret_cast<sockaddr*>(&peer),&n));
            if(!cl || getsockname(cl.s,reinterpret_cast<sockaddr*>(&local),&m))continue;
            Ip peerIp,localIp;uint16_t pp,lp;
            if(!decodeSocket(peer,peerIp,pp)||!decodeSocket(local,localIp,lp))continue;
            std::shared_ptr<Flow> f;
            {
                std::lock_guard lk(mapMutex);
                auto it=translated.find(pp);
                if(it==translated.end())continue;
                auto candidate=it->second;
                if(candidate->claimed || candidate->done ||
                    !(candidate->tuple.remote==peerIp) || !(candidate->tuple.local==localIp) ||
                    lp!=l.port)continue;
                candidate->claimed=true;candidate->last=Clock::now();f=candidate;
            }
            try{
                std::lock_guard lk(relayMutex);
                relays.emplace_back();
                auto &task=relays.back();
                task.flow=f;
                try{task.thread=std::thread([this,f,client=std::move(cl)]()mutable{
                    try{relay(std::move(client),f);}catch(...){}
                    f->done=true;
                });}catch(...){relays.pop_back();f->done=true;}
            }catch(...){f->done=true;}
        }
    }
    void relay(Socket client,const std::shared_ptr<Flow> &f){
        if(!configureSocket(client.s))return;
        if(!correctSocksOwner(selection,f->port))return;
        Socket remote=connectLocal(f->port);
        if(!remote || !socksConnect(remote.s,f->tuple))return;
        // Relay only between redirected connection and local NekoBox SOCKS listener.
        std::array<char,32768> buf;
        bool a=true,b=true;
        while(!guarded && !stopping && (a||b)){
            fd_set rd;FD_ZERO(&rd);
            if(a) FD_SET(client.s,&rd);
            if(b) FD_SET(remote.s,&rd);
            timeval tv{0,250000};
            int n=select(0,&rd,nullptr,nullptr,&tv);
            if(n<0)return;
            if(!n)continue;
            if(a && FD_ISSET(client.s,&rd)){
                int r=recv(client.s,buf.data(),static_cast<int>(buf.size()),0);
                if(r<0)return;
                if(r==0){a=false;::shutdown(remote.s,SD_SEND);}
                else if(!sendAll(remote.s,buf.data(),r))return;
                else f->bytes->up+=r;
            }
            if(b && FD_ISSET(remote.s,&rd)){
                int r=recv(remote.s,buf.data(),static_cast<int>(buf.size()),0);
                if(r<0)return;
                if(r==0){b=false;::shutdown(client.s,SD_SEND);}
                else if(!sendAll(client.s,buf.data(),r))return;
                else f->bytes->down+=r;
            }
        }
    }
    Clock::time_point retryOwnerAfter{};
    std::shared_ptr<UdpFlow> findOrCreateUdp(const Tuple &t,bool &drop){
        std::shared_ptr<UdpFlow> existing;
        {
            std::lock_guard lk(mapMutex);
            auto it=udpFlows.find(t);
            if(it!=udpFlows.end())existing=it->second;
        }
        if(stopping){
            if(existing)return existing;
            return {};
        }
        if(isNonGlobalRoute(t.local)||isNonGlobalRoute(t.remote))return {};
        // An existing mapping is revalidated against port ownership before *every*
        // original datagram. This avoids misrouting a newly bound local port.
        std::vector<DWORD> shared;
        DWORD pid=udpOwner(t,&shared);
        if(!pid){
            // Short-lived binds can be missing from the first snapshot. One
            // fresh read only, no waiting, no reuse of an old port decision.
            auto now=Clock::now();
            if(now>=retryOwnerAfter){
                retryOwnerAfter=now+1ms;
                shared.clear();
                pid=udpOwner(t,&shared);
            }
        }
        if(!pid||pid==0xffffffff){drop=true;return {};}
        bool known=true;
        uint16_t port=0;const auto program=selection.selectedPath(pid,port,&known);
        bool selected=!program.isEmpty();
        if(!known){drop=true;return {};}
        if(!shared.empty()){
            // A packet has no PID. Only unanimous, verified direct decisions
            // are safe to merge. Never guess a proxy association or its owner.
            if(selected || (existing&&!existing->done)){drop=true;return {};}
            for(DWORD candidate:shared){
                if(!selection.selectedPath(candidate,port,&known).isEmpty()||!known){
                    drop=true;return {};
                }
            }
            return {};
        }
        if(guarded&&selected){drop=true;return {};}
        if(existing && !existing->done && pid==existing->pid && selected&&port==existing->port){
            if(existing->cancel){drop=true;return {};}
            return existing;
        }
        if(existing&&!existing->done&&!selected&&pid==existing->pid){drop=true;return {};}
        if(existing){
            existing->cancel=true;
            if(!existing->done){
                // Stop the old association before admitting the same local tuple.
                drop=selected;
                return {};
            }
            // The reverse entry retains the thread for the maintenance pass.
            std::lock_guard lk(mapMutex);
            if(stopping)return existing;
            // Reverse entry remains independently reserved for queued replies.
            udpFlows.erase(t);
        }
        if(!selected)return {};
        std::lock_guard lk(mapMutex);
        if(stopping || udpFlows.size()>=MaxUdpFlows || udpReverse.size()>=2*MaxUdpFlows){drop=true;return {};}
        auto f=std::make_shared<UdpFlow>();
        f->port=port;
        f->tuple=t;f->pid=pid;
        f->bytes=counter(program);
        f->listener=makeUdpListener(t.local,f->listenPort);
        if(!f->listener){drop=true;return {};}
        // Reverse key includes IPs and the independently bound listener port.
        // Generate a unique synthetic peer port for each exact UDP tuple.
        for(unsigned i=0;i<40000;++i){
            uint16_t p=nextUdpPort++;
            if(nextUdpPort>=60000)nextUdpPort=20000;
            Tuple rev{t.local,t.remote,f->listenPort,p};
            if(p!=f->listenPort && !udpReverse.count(rev)){f->translated=p;break;}
        }
        if(!f->translated){drop=true;return {};}
        Tuple reverse{t.local,t.remote,f->listenPort,f->translated};
        udpFlows.emplace(t,f);udpReverse.emplace(reverse,f);
        try{
            listeners.emplace(f->listenPort,t.local);
            f->thread=std::thread([this,f]{
                try{udpRelay(f);}catch(...){}
                // Keep the bound port alive until the packet filter releases any
                // final outbound replies from this mapping.
                f->doneAt=GetTickCount64();f->done=true;
            });
        }catch(...){
            auto range=listeners.equal_range(f->listenPort);
            for(auto it=range.first;it!=range.second;++it)if(it->second==t.local){listeners.erase(it);break;}
            udpReverse.erase(reverse);udpFlows.erase(t);drop=true;return {};}
        return f;
    }
    void udpRelay(const std::shared_ptr<UdpFlow> &f){
        nativeapp::UdpRelay relay;
        const auto &t=f->tuple;
        if(!correctSocksOwner(selection,f->port)||!relay.open(f->port,t.remote.v6,t.remote.bytes,t.remotePort))return;
        auto activity=Clock::now();
        std::array<char,65536> buf{};
        int plen=0;auto peer=toSocketAddress(t.remote,f->translated,plen);
        while(!guarded && !stopping && !f->cancel && Clock::now()-activity<60s){
            // Drain the local datagrams without delaying upstream replies.
            for(unsigned i=0;i<32;++i){
                fd_set rd;FD_ZERO(&rd);FD_SET(f->listener.s,&rd);timeval tv{0,0};
                int ready=select(0,&rd,nullptr,nullptr,&tv);
                if(ready<0)return;
                if(!ready)break;
                sockaddr_storage from{};int flen=sizeof(from);
                int n=recvfrom(f->listener.s,buf.data(),static_cast<int>(buf.size()),0,
                    reinterpret_cast<sockaddr*>(&from),&flen);
                if(n<0)return;
                Ip ip;uint16_t port;
                if(!decodeSocket(from,ip,port) || ip!=t.remote || port!=f->translated)continue;
                if(!relay.send(buf.data(),static_cast<size_t>(n)))return;
                f->bytes->up+=n;
                activity=Clock::now();
            }
            int n=relay.receive(buf.data(),buf.size(),10);
            if(n==-2)return;
            if(n>=0){
                int written=sendto(f->listener.s,buf.data(),n,0,
                    reinterpret_cast<const sockaddr*>(&peer),plen);
                if(written!=n)return;
                f->bytes->down+=n;
                activity=Clock::now();
            }
        }
    }
    bool reflectUdp(WINDIVERT_UDPHDR *udp,const Tuple &t,bool &drop) {
        {
            std::lock_guard lk(mapMutex);
            auto m=udpReverse.find(t);
            if(m!=udpReverse.end()){
                const auto &f=m->second;
                udp->SrcPort=htons(f->tuple.remotePort);
                udp->DstPort=htons(f->tuple.localPort);
                return true;
            }
        }
        auto f=findOrCreateUdp(t,drop);
        if(!f)return false;
        udp->SrcPort=htons(f->translated);
        udp->DstPort=htons(f->listenPort);
        return true;
    }

    bool dropExternal(unsigned char *packet,UINT n){
        PWINDIVERT_IPHDR ip=nullptr; PWINDIVERT_IPV6HDR ip6h=nullptr;
        PWINDIVERT_TCPHDR tcp=nullptr; PWINDIVERT_UDPHDR udp=nullptr;
        if(!api.parse(packet,n,&ip,&ip6h,nullptr,nullptr,nullptr,&tcp,&udp,nullptr,nullptr,nullptr,nullptr) ||
           (!ip&&!ip6h))return false;
        Ip local=ip?ip4(&ip->DstAddr):ip6(ip6h->DstAddr);
        if(tcp && ntohs(tcp->DstPort)==(local.v6?v6.port:v4.port))return true;
        if(udp){
            const uint16_t port=ntohs(udp->DstPort);
            std::lock_guard lk(mapMutex);
            auto range=listeners.equal_range(port);
            for(auto i=range.first;i!=range.second;++i)if(i->second==local)return true;
        }
        return false;
    }
    bool reflect(unsigned char *packet,UINT n,WINDIVERT_ADDRESS &addr,bool &drop){
        PWINDIVERT_IPHDR ip=nullptr;
        PWINDIVERT_IPV6HDR ip6h=nullptr;
        PWINDIVERT_TCPHDR tcp=nullptr;
        PWINDIVERT_UDPHDR udp=nullptr;
        if(!api.parse(packet,n,&ip,&ip6h,nullptr,nullptr,nullptr,&tcp,&udp,nullptr,nullptr,nullptr,nullptr) ||
           (!tcp && !udp) || (!ip && !ip6h))return false;
        Tuple t;
        if(ip){t.local=ip4(&ip->SrcAddr);t.remote=ip4(&ip->DstAddr);}
        else {t.local=ip6(ip6h->SrcAddr);t.remote=ip6(ip6h->DstAddr);}
        t.localPort=ntohs(tcp?tcp->SrcPort:udp->SrcPort);
        t.remotePort=ntohs(tcp?tcp->DstPort:udp->DstPort);
        if(udp){
            if(!reflectUdp(udp,t,drop))return false;
        }else{
        const uint16_t listenPort=t.local.v6?v6.port:v4.port;
        if(!listenPort)return false;
        if(t.localPort==listenPort){
            std::lock_guard lk(mapMutex);
            auto m=translated.find(t.remotePort);
            if(m==translated.end())return false;
            const auto &f=m->second;
            if(!(f->tuple.local==t.local)||!(f->tuple.remote==t.remote))return false;
            // Listener -> original client. Restore the original server and client ports.
            tcp->SrcPort=htons(f->tuple.remotePort);
            tcp->DstPort=htons(f->tuple.localPort);
            f->last=Clock::now();
        }else{
            auto f=findOrCreate(t,tcp->Syn&&!tcp->Ack,tcp->SeqNum,drop);
            if(!f)return false;
            // Original client -> listener. Unique translated port identifies full tuple.
            tcp->SrcPort=htons(f->translated);tcp->DstPort=htons(listenPort);
        }
        }
        if(ip)std::swap(ip->SrcAddr,ip->DstAddr);
        else for(unsigned i=0;i<4;++i)std::swap(ip6h->SrcAddr[i],ip6h->DstAddr[i]);
        addr.Outbound=FALSE;
        api.checksums(packet,n,&addr,0);
        return true;
    }
    void packetLoop(){
        std::vector<unsigned char> packet(0xffff+128);
        while(true){
            UINT n=0;WINDIVERT_ADDRESS addr{};
            if(!api.recv(handle,packet.data(),static_cast<UINT>(packet.size()),&n,&addr)){
                if(!stopping){error=GetLastError();broken=true;}
                return;
            }
            LARGE_INTEGER begin{};QueryPerformanceCounter(&begin);
            if(addr.Timestamp>0 && addr.Timestamp<=begin.QuadPart)peak(agePeak,begin.QuadPart-addr.Timestamp);
            packets.fetch_add(1,std::memory_order_relaxed);
            bool drop=false;
            try{if(addr.Outbound)reflect(packet.data(),n,addr,drop);else drop=dropExternal(packet.data(),n);}
            catch(...){
                // Unexpected internal exceptions are surfaced; avoid continuing in
                // uncertain packet state and release the filter on worker shutdown.
                error=ERROR_INTERNAL_ERROR;broken=true;return;
            }
            const bool failed=!drop && !api.send(handle,packet.data(),n,nullptr,&addr);
            const DWORD e=failed?GetLastError():0;
            LARGE_INTEGER end{};QueryPerformanceCounter(&end);
            peak(workPeak,end.QuadPart-begin.QuadPart);
            if(drop)dropped.fetch_add(1,std::memory_order_relaxed);
            if(failed){
                sendErrors.fetch_add(1,std::memory_order_relaxed);
                // Transient route removal can cause individual injection failures.
                // Keep processing subsequent packets; no retry with altered direction.
                if(stopping)continue;
                if(e==ERROR_INVALID_HANDLE || e==ERROR_OPERATION_ABORTED){
                    error=e;broken=true;return;
                }
            }
        }
    }
};
struct SocksHealth {
    int misses=0;
    bool keepRunning(bool responded){
        misses=responded?0:misses+1;
        return misses<3;
    }
};

int selfTest(const QString &dir){
    int checks=0,passed=0;
    auto check=[&](bool v){++checks;if(v)++passed;};
    check(!LaunchOptions::useAppData({"Fluxy.exe"},true));
    check(!LaunchOptions::useAppData({"Fluxy.exe","-portable"},true));
    check(LaunchOptions::useAppData({"Fluxy.exe","-appdata"},true));
    Selection s;
    s.ownExe="c:/apps/nekobox/nekobox.exe";s.ownDir="c:/apps/nekobox";s.windowsDir="c:/windows";
    s.exe={"c:/apps/telegram/telegram.exe"};s.dirs={"c:/games/app"};
    check(s.pathIsSelected("c:/apps/telegram/telegram.exe"));
    check(!s.pathIsSelected("c:/apps/telegram/another.exe"));
    check(s.pathIsSelected("c:/games/app/bin/client.exe"));
    check(!s.pathIsSelected("c:/games/application/bin/client.exe"));
    check(!s.pathIsSelected("c:/apps/nekobox/nekobox_core.exe"));
    check(!s.pathIsSelected("c:/windows/system32/svchost.exe"));
    Tuple t;const unsigned char a[]={1,2,3,4};t.remote=ip4(a);t.remotePort=443;
    const std::vector<unsigned char> expected{5,1,0,1,1,2,3,4,1,187};
    check(socksConnectRequest(t)==expected);
    const unsigned char b[16]={0x20,1,0x0d,0xb8,0,0,0,0,0,0,0,0,0,0,0,1};
    t.remote=ip6(b);t.remotePort=53;
    auto req=socksConnectRequest(t);
    check(req.size()==22 && req[3]==4 && req[20]==0 && req[21]==53);
    const unsigned char lo[]={127,0,0,1};
    check(isNonGlobalRoute(ip4(lo)));check(!isNonGlobalRoute(ip4(a)));
    Tuple t2=t;t2.remotePort=54;check(!(t==t2));
    check(TupleHash{}(t)==TupleHash{}(t));
    SocksHealth health;
    check(health.keepRunning(false));
    check(health.keepRunning(false));
    check(health.keepRunning(true) && health.misses==0);
    check(health.keepRunning(false) && health.keepRunning(false));
    check(!health.keepRunning(false));
    Engine meter;
    meter.counter("A")->down+=123;meter.counter("B")->up+=8;meter.counter("A")->down+=4;
    check(meter.snapshot()["A"].toArray()[0].toInteger()==127);
    check(meter.snapshot()["B"].toArray()[1].toInteger()==8);
    check(meter.snapshot()["A"].toArray()[1].toInteger()==0);
    FluxRoutes::Plan routes;routes.ids={{"c:/a.exe",8},{"c:/b.exe",9},{"c:/c.exe",8},{"c:/d.exe",-1}};routes.index();
    FluxRoutes::Plan parsed;check(parsed.load(routes.data()));
    check(parsed.port("C:/A.exe")==parsed.port("c:/c.exe")&&parsed.port("c:/d.exe")==20868);
    check(parsed.port("c:/a.exe")!=parsed.port("c:/b.exe"));
    check(parsed.inbound(8)["listen_port"].toInt()==parsed.port("c:/a.exe")&&parsed.rule(8,"test")["inbound"].toArray().at(0)==parsed.inbound(8)["tag"]);
    check(!parsed.load("{}"));check(s.match("c:/games/app/bin/client.exe")=="c:/games/app");
    SwitchGate gate;
    std::atomic<bool> guarded=false;
    const QByteArray first(32,'a'),second(32,'b');
    QByteArray command="wrong|"+first+"|pause";
    QString ack;
    auto poll=[&](bool ready,bool replace=false,bool writable=true){
        gate.poll("test",guarded,[&]{return command;},[&]{
            if(replace)command="test|"+second+"|pause";
            return ready;
        },[&](QString state,QString){if(writable)ack=state;return writable;});
    };
    poll(true);check(!guarded && ack.isEmpty());
    command="test|"+first+"|pause";poll(true);check(guarded && ack=="paused");
    command="test|"+second+"|resume";poll(true);check(guarded);
    command="test|"+first+"|resume";poll(false);check(guarded);
    poll(true,true);check(guarded);
    poll(true);check(guarded && gate.paused==second);
    command="test|"+second+"|resume";poll(true,false,false);check(guarded);
    poll(true);check(!guarded && ack=="active");
    command="test|"+second+"|pause";poll(true);check(!guarded);
    guarded=true;command="test|"+first+"|pause";poll(true);check(gate.paused.isEmpty());
    bool ok=checks==passed;
    writeJson(dir+"/AppProxySelfTest.json",{{"status",ok?"pass":"fail"},{"passed",passed},{"checks",checks},
      {"detail","Offline selection, serialization, tuple, SOCKS health and per-program counter tests; driver not loaded."}});
    return ok?0:1;
}
} // namespace

int nativeAppProxyWorkerMain(int argc,char **argv){
    QCoreApplication app(argc,argv);
    QStringList args=app.arguments();
    QString dir=QCoreApplication::applicationDirPath();
    if(args.size()==2 && args[1]=="--app-proxy-selftest")return selfTest(dir);
    if(args.size()!=5 || args[1]!="--app-proxy-worker")return 2;
    bool ok=false;DWORD parent=args[2].toULong(&ok);
    QString token=args[3];
    if(!ok||parent<=4||parent==GetCurrentProcessId()||QUuid(token).isNull())return 2;
    Status status{dir,token};
    HANDLE parentHandle=OpenProcess(SYNCHRONIZE,FALSE,parent);
    if(!parentHandle){status.write("error","Parent process is no longer available.");return 1;}
    if(imagePath(parent)!=cleanCanonical(QCoreApplication::applicationFilePath())){
        CloseHandle(parentHandle);status.write("error","Parent process does not belong to this Fluxy installation.");return 1;
    }
    // One interception session per installation. This has no effect on other VPNs.
    QString mx="Local\\NekoBox-native-app-proxy-"+QString::fromLatin1(
         QCryptographicHash::hash(dir.toCaseFolded().toUtf8(),QCryptographicHash::Sha256).toHex());
    HANDLE lock=CreateMutexW(nullptr,FALSE,mx.toStdWString().c_str());
    DWORD lockError=GetLastError();
    if(!lock||lockError==ERROR_ALREADY_EXISTS){
        if(lock)CloseHandle(lock);
        CloseHandle(parentHandle);status.write("error","Another app proxy session is still running.");return 1;
    }
    WSADATA wd{};
    if(WSAStartup(MAKEWORD(2,2),&wd)){
        CloseHandle(lock);CloseHandle(parentHandle);status.write("error","Winsock initialization failed.");return 1;
    }
    int result=0;
    {
        Engine engine;engine.selection.parent=parent;QString reason;
        QFile routes(dir+"/FluxySession.json");
        auto validate=[&]{
            if(!routes.open(QIODevice::ReadOnly)||routes.size()>1024*1024)return false;
            auto bytes=routes.readAll();routes.close();
            if(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()!=args[4].toLatin1()||!engine.selection.plan.load(bytes))return false;
            auto paths=engine.selection.exe+engine.selection.dirs;paths.sort();
            return paths==engine.selection.plan.ids.keys();
        };
        if(!engine.selection.load(dir+"/AppProxySelection.json",reason)||!validate()){
            if(reason.isEmpty())reason="Fluxy: список программ или маршруты изменились.";
            status.write("error",reason);result=1;
        }else{
            bool ownerReady=correctSocksOwner(engine.selection);
            for(auto port:engine.selection.plan.ports){
                if(!correctSocksOwner(engine.selection,port)){ownerReady=false;break;}
                auto socket=connectLocal(port);if(!socket||!socksGreeting(socket.s)){ownerReady=false;break;}
            }
            Socket probe=ownerReady?connectLocal(SocksPort):Socket();
            bool socksReady=probe && socksGreeting(probe.s);
            probe.reset();
            if(!socksReady){status.write("error","Fluxy SOCKS5 on 127.0.0.1:20868 is unavailable.");result=1;}
            else if(status.stopRequested() || WaitForSingleObject(parentHandle,0)!=WAIT_TIMEOUT){
                status.write("stopped","Activation cancelled.");
            }else if(!engine.start(dir,reason)){
                engine.stop();status.write("error",reason);result=1;
            }else{
                const QString detail=engine.v6.sock?
                    "Native TCP/UDP proxy (IPv4/IPv6). Reconnect existing TCP sessions. Unresolved UDP is blocked.":
                    "Native TCP/UDP proxy (IPv4). IPv6 remains direct. Unresolved IPv4 UDP is blocked.";
                if(!status.write("active",detail)){
                    engine.stop();result=1;
                }else{
                    auto nextProbe=Clock::now()+2s;
                    QJsonObject published;
                    auto publish=[&]{
                        auto counts=engine.snapshot();
                        if(counts!=published && writeJson(dir+"/FluxyTraffic.json",{{"token",token},{"bytes",counts}}))published=counts;
                    };
                    QString failure;
                    SocksHealth health;
                    const bool strict=!engine.selection.plan.ports.isEmpty();
                    auto hold=[&]{
                        engine.guarded=true;status.write("guarded","Fluxy: соединения приложений приостановлены.");
                    };
                    SwitchGate gate;
                    auto readyPort=[&](uint16_t port){
                        if(!correctSocksOwner(engine.selection,port))return false;
                        auto socket=connectLocal(port);
                        return socket && socksGreeting(socket.s);
                    };
                    while(!status.stopRequested() && WaitForSingleObject(parentHandle,250)==WAIT_TIMEOUT && !engine.broken){
                    engine.cleanup();
                        gate.poll(token,engine.guarded,[&]() -> QByteArray {
                            QFile request(dir+"/FluxySwitch.signal");
                            return request.open(QIODevice::ReadOnly)?request.read(160):QByteArray{};
                        },[&]{
                            if(!readyPort(SocksPort))return false;
                            for(auto port:engine.selection.plan.ports)if(!readyPort(port))return false;
                            return !status.stopRequested();
                        },[&](const QString &phase,const QString &nonce){
                            if(phase=="active"){health.misses=0;nextProbe=Clock::now()+2s;}
                            return status.write(phase,nonce);
                        });
                        if(engine.guarded)continue;
                        if(strict){
                            QFile signal(dir+"/FluxyHold.signal");
                            if(signal.open(QIODevice::ReadOnly)&&signal.read(64)==token.toUtf8()){hold();continue;}
                        }
                        if(Clock::now()>=nextProbe){
                            publish();
                            engine.publishMetrics(dir,token);
                            if(!correctSocksOwner(engine.selection,SocksPort,strict)){
                                if(strict){hold();continue;}
                                failure=QStringLiteral("Не подтверждён владелец порта SOCKS5. Перехват остановлен.");break;
                            }
                            Socket live=connectLocal(SocksPort);
                            if(!health.keepRunning(live && socksGreeting(live.s))){
                                if(strict){hold();continue;}
                                failure=QStringLiteral("SOCKS5 не ответил на три проверки подряд. Перехват остановлен.");break;
                            }
                            nextProbe=Clock::now()+(health.misses ? 500ms : 2000ms);
                        }
                    }
                    // Release packet interception before acknowledging stop.
                    engine.stop();
                    publish();
                    if(!failure.isEmpty() && !status.stopRequested()){status.write("error",failure);result=1;}
                    else if(engine.broken){status.write("error",QStringLiteral("Native packet interception stopped (%1).").arg(engine.error.load()));result=1;}
                    else status.write("stopped","Native packet interception stopped.");
                }
            }
        }
    }
    WSACleanup();CloseHandle(lock);CloseHandle(parentHandle);
    return result;
}
#else
int nativeAppProxyWorkerMain(int,char**){return 2;}
#endif

// The packet thread owns packet buffers, route decisions and injection.
// This helper reads only socket metadata in batches. No application paths,
// packet bytes or handles to the network driver cross this boundary.
struct PendingKey {
    Tuple tuple;
    bool udp;
    bool operator==(const PendingKey &o)const{return udp==o.udp && tuple==o.tuple;}
};
struct PendingHash {
    size_t operator()(const PendingKey &k)const{return TupleHash{}(k.tuple) ^ size_t(k.udp);}
};
struct OwnerRequest {
    PendingKey key;
    quint64 serial;
    LONGLONG captured;
    DWORD hint=0;
};
struct OwnerResult {
    OwnerRequest request;
    DWORD pid=0;
    bool conflict=false,unavailable=false;
    LONGLONG socketTime=0;
};
struct OwnerTable {
    std::vector<unsigned char> data;
    bool read(bool udp,bool v6){
        if(data.empty())data.resize(32768);
        ULONG af=v6?AF_INET6:AF_INET;
        for(int i=0;i<3;i++){
            ULONG n=ULONG(data.size());
            DWORD code=udp?GetExtendedUdpTable(data.data(),&n,FALSE,af,UDP_TABLE_OWNER_MODULE,0)
                          :GetExtendedTcpTable(data.data(),&n,FALSE,af,TCP_TABLE_OWNER_MODULE_ALL,0);
            if(code==NO_ERROR && n<=data.size()){data.resize(n);return true;}
            if(code!=ERROR_INSUFFICIENT_BUFFER||n>8*1024*1024)return false;
            data.resize(n);
        }
        return false;
    }
    template<class Table,bool Udp,bool V6>
    void match(OwnerResult &answer)const{
        constexpr auto offset=offsetof(Table,table);
        auto tab=reinterpret_cast<const Table*>(data.data());
        if(data.size()<offset || tab->dwNumEntries>(data.size()-offset)/sizeof(tab->table[0])){
            answer.unavailable=true;return;
        }
        const auto &req=answer.request;
        const auto &t=req.key.tuple;
        for(DWORD i=0;i<tab->dwNumEntries;i++){
            const auto &r=tab->table[i];
            if(ntohs(u_short(r.dwLocalPort))!=t.localPort)continue;
            Ip local;
            if constexpr(V6)local=ip6(r.ucLocalAddr);else local=ip4(&r.dwLocalAddr);
            if constexpr(Udp){
                if(local!=t.local && local.bytes!=Ip{}.bytes)continue;
            }else{
                if(r.dwState==MIB_TCP_STATE_LISTEN || r.dwState==MIB_TCP_STATE_TIME_WAIT ||
                   r.dwState==MIB_TCP_STATE_DELETE_TCB || local!=t.local ||
                   ntohs(u_short(r.dwRemotePort))!=t.remotePort)continue;
                if constexpr(V6){if(ip6(r.ucRemoteAddr)!=t.remote)continue;}
                else if(ip4(&r.dwRemoteAddr)!=t.remote)continue;
            }
            // Never hand an older datagram to a process that rebound its port.
            if(!r.dwOwningPid || r.liCreateTimestamp.QuadPart<=0 ||
               r.liCreateTimestamp.QuadPart>req.captured ||
               (req.hint && req.hint!=r.dwOwningPid) ||
               (answer.pid && answer.pid!=r.dwOwningPid)){
                answer.conflict=true;return;
            }
            answer.pid=r.dwOwningPid;
            if(!answer.socketTime || answer.socketTime>r.liCreateTimestamp.QuadPart)
                answer.socketTime=r.liCreateTimestamp.QuadPart;
        }
    }
};
class OwnerLookup {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<OwnerRequest> waiting;
    std::deque<OwnerResult> answers;
    bool quitting=false;
    size_t outstanding=0;
    std::thread thread;
    void run(){
        std::unique_lock lock(mutex);
        while(!quitting){
            changed.wait(lock,[&]{return quitting||!waiting.empty();});
            if(changed.wait_for(lock,3ms,[&]{return quitting;}))return;
            std::vector<OwnerRequest> jobs;
            jobs.swap(waiting);
            lock.unlock();
            std::array<OwnerTable,4> tables;
            std::array<int,4> state{};
            std::vector<OwnerResult> batch;
            for(const auto &job:jobs){
                const bool udp=job.key.udp,v6=job.key.tuple.local.v6;
                int index=int(udp)*2+int(v6);
                auto &table=tables[index];
                if(!state[index])state[index]=table.read(udp,v6)?1:-1;
                OwnerResult result{job};
                if(state[index]<0)result.unavailable=true;
                else if(udp && v6)table.match<MIB_UDP6TABLE_OWNER_MODULE,true,true>(result);
                else if(udp)table.match<MIB_UDPTABLE_OWNER_MODULE,true,false>(result);
                else if(v6)table.match<MIB_TCP6TABLE_OWNER_MODULE,false,true>(result);
                else table.match<MIB_TCPTABLE_OWNER_MODULE,false,false>(result);
                batch.push_back(result);
            }
            lock.lock();
            answers.insert(answers.end(),batch.begin(),batch.end());
            SetEvent(ready);
        }
    }
public:
    HANDLE ready=nullptr;
    std::atomic<bool> failed=false;
    void start(){
        ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!ready)throw std::bad_alloc();
        thread=std::thread([this]{try{run();}catch(...){failed=true;SetEvent(ready);}});
    }
    bool submit(OwnerRequest job){
        std::lock_guard lock(mutex);
        if(outstanding>=256)return false;
        waiting.push_back(job);++outstanding;
        changed.notify_one();return true;
    }
    bool take(OwnerResult &answer){
        std::lock_guard lock(mutex);
        if(answers.empty())return false;
        answer=answers.front();answers.pop_front();--outstanding;
        if(answers.empty())ResetEvent(ready);
        return true;
    }
    ~OwnerLookup(){
        {std::lock_guard lock(mutex);quitting=true;changed.notify_one();}
        if(thread.joinable())thread.join();
        if(ready)CloseHandle(ready);
    }
};
struct SavedPacket {
    std::vector<unsigned char> bytes;
    WINDIVERT_ADDRESS address;
};
struct Awaiting {
    OwnerRequest request;
    Clock::time_point deadline;
    quint64 generation;
    uint32_t seq;
    unsigned attempts=0;
    std::deque<SavedPacket> packets;
};

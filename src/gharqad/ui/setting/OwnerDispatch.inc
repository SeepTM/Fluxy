    OwnerLookup resolver;
    std::unordered_map<PendingKey,Awaiting,PendingHash> pending;
    size_t pendingBytes=0,pendingPackets=0;
    quint64 serial=0;
    PendingKey key{};
    DWORD expected=0,unreadable=0;
    LONGLONG verifiedAt=0;
    uint32_t sequence=0;
    bool unknown=false,conflict=false,follow=false;
    static LONGLONG capturedAt(const WINDIVERT_ADDRESS &addr){
        LARGE_INTEGER q,hz;FILETIME ft;
        GetSystemTimePreciseAsFileTime(&ft);
        QueryPerformanceCounter(&q);QueryPerformanceFrequency(&hz);
        if(addr.Timestamp<=0 || q.QuadPart<addr.Timestamp || q.QuadPart-addr.Timestamp>hz.QuadPart)return 0;
        return ((LONGLONG(ft.dwHighDateTime)<<32)|ft.dwLowDateTime)-
            (q.QuadPart-addr.Timestamp)*10000000/hz.QuadPart;
    }
    void discard(decltype(pending)::iterator it,std::atomic<quint64> &cause){
        const auto n=it->second.packets.size();
        for(auto &p:it->second.packets)pendingBytes-=p.bytes.size();
        cause+=n;dropped+=n;pendingPackets-=n;pending.erase(it);
    }
    void queue(unsigned char *packet,UINT n,const WINDIVERT_ADDRESS &addr,quint64 epoch){
        if(stopping || guarded || generation!=epoch){++cancelled;++dropped;return;}
        auto it=pending.find(key);
        if(it!=pending.end()&&!key.udp&&it->second.seq!=sequence){
            discard(it,ambiguous);++ambiguous;++dropped;return;
        }
        if(pendingPackets>=512 || pendingBytes+n>2*1024*1024 ||
            (it==pending.end()?pending.size()>=256:it->second.packets.size()>=12)){
            ++overflow;++dropped;return;
        }
        if(it==pending.end()){
            const auto time=capturedAt(addr);
            if(!time){++unverified;++dropped;return;}
            OwnerRequest job{key,++serial,time,unreadable};
            it=pending.emplace(key,Awaiting{job,Clock::now()+80ms,epoch,sequence}).first;
            if(!resolver.submit(job)){pending.erase(it);++overflow;++dropped;return;}
        }
        it->second.packets.push_back({{packet,packet+n},addr});
        pendingBytes+=n;++pendingPackets;++deferred;
    }
    void process(unsigned char *packet,UINT n,WINDIVERT_ADDRESS addr,DWORD retryPid=0,quint64 epoch=0){
        LARGE_INTEGER begin{};QueryPerformanceCounter(&begin);
        if(!retryPid){
            epoch=generation.load();
            if(addr.Timestamp>0 && addr.Timestamp<=begin.QuadPart)peak(agePeak,begin.QuadPart-addr.Timestamp);
            packets.fetch_add(1,std::memory_order_relaxed);
        }
        expected=retryPid;unreadable=0;unknown=conflict=follow=false;sequence=0;
        bool drop=false;
        if(addr.Outbound)reflect(packet,n,addr,drop);
        else drop=dropExternal(packet,n);
        if(!retryPid && (unknown||follow)){
            queue(packet,n,addr,epoch);
        }else if(retryPid && (guarded||stopping||generation!=epoch)){
            ++cancelled;++dropped;
        }else if(drop){
            ++dropped;
            if(conflict)++ambiguous;
            else if(unknown)++unverified;
            else if(!addr.Outbound)++listenerDrops;
            else ++policyDrops;
        }else if(!api.send(handle,packet,n,nullptr,&addr)){
            DWORD e=GetLastError();++sendErrors;
            if(!stopping&&(e==ERROR_INVALID_HANDLE||e==ERROR_OPERATION_ABORTED)){error=e;broken=true;}
        }else if(retryPid){
            if(key.udp)++udpRecovered;else ++tcpRecovered;
        }
        expected=0;
        LARGE_INTEGER end{};QueryPerformanceCounter(&end);
        peak(workPeak,end.QuadPart-begin.QuadPart);
    }
    void complete(const OwnerResult &answer){
        auto it=pending.find(answer.request.key);
        if(it==pending.end()||it->second.request.serial!=answer.request.serial)return;
        auto &flow=it->second;
        if(stopping||guarded||flow.generation!=generation){discard(it,cancelled);return;}
        if(answer.conflict){discard(it,ambiguous);return;}
        if(Clock::now()>=flow.deadline || ++flow.attempts>6){
            discard(it,answer.unavailable?unverified:expired);return;
        }
        if(!answer.pid||answer.unavailable){
            if(!resolver.submit(flow.request))discard(it,overflow);
            return;
        }
        verifiedAt=answer.socketTime;
        // Re-read the current PID table and apply the normal route, guard,
        // per-app port, child and reverse-map checks on the packet thread.
        auto saved=std::move(flow);
        pending.erase(it);
        for(auto &p:saved.packets){
            --pendingPackets;pendingBytes-=p.bytes.size();
            if(Clock::now()>=saved.deadline){++expired;++dropped;continue;}
            if(stopping||guarded||generation!=saved.generation){++cancelled;++dropped;continue;}
            process(p.bytes.data(),UINT(p.bytes.size()),p.address,answer.pid,saved.generation);
        }
    }
    void packetLoop(){
        std::vector<unsigned char> packet(0xffff+128);
        OVERLAPPED operation{};operation.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        bool inFlight=false;
        WINDIVERT_ADDRESS addr{};UINT addrLen=sizeof(addr),n=0;
        try{
            if(!operation.hEvent)throw std::bad_alloc();
            resolver.start();
            HANDLE events[]={operation.hEvent,resolver.ready};
            while(!broken){
                if(resolver.failed)throw std::bad_alloc();
                if(!inFlight){
                    auto event=operation.hEvent;ResetEvent(event);operation={};operation.hEvent=event;
                    addr={};addrLen=sizeof(addr);n=0;
                    if(api.recvEx(handle,packet.data(),UINT(packet.size()),&n,0,&addr,&addrLen,&operation)){
                        process(packet.data(),n,addr);
                    }else{
                        DWORD code=GetLastError();
                        if(code!=ERROR_IO_PENDING){if(!stopping){error=code;broken=true;}break;}
                        inFlight=true;
                    }
                }
                if(inFlight){
                    auto ready=WaitForMultipleObjects(2,events,FALSE,INFINITE);
                    if(ready==WAIT_OBJECT_0){
                        DWORD bytes=0;
                        BOOL ok=GetOverlappedResult(handle,&operation,&bytes,FALSE);
                        inFlight=false;
                        if(!ok){if(!stopping){error=GetLastError();broken=true;}break;}
                        process(packet.data(),bytes,addr);
                    }else if(ready!=WAIT_OBJECT_0+1)throw std::bad_alloc();
                }
                // Bound recovery work per turn even during continuous input.
                if(WaitForSingleObject(resolver.ready,0)==WAIT_OBJECT_0){
                    OwnerResult result;
                    if(resolver.take(result))complete(result);
                }
            }
        }catch(...){error=ERROR_INTERNAL_ERROR;broken=true;}
        if(inFlight){
            CancelIoEx(handle,&operation);
            DWORD ignored=0;GetOverlappedResult(handle,&operation,&ignored,TRUE);
        }
        if(operation.hEvent)CloseHandle(operation.hEvent);
        while(!pending.empty())discard(pending.begin(),cancelled);
    }

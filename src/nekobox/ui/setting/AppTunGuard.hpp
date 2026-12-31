#pragma once
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <winsock2.h>
#include <windows.h>
#include <netioapi.h>
#include <fwpmu.h>
#include <QDirIterator>
#include <QSet>
#include <QUuid>

// Windows SDK fwpmu.h identifiers missing from MinGW's import headers.
namespace AppWfp {
inline constexpr GUID remotePort{0xc35a604d,0xd22b,0x4e1a,{0x91,0xb4,0x68,0xf6,0x74,0xee,0x67,0x4b}};
inline constexpr GUID connect4{0xc38d57d1,0x05a7,0x4c33,{0x90,0x4f,0x7f,0xbc,0xee,0xe6,0x0e,0x82}};
inline constexpr GUID connect6{0x4a72393b,0x319f,0x44bc,{0x84,0xc3,0xba,0x54,0xdc,0xb3,0xb6,0xb4}};
inline constexpr GUID receive4{0xe1cd9fe7,0xf4b5,0x4273,{0x96,0xc0,0x59,0x2e,0x48,0x7b,0x86,0x50}};
inline constexpr GUID receive6{0xa3b42c97,0x9f04,0x4672,{0xb8,0x7e,0xce,0xe9,0xc4,0x83,0x25,0x7f}};
inline constexpr GUID appId{0xd78e1e87,0x8644,0x4ea5,{0x94,0x37,0xd8,0x09,0xec,0xef,0xc9,0x71}};
inline constexpr GUID flags{0x632ce23b,0x5167,0x435c,{0x86,0xd7,0xe9,0x03,0x68,0x4a,0xa8,0x0c}};
inline constexpr GUID local{0x4cd62a49,0x59c3,0x4969,{0xb7,0xf3,0xbd,0xa5,0xd3,0x28,0x90,0xa4}};
inline constexpr GUID nextHop{0x93ae8f5b,0x7f6f,0x4719,{0x98,0xc8,0x14,0xe9,0x74,0x29,0xef,0x04}};
}

// Owned by the GUI, independently of the lifetime of the core and its TUN.
class AppTunGuard {
    HANDLE engine=nullptr;
    bool bound=false;
    UINT64 currentLuid=0;
    bool protectDns=false;
    QSet<QString> excluded;
    QSet<QString> executables;
    QMap<QString,QByteArray> appIds;
    QString stage;
    DWORD install(UINT64 luid){
        wchar_t name[]=L"Fluxy App TUN";
        FWPM_SESSION0 session{};
        session.flags=1; // FWPM_SESSION_FLAG_DYNAMIC
        session.txnWaitTimeoutInMSec=2000;
        HANDLE next=nullptr;
        stage=QStringLiteral("открытие службы фильтрации Windows (WFP)");
        auto error=FwpmEngineOpen0(nullptr,RPC_C_AUTHN_WINNT,nullptr,&session,&next);
        if(error)return error;
        FWPM_SUBLAYER0 sub{};
        sub.subLayerKey=QUuid::createUuid();
        sub.displayData.name=name;
        sub.weight=0xffff;
        stage=QStringLiteral("начало транзакции WFP");
        error=FwpmTransactionBegin0(next,0);
        if(!error){
            stage=QStringLiteral("создание подуровня WFP");
            error=FwpmSubLayerAdd0(next,&sub,nullptr);
        }
        auto files=executables;
        const QString service=QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot","C:/Windows"))+"/System32/svchost.exe";
        if(protectDns)files.insert(service);
        for(const auto &file:std::as_const(files)){
            if(error)break;
            FWP_BYTE_BLOB saved{},*id=nullptr;
            // An updater can remove the old version while it is still running.
            // Keep its identity for the lifetime of this guard.
            if(auto i=appIds.find(file);i!=appIds.end()){
                saved.size=UINT32(i->size());
                saved.data=reinterpret_cast<UINT8*>(i->data());
                id=&saved;
            }else{
                stage=QStringLiteral("определение пути %1").arg(QFileInfo(file).fileName());
                error=FwpmGetAppIdFromFileName0(QDir::toNativeSeparators(file).toStdWString().c_str(),&id);
                if(error)break;
                if(id->size)appIds.insert(file,QByteArray(reinterpret_cast<const char*>(id->data),id->size));
            }
            for(auto layer:{AppWfp::connect4,AppWfp::connect6,AppWfp::receive4,AppWfp::receive6}){
                FWPM_FILTER_CONDITION0 conditions[4]{};
                conditions[0].fieldKey=AppWfp::appId;
                conditions[0].matchType=FWP_MATCH_EQUAL;
                conditions[0].conditionValue.type=FWP_BYTE_BLOB_TYPE;
                conditions[0].conditionValue.byteBlob=id;
                conditions[1].fieldKey=AppWfp::flags;
                conditions[1].matchType=FWP_MATCH_FLAGS_NONE_SET;
                conditions[1].conditionValue.type=FWP_UINT32;
                conditions[1].conditionValue.uint32=FWP_CONDITION_FLAG_IS_LOOPBACK;
                conditions[2].fieldKey=(layer==AppWfp::connect4 || layer==AppWfp::connect6)
                    ? AppWfp::nextHop : AppWfp::local;
                conditions[2].matchType=FWP_MATCH_NOT_EQUAL;
                conditions[2].conditionValue.type=FWP_UINT64;
                conditions[2].conditionValue.uint64=&luid;
                FWPM_FILTER0 filter{};
                filter.displayData.name=name;
                filter.layerKey=layer;
                filter.subLayerKey=sub.subLayerKey;
                filter.action.type=FWP_ACTION_BLOCK;
                filter.numFilterConditions=luid?3:2;
                if(file==service){
                    auto &port=conditions[filter.numFilterConditions++];
                    port.fieldKey=AppWfp::remotePort;
                    port.matchType=FWP_MATCH_EQUAL;
                    port.conditionValue.type=FWP_UINT16;
                    port.conditionValue.uint16=53;
                }
                filter.filterCondition=conditions;
                stage=QStringLiteral("установка фильтра WFP для %1").arg(QFileInfo(file).fileName());
                error=FwpmFilterAdd0(next,&filter,nullptr,nullptr);
                if(error)break;
            }
            if(id!=&saved){
                void *allocation=id;
                FwpmFreeMemory0(&allocation);
            }
        }
        if(!error){
            stage=QStringLiteral("применение фильтров WFP");
            error=FwpmTransactionCommit0(next);
        }
        if(error){
            FwpmTransactionAbort0(next);
            FwpmEngineClose0(next);
            return error;
        }
        // Never retire the previous filters until the replacement is live.
        if(engine)FwpmEngineClose0(engine);
        engine=next;
        bound=luid!=0;
        currentLuid=luid;
        return 0;
    }
public:
    AppTunGuard()=default;
    Q_DISABLE_COPY(AppTunGuard)
    ~AppTunGuard(){if(engine)FwpmEngineClose0(engine);}
    bool hasTunnel() const {return bound;}
    QString failureStage() const{return stage;}
    DWORD seal(){return bound?install(0):0;}
    int count() const{return executables.size();}
    DWORD arm(const QStringList &paths,const QStringList &exceptions={},bool dns=false){
        protectDns=dns;
        for(auto path:exceptions)excluded.insert(QDir::fromNativeSeparators(path).toCaseFolded());
        return refresh(paths);
    }
    DWORD refresh(const QStringList &paths){
        stage=QStringLiteral("проверка списка приложений");
        auto files=executables;
        auto add=[&](QString path){
            if(!excluded.contains(QDir::fromNativeSeparators(path).toCaseFolded()))files.insert(path);
        };
        for(const auto &path:paths){
            if(QFileInfo(path).isDir()){
                QDirIterator it(path,{"*.exe"},QDir::Files|QDir::Hidden|QDir::System|QDir::NoSymLinks,QDirIterator::Subdirectories);
                if(!it.hasNext()&&!engine)return ERROR_FILE_NOT_FOUND;
                while(it.hasNext()){
                    add(it.next());
                    if(files.size()>1024)return ERROR_TOO_MANY_OPEN_FILES;
                }
            }else add(path);
        }
        if(files.isEmpty())return ERROR_INVALID_PARAMETER;
        if(files.size()>1024)return ERROR_TOO_MANY_OPEN_FILES;
        if(files==executables)return 0;
        files.swap(executables);
        auto error=install(currentLuid);
        if(error)files.swap(executables);
        return error;
    }
    DWORD bindTun(const QString &alias){
        stage=QStringLiteral("поиск сетевого интерфейса App TUN");
        NET_LUID luid{};
        auto error=ConvertInterfaceAliasToLuid(alias.toStdWString().c_str(),&luid);
        if(error || !luid.Value)return error?error:ERROR_INVALID_DATA;
        return install(luid.Value);
    }
};
#else
class AppTunGuard {};
#endif

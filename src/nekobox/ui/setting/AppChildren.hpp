#pragma once
#include <nekobox/ui/FluxRoutes.hpp>
#include <windows.h>
#include <tlhelp32.h>
namespace FluxRoutes {
struct ProcessPath {DWORD parent;quint64 born;QString path;};
inline QMap<DWORD,ProcessPath> processTree(){
    QMap<DWORD,ProcessPath> tree;
    auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return tree;
    PROCESSENTRY32W e{};e.dwSize=sizeof(e);
    if(Process32FirstW(snap,&e))do{
        auto h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID);
        if(!h)continue;
        FILETIME created{},end{},kernel{},user{};
        wchar_t buf[4096];DWORD n=4096;
        if(GetProcessTimes(h,&created,&end,&kernel,&user)&&QueryFullProcessImageNameW(h,0,buf,&n))
            tree.insert(e.th32ProcessID,{e.th32ParentProcessID,
                (quint64(created.dwHighDateTime)<<32)|created.dwLowDateTime,normalized(QString::fromWCharArray(buf,n))});
        CloseHandle(h);
    }while(Process32NextW(snap,&e));
    CloseHandle(snap);
    return tree;
}
// Return the selected ancestor, preserving its outbound and ignoring recycled PIDs.
inline QVariantMap childrenOf(const QMap<DWORD,ProcessPath> &tree,const QStringList &roots,
                              const QStringList &exceptions,const QStringList &forbidden){
    QVariantMap result;
    auto root=[&](const QString &path){
        QString best;
        for(const auto &r:roots)if((path==r||path.startsWith(r+'/'))&&r.size()>best.size())best=r;
        return best;
    };
    auto skip=[&](const QString &path){
        static const QRegularExpression discord(R"((?i)(^|/)discord(ptb|canary|development)?\.exe$)");
        if(path.isEmpty()||!path.endsWith(".exe")||path.startsWith("//")||discord.match(path).hasMatch()||exceptions.contains(path))return true;
        for(auto dir:forbidden)if(path.startsWith(dir+'/'))return true;
        return false;
    };
    for(auto child:tree){
        if(skip(child.path)||!root(child.path).isEmpty())continue;
        auto current=child;
        for(int depth=0;depth<16;++depth){
            auto parent=tree.constFind(current.parent);
            if(parent==tree.cend()||parent->born>current.born||skip(parent->path))break;
            auto id=root(parent->path);
            if(!id.isEmpty()){result.insert(child.path,id);break;}
            current=*parent;
        }
    }
    return result;
}
inline QStringList appendChildren(Plan &plan,const QVariantMap &children){
    QStringList added;
    const auto roots=plan.ids;
    for(auto it=children.cbegin();it!=children.cend();++it){
        auto parent=it.value().toString();
        if(!roots.contains(parent)||roots.contains(it.key())||plan.exclusions.contains(it.key(),Qt::CaseInsensitive))continue;
        plan.ids.insert(it.key(),roots.value(parent));
        added<<it.key();
    }
    return added;
}
}

#pragma once
#include <QStringList>
namespace Fluxy {
enum class StartupMode { Idle, Apps, Restore };
inline StartupMode startupMode(const QStringList &args,bool registered,int appProfile){
    if(!registered||!args.contains("-tray")||args.contains("-deeplink"))return StartupMode::Idle;
    return appProfile>=0?StartupMode::Apps:StartupMode::Restore;
}
inline bool requestElevation(bool elevated,bool relaunched,bool standard,bool disabled,const QStringList &args){
    return !elevated && !relaunched && !standard && !disabled &&
           !args.contains("-deeplink") && !args.contains("-no-admin");
}
inline QString elevationArguments(unsigned long pid,bool appData,QString directory,const QStringList &original){
    if(!pid)return {};
    auto args=QStringLiteral("-fluxy-elevated %1").arg(pid);
    args+=appData?" -appdata":" -portable";
    if(appData&&!directory.isEmpty()){
        if(directory.contains('"'))return {};
        directory.replace('\\','/');
        args+=" \""+directory+"\"";
    }
    for(auto flag:{"-tray","-debug","-many","-flag_restart_tun_on","-flag_restart_dns_set"})
        if(original.contains(flag))args+=" "+QString::fromLatin1(flag);
    return args;
}
}

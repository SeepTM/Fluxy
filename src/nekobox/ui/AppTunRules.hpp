#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <nekobox/ui/FluxRoutes.hpp>
#include <algorithm>
namespace FluxRoutes {
inline void tuneAppInbound(QJsonObject &in, bool separateUdp=true){
    in["auto_route"]=true;in["strict_route"]=true;
    // The Windows release includes gVisor. Mixed keeps system TCP and
    // reassembles IPv4 UDP fragments instead of dropping them in System.
    in["stack"]="mixed";in["mtu"]=1500;
    // Voice and video can reuse one local socket for different peers.
    // Resolve the route for each peer instead of reusing the first one.
    in["udp_mapping"]=separateUdp ? "address_and_port_dependent" : "endpoint_independent";
    in["udp_filtering"]="endpoint_independent";
    in["udp_timeout"]="5m";
    // Global VPN exclusions would bypass process matching for every app.
    in.remove("route_exclude_address");
    in.remove("route_exclude_address_set");
}
struct AppDestination {QString path,tag;bool folder;};
inline QJsonArray appPaths(QList<AppDestination> targets){
    std::stable_sort(targets.begin(),targets.end(),[](auto &a,auto &b){
        if(a.folder!=b.folder)return !a.folder;
        return a.path.size()>b.path.size();
    });
    QJsonArray result;
    for(const auto &item:targets){
        auto path=pathRegex(item.path,item.folder);
        if(!result.isEmpty()&&result.last().toObject()["outbound"]==item.tag){
            auto rule=result.last().toObject();
            auto paths=rule["process_path_regex"].toArray();paths+=path;
            rule["process_path_regex"]=paths;result.replace(result.size()-1,rule);
        }else result+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",QJsonArray{path}},
                                    {"action","route"},{"outbound",item.tag}};
    }
    return result;
}
inline QJsonObject discordMatch(){
    return {{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",QJsonArray{
        QStringLiteral(R"((?i)(^|[\\/])discord(ptb|canary|development)?\.exe$)")}}};
}
inline QJsonObject excludedApps(const QStringList &paths,bool dns){
    QJsonArray patterns;
    for(auto &path:paths)patterns+=pathRegex(path,false);
    QJsonObject rule{{"inbound",QJsonArray{"tun-in"}},{"action","route"},{"process_path_regex",patterns}};
    if(dns)rule["server"]="dns-direct";else rule["outbound"]="direct";
    return rule;
}
inline void addAppRoutes(QJsonArray &rules,const QJsonArray &paths,const QStringList &exceptions={}){
    auto discord=discordMatch();
    discord["action"]="route";discord["outbound"]="direct";
    rules.prepend(discord);
    for(auto i=paths.size();i>0;--i)rules.prepend(paths.at(i-1));
    if(!exceptions.isEmpty())rules.prepend(excludedApps(exceptions,false));
    // DNS is already identified by the TUN DNS endpoint or destination
    // port. Do not read the initial payload of every other application.
    rules.prepend(QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"port",53},{"action","hijack-dns"}});
    rules.prepend(QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"protocol","dns"},{"action","hijack-dns"}});
    // Missing ownership cannot distinguish an unselected app from a selected
    // one. Keep this guard ahead of transport, direct and user rules.
    rules.prepend(QJsonObject{{"type","logical"},{"mode","and"},{"action","reject"},
        {"rules",QJsonArray{
            QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"network",QJsonArray{"tcp","udp"}}},
            QJsonObject{{"process_path_regex",QJsonArray{".+"}},{"invert",true}}
        }}});
    // Retain the existing compatibility rule, after explicitly selected paths.
    rules.append(QJsonObject{{"inbound",QJsonArray{"tun-in"}},
        {"process_name",QJsonArray{"winws.exe","winws2.exe","goodbyedpi.exe"}},
        {"action","route"},{"outbound","direct"}});

}
inline void addAppDns(QJsonArray &rules,const QJsonArray &paths,const QStringList &exceptions={}){
    // The Windows DNS client may own the socket on behalf of any app.
    // A service-owned query cannot safely be classified as unselected.
    rules.prepend(QJsonObject{{"inbound",QJsonArray{"tun-in"}},
        {"process_path_regex",QJsonArray{QStringLiteral(R"((?i)(^|[\\/])svchost\.exe$|(?i)^system$)")}},
        {"action","route"},{"server","dns-remote"}});
    auto discord=discordMatch();
    discord["action"]="route";discord["server"]="dns-direct";
    rules.prepend(discord);
    for(int i=paths.size();i>0;--i){
        auto rule=paths.at(i-1).toObject();rule.remove("outbound");rule["server"]="dns-remote";
        rules.prepend(rule);
    }
    if(!exceptions.isEmpty())rules.prepend(excludedApps(exceptions,true));
    rules.append(QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",QJsonArray{".+"}},
                             {"action","route"},{"server","dns-direct"}});
}
}


namespace FluxRoutes {
// Called only after selected paths and per-application outbounds have been
// installed. Prevent generic proxy rules from capturing unrelated TUN traffic.
// Keep explicit process policies, DNS, reject rules and non-TUN inputs intact.
inline void appendAppTunRule(QJsonArray &rules,const QJsonObject &rule) {
    const auto target=rule.value("outbound").toString();
    if(rule.value("action")=="route" && !target.isEmpty() && target!="direct" && target!="block" &&
       !rule.contains("process_name") && !rule.contains("process_path") &&
       !rule.contains("process_path_regex") && !rule.contains("inbound") &&
       !rule.contains("type") && !rule.contains("override_address") && !rule.contains("override_port")){
        auto condition=rule;
        condition.remove("outbound");condition.remove("action");
        QJsonObject scope{{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",QJsonArray{".+"}}};
        if(!condition.isEmpty()){
            scope=QJsonObject{{"type","logical"},{"mode","and"},{"rules",QJsonArray{scope,condition}}};
        }
        scope["action"]="route";scope["outbound"]="direct";
        rules.append(scope);
    }
    rules.append(rule);
}
}

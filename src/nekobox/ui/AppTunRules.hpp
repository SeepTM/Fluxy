#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <nekobox/ui/FluxRoutes.hpp>
#include <algorithm>
namespace FluxRoutes {
inline void tuneAppInbound(QJsonObject &in){
    in["auto_route"]=true;in["strict_route"]=false;
    // The Windows release includes gVisor. Mixed keeps system TCP and
    // reassembles IPv4 UDP fragments instead of dropping them in System.
    in["stack"]="mixed";in["mtu"]=1500;
    in["udp_mapping"]="endpoint_independent";
    in["udp_filtering"]="endpoint_independent";
    in["udp_timeout"]="5m";
    auto exclude=in["route_exclude_address"].toArray();
    for(const auto cidr:{"10.0.0.0/8","172.16.0.0/12","192.168.0.0/16","169.254.0.0/16","224.0.0.0/4"})
        if(!exclude.contains(cidr))exclude.append(cidr);
    in["route_exclude_address"]=exclude;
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
inline void addAppRoutes(QJsonArray &rules,const QJsonArray &paths){
    // DNS is already identified by the TUN DNS endpoint or destination
    // port. Do not read the initial payload of every other application.
    rules.prepend(QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"port",53},{"action","hijack-dns"}});
    rules.prepend(QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"protocol","dns"},{"action","hijack-dns"}});
    for(const auto &r:paths)rules.append(r);
    // Retain the existing compatibility rule, after explicitly selected paths.
    rules.append(QJsonObject{{"inbound",QJsonArray{"tun-in"}},
        {"process_name",QJsonArray{"winws.exe","winws2.exe","goodbyedpi.exe"}},
        {"action","route"},{"outbound","direct"}});

}
inline void addAppDns(QJsonArray &rules,const QJsonArray &paths){
    // Keep unidentified system resolvers on the configured DNS policy.
    for(const auto &item:paths){
        auto rule=item.toObject();rule.remove("outbound");rule["server"]="dns-remote";
        rules.append(rule);
    }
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

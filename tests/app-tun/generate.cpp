#include <nekobox/ui/AppTunRules.hpp>
#include <QCoreApplication>
#include <QFile>
using namespace FluxRoutes;
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 if(argc!=2)return 1;
 QList<AppDestination> targets={{"C:/Apps","proxy",true},{"C:/Apps/Work","z-work",true},
     {"C:/Apps/Work/Call.exe","z-call",false},{"C:/Tools/Test App.exe","proxy",false}};
 for(bool after:{false,true}){
  QJsonArray routes,dns;
  QJsonObject tun{{"address",QJsonArray{"172.19.0.1/24"}},{"auto_route",true},{"strict_route",false},{"udp_timeout","5m"}};
  QJsonObject general{{"network","udp"},{"action","route"},{"outbound","proxy"}};
  if(after){
    QJsonObject legacy;
    tuneAppInbound(legacy,false);
    if(legacy["udp_mapping"]!="endpoint_independent")return 3;
    Plan plan, restored;
    plan.tunMode=true;
    plan.separateUdp=false;
    plan.ids["c:/apps/browser.exe"]=-1;
    if(!restored.load(plan.data()) || restored.separateUdp || !restored.tunMode)return 4;
    tun["route_exclude_address"]=QJsonArray{"0.0.0.0/0"};
    tun["route_exclude_address_set"]=QJsonArray{"bypass"};
    tuneAppInbound(tun);
    if(!tun["strict_route"].toBool() || tun.contains("route_exclude_address") ||
       tun.contains("route_exclude_address_set"))return 6;
    if(tun["udp_mapping"]!="address_and_port_dependent" || tun["stack"]!="mixed")return 5;
    const auto paths=appPaths(targets);
    // Conflicting pre-existing routes must not change selected traffic or
    // unselected Discord, even when both use the same destination port.
    routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"port",50000},{"action","route"},{"outbound","direct"}};
    routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",QJsonArray{"(?i)discord.*[.]exe$"}},{"action","route"},{"outbound","proxy"}};
    dns+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",QJsonArray{"(?i)discord.*[.]exe$"}},{"action","route"},{"server","dns-remote"}};
    const QStringList exceptions{"C:/Apps/Work/Skip.exe"};
    addAppRoutes(routes,paths,exceptions);addAppDns(dns,paths,exceptions);
    appendAppTunRule(routes,general);
  }else{
    // 5.11.28.17 path grouping and order from ConfigBuilder.cpp.
    tun["stack"]="system";tun["mtu"]=1280;tun["endpoint_independent_nat"]=true;
    routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"action","sniff"}};
    routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"protocol","dns"},{"action","hijack-dns"}};
    routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"port",53},{"action","hijack-dns"}};
    routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"process_name",QJsonArray{"winws.exe","winws2.exe","goodbyedpi.exe"}},{"action","route"},{"outbound","direct"}};
    QMap<QString,QJsonArray> tags;for(auto item:targets)tags[item.tag]+=pathRegex(item.path,item.folder);
    for(auto it=tags.cbegin();it!=tags.cend();++it)routes+=QJsonObject{{"inbound",QJsonArray{"tun-in"}},{"process_path_regex",it.value()},{"action","route"},{"outbound",it.key()}};
    routes+=general;
  }
  QFile file(QString::fromLocal8Bit(argv[1])+(after?"/new.json":"/old.json"));
  if(!file.open(QFile::WriteOnly))return 2;
  file.write(QJsonDocument(QJsonObject{{"tun",tun},{"rules",routes},{"dns",dns}}).toJson());
 }
}

// Run from the repository root with a scratch output path. Compile instead of GroupUpdater.cpp.
const fs=require("node:fs");
let source=fs.readFileSync("src/gharqad/configs/sub/GroupUpdater.cpp","utf8");
if(source.split("session.Get()").length!==2)throw Error("Check the subscription transport before testing");
source=source.replace("namespace Subscription {", `namespace Subscription {
QMap<QString,QString> captured;
QByteArray fixture;
int fixtureStatus=200;
QStringList redirects;
QStringList requests;
void capture(const QString &url,bool,cpr::Session&,const QMap<QString,QString>& headers,const QByteArray & = {}){
    captured=headers;requests<<url;
}
cpr::Response offlineReply(){
    cpr::Response response;
    response.text=fixture.toStdString();
    response.status_code=fixtureStatus;
    if(!redirects.isEmpty()){
        response.status_code=302;
        response.header["location"]=redirects.takeFirst().toStdString();
    }
    response.header["Profile-Title"]="Replacement";
    response.header["subscription-userinfo"]="upload=1024; download=2048; total=8192; expire=2000000000";
    response.header["X-Device-Limit"]="3";
    return response;
}`).replaceAll("Configs_network::BuildSession(","capture(").replace("session.Get()","offlineReply()");
fs.writeFileSync(process.argv[2],source);

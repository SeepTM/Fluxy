#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QUrl>

namespace Subscription {
inline bool validUserAgent(const QString &value) {
    for (const auto c : value) {
        if (c.category() == QChar::Other_Control || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}
inline bool buzzEndpoint(const QUrl &u) {
    return u.isValid() && u.scheme()=="https" && u.port(443)==443 &&
           u.userInfo().isEmpty() && u.host()=="api.buzzz.ink" && u.path().startsWith("/api/sub/");
}
inline bool allowDevice(bool global, bool denied, bool buzz, bool buzzConsent) {
    return !denied && (global || (buzz && buzzConsent));
}
inline QString hwidOrigin(QUrl url) {
    if (!url.isValid() || url.scheme()!="https" || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || url.host()=="api.buzzz.ink" || url.host()=="app.buzzvps.com") return {};
    if (url.port()==443) url.setPort(-1);
    return url.toString(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::FullyEncoded);
}
inline bool ordinaryHwidAllowed(bool global, bool denied, const QString &scope, const QUrl &url) {
    if (denied || scope=="off") return false;
    return global || (!scope.isEmpty() && scope==hwidOrigin(url));
}
inline QMap<QString,QString> buzzHeaders(const QString &userAgent, const QByteArray &id,
                                        const QString &os, const QString &osVersion) {
    QMap<QString,QString> h{{"User-Agent",userAgent}};
    if (!id.isEmpty()) {
        h.insert("x-hwid",QString::fromLatin1(id));
        h.insert("x-device-os",os);
        h.insert("x-ver-os",osVersion);
        h.insert("x-device-model","Desktop");
    }
    return h;
}
inline QMap<QString,QString> filteredHeaders(QMap<QString,QString> h, bool allowed) {
    for(auto i=h.begin();i!=h.end();){
        const auto key=i.key().trimmed().toLower();
        if(i.key().contains('\r') || i.key().contains('\n') || i.value().contains('\r') ||
           i.value().contains('\n') || (!allowed && (key=="x-hwid" || key=="x-device-os" ||
           key=="x-device-model" || key=="x-ver-os"))) i=h.erase(i);
        else ++i;
    }
    return h;
}
inline bool errorEnvelope(const QJsonObject &o) {
    const auto status=o["status"].toString().toLower();
    return o["type"].toString().compare("error",Qt::CaseInsensitive)==0 ||
           status=="error" || status=="failed" || o["status"].toInt()>=400 ||
           o["success"].toBool(true)==false || o["ok"].toBool(true)==false ||
           o["error"].toBool() || !o["error"].toString().isEmpty() || o["error"].isObject();
}
inline bool remoteNode(const QJsonObject &o) {
    const auto t=o["type"].toString().trimmed();
    if(t.isEmpty() || t=="direct" || t=="block" || t=="dns" || t=="selector" ||
       t=="urltest" || errorEnvelope(o)) return false;
    if(t=="wireguard" && !o["peers"].toArray().isEmpty())
        return !o["private_key"].toString().isEmpty();
    if(t=="tailscale" || t=="tor") return true;
    const auto port=o["server_port"].toInt(t=="ssh"?22:0);
    if(o["server"].toString().trimmed().isEmpty() ||
       ((port<1 || port>65535) && o["server_ports"].toArray().isEmpty())) return false;
    if((t=="vless" || t=="vmess" || t=="tuic") && o["uuid"].toString().trimmed().isEmpty()) return false;
    if((t=="trojan" || (t=="shadowsocks" && o["method"]!="none")) && o["password"].toString().isEmpty()) return false;
    return t!="shadowsocks" || !o["method"].toString().isEmpty();
}
inline bool hasRemote(const QJsonObject &config) {
    for(auto key:{"outbounds","endpoints"})
        for(const auto &item:config[key].toArray()) if(remoteNode(item.toObject())) return true;
    return false;
}

// Expand only credentials belonging to this endpoint. Preserve stream settings.
inline QJsonArray expandXray(const QJsonObject &out) {
    const auto protocol=out["protocol"].toString();
    const auto settings=out["settings"].toObject();
    QJsonArray result;
    if(protocol.isEmpty() || (settings["servers"].toArray().isEmpty() && settings["vnext"].toArray().isEmpty()))
        return {out};
    for(auto key:{"vnext","servers"}) {
        const bool vnext=QString(key)=="vnext";
        if(vnext && protocol!="vless" && protocol!="vmess" && protocol!="trojan") continue;
        for(const auto &entry:settings[key].toArray()) {
            auto server=entry.toObject();
            if(server.isEmpty()) continue;
            auto users=server.value("users").toArray();
            if(users.isEmpty() && !vnext) users.append(QJsonObject{});
            for(const auto &value:users) {
                if(!value.isObject()) continue;
                if(!vnext && !server.value("users").toArray().isEmpty() &&
                   (protocol=="socks" || protocol=="http") && value.toObject()["user"].toString().isEmpty()) continue;
                auto user=value.toObject();
                auto endpoint=server;
                if(vnext) endpoint["users"]=QJsonArray{user};
                else {
                    endpoint.remove("users");
                    for(auto field:{"user","pass","password","auth","id","uuid","method"})
                        if(user.contains(field)) endpoint[field]=user.value(field);
                }
                auto copy=settings;
                copy.remove("servers");copy.remove("vnext");
                copy[key]=QJsonArray{endpoint};
                auto node=out;
                node["settings"]=copy;
                result.append(node);
            }
        }
    }
    return result;
}
}

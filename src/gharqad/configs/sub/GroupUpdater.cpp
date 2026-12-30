#include <nekobox/dataStore/Database.hpp>
#include <yaml-cpp/yaml.h>
#include <QMutex>
#include <QThreadPool>
#include <nekobox/configs/ConfigBuilder.hpp>
#include <nekobox/configs/proxy/V2RayStreamSettings.hpp>
#include <nekobox/configs/proxy/includes.h>
#include <nekobox/configs/sub/GroupUpdater.hpp>
#include <nekobox/configs/sub/PasteInput.hpp>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <nekobox/dataStore/ProfileFilter.hpp>
#include <nekobox/dataStore/Utils.hpp>
#include <nekobox/dataStore/HTTPRequestHelper.hpp>
#include <QUrl>
#include <nekobox/configs/sub/SubscriptionId.hpp>
#include <QSysInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <nekobox/configs/sub/SubscriptionPolicy.hpp>
#include <nekobox/sys/Settings.h>

namespace Subscription {

GroupUpdater *groupUpdater = new GroupUpdater;

static bool isBuzzHost(const QUrl &url) {
  return url.host() == "api.buzzz.ink" || url.host() == "app.buzzvps.com";
}

static void subscriptionError(const QString &reason) {
  MW_show_log(reason);
  MW_dialog_message("SubUpdater", "subscription-error:" + reason);
}

void RawUpdater_FixEnt(const std::shared_ptr<Configs::ProxyEntity> &ent) {
  auto bean = ent->unlock(ent->bean());
  if (ent == nullptr)
    return;
  auto stream = Configs::GetStreamSettings(bean.get());
  if (stream == nullptr)
    return;
  // 1. "security"
  if (stream->security == "none" || stream->security == "0" ||
      stream->security == "false") {
    stream->security = "";
  } else if (stream->security == "1" || stream->security == "true") {
    stream->security = "tls";
  }
  // 2. TLS SNI: v2rayN config builder generate sni like this, so set sni here
  // for their format.
  if (stream->security == "tls" && IsIpAddress(ent->serverAddress) &&
      (!stream->host.isEmpty()) && stream->sni.isEmpty()) {
    stream->sni = stream->host;
  }
}

int JsonEndIdx(const QString &str, int begin) {
  int sz = str.length();
  int counter = 1;
  bool inString = false;
  bool escaped = false;
  for (int i = begin + 1; i < sz; i++) {
    if (inString) {
      if (escaped)
        escaped = false;
      else if (str[i] == '\\')
        escaped = true;
      else if (str[i] == '"')
        inString = false;
      continue;
    }
    if (str[i] == '"') {
      inString = true;
      continue;
    }
    if (str[i] == '{')
      counter++;
    if (str[i] == '}')
      counter--;
    if (counter == 0)
      return i;
  }
  return -1;
}

QList<QString> Disect(const QString &str) {
  QList<QString> res = QList<QString>();
  int idx = 0;
  int sz = str.size();
  while (idx < sz) {
    if (str[idx] == '\n') {
      idx++;
      continue;
    }
    if (str[idx] == '{') {
      int endIdx = JsonEndIdx(str, idx);
      if (endIdx == -1)
        return res;
      res.append(str.mid(idx, endIdx - idx + 1));
      idx = endIdx + 1;
      continue;
    }
    int nlineIdx = str.indexOf('\n', idx);
    if (nlineIdx == -1)
      nlineIdx = sz;
    res.append(str.mid(idx, nlineIdx - idx));
    idx = nlineIdx + 1;
  }
  return res;
}


static QString jsonFirstString(const QJsonObject &obj,
                               const QStringList &keys) {
  for (const auto &key : keys) {
    auto value = obj[key];
    if (value.isString() && !value.toString().isEmpty()) {
      return value.toString();
    }
    if (value.isDouble()) {
      return QString::number(value.toInt());
    }
  }
  return {};
}

static int jsonFirstInt(const QJsonObject &obj, const QStringList &keys,
                        int def = 0) {
  for (const auto &key : keys) {
    auto value = obj[key];
    if (value.isDouble()) {
      return value.toInt();
    }
    if (value.isString()) {
      bool ok = false;
      auto number = value.toString().split(' ', Qt::SkipEmptyParts)
                        .value(0)
                        .toInt(&ok);
      if (ok) {
        return number;
      }
    }
  }
  return def;
}

static QJsonObject migrateDnsServerToSingBox112(QJsonObject server,
                                                const QJsonObject &fakeip) {
  if (server.contains("address_resolver") && !server.contains("domain_resolver")) {
    server["domain_resolver"] = server["address_resolver"];
  }
  server.remove("address_resolver");

  if (server.contains("type")) {
    const auto type = server["type"].toString();
    if (server["detour"].toString() == "direct" && type == "udp") {
      server["type"] = "local";
      server.remove("server");
      server.remove("server_port");
      server.remove("domain_resolver");
      server.remove("detour");
    } else if (type == "fakeip") {
      server.remove("domain_resolver");
      server.remove("detour");
      const auto inet4 = fakeip["inet4_range"].toString();
      const auto inet6 = fakeip["inet6_range"].toString();
      if (!inet4.isEmpty() && server["inet4_range"].toString().isEmpty()) {
        server["inet4_range"] = inet4;
      }
      if (!inet6.isEmpty() && server["inet6_range"].toString().isEmpty()) {
        server["inet6_range"] = inet6;
      }
    } else if (type == "local" || type == "dhcp") {
      if (type == "local") {
        server.remove("server");
        server.remove("server_port");
        server.remove("domain_resolver");
      }
      server.remove("detour");
    }
    return server;
  }

  const auto address = server["address"].toString();
  server.remove("address");
  if (address == "fakeip") {
    server["type"] = "fakeip";
    server.remove("domain_resolver");
    server.remove("detour");
    const auto inet4 = fakeip["inet4_range"].toString();
    const auto inet6 = fakeip["inet6_range"].toString();
    if (!inet4.isEmpty()) server["inet4_range"] = inet4;
    if (!inet6.isEmpty()) server["inet6_range"] = inet6;
    return server;
  }
  if (address == "local" || address.isEmpty()) {
    server["type"] = "local";
    server.remove("detour");
    return server;
  }
  if (server["detour"].toString() == "direct") {
    server["type"] = "local";
    server.remove("detour");
    return server;
  }

  QUrl url(address);
  const auto scheme = url.scheme().toLower();
  if (scheme == "tcp" || scheme == "tls" || scheme == "quic" ||
      scheme == "https" || scheme == "h3") {
    server["type"] = scheme;
    server["server"] = url.host().isEmpty() ? address.mid(scheme.size() + 3)
                                            : url.host();
    if (url.port() > 0) server["server_port"] = url.port();
    if (!url.path().isEmpty() && url.path() != "/") server["path"] = url.path();
    return server;
  }
  if (scheme == "dhcp") {
    server["type"] = "dhcp";
    server.remove("detour");
    const auto host = url.host();
    if (!host.isEmpty() && host != "auto") server["interface"] = host;
    return server;
  }

  server["type"] = "udp";
  server["server"] = address;
  return server;
}

static QJsonObject convertV2RayNToSingBox(const QJsonObject &v2rayn) {
  QJsonObject result;
  auto protocol = v2rayn["protocol"].toString();
  auto tag = v2rayn["tag"].toString();
  result["type"] = protocol;
  result["tag"] = tag;

  if (protocol == "freedom" || protocol == "blackhole" || protocol == "dns" ||
      protocol == "wireguard" || protocol == "shadowsocks") {
    if (protocol == "freedom")     result["type"] = "direct";
    if (protocol == "blackhole") result["type"] = "block";
    if (protocol == "dns") return QJsonObject();
    if (protocol == "shadowsocks") {
      auto settings = v2rayn["settings"].toObject();
      auto servers = settings["servers"].toArray();
      if (!servers.isEmpty()) {
        auto server = servers[0].toObject();
        result["method"] = server["method"].toString();
        result["password"] = server["password"].toString();
        result["server"] = server["address"].toString();
        result["server_port"] = server["port"].toInt();
      }
    }
    return result;
  }

  auto settings = v2rayn["settings"].toObject();
  auto streamSettings = v2rayn["streamSettings"].toObject();
  auto hysteriaSettings = streamSettings["hysteriaSettings"].toObject();
  if (protocol == "hysteria") {
    const auto version = jsonFirstInt(settings, {"version"});
    const auto streamVersion = jsonFirstInt(hysteriaSettings, {"version"});
    if (version == 2 || streamVersion == 2) {
      protocol = "hysteria2";
      result["type"] = protocol;
    }
  }
  auto vnext = settings["vnext"].toArray();
  auto servers = settings["servers"].toArray();
  if (!vnext.isEmpty()) {
    auto server = vnext[0].toObject();
    result["server"] = server["address"].toString();
    result["server_port"] = server["port"].toInt();
    auto users = server["users"].toArray();
    if (!users.isEmpty()) {
      auto user = users[0].toObject();
      if (protocol == "vless") {
        result["uuid"] = user["id"].toString();
        auto flow = user["flow"].toString();
        if (!flow.isEmpty()) result["flow"] = flow;
        result["encryption"] = user["encryption"].toString();
      } else if (protocol == "vmess") {
        result["uuid"] = user["id"].toString();
        result["alter_id"] = user["aid"].toInt();
        result["security"] = user["security"].toString();
      } else if (protocol == "trojan") {
        result["password"] = user["password"].toString();
      }
    }
  } else if (!servers.isEmpty()) {
    auto server = servers[0].toObject();
    if (protocol == "trojan" || protocol == "http" || protocol == "socks") {
      result["server"] = server["address"].toString();
      result["server_port"] = server["port"].toInt();
      if (server.contains("user")) result["username"] = server["user"].toString();
      result["password"] = jsonFirstString(server, {"password", "pass"});
    } else if (protocol == "shadowsocks") {
      result["method"] = server["method"].toString();
      result["password"] = server["password"].toString();
      result["server"] = server["address"].toString();
      result["server_port"] = server["port"].toInt();
    } else if (protocol == "hysteria" || protocol == "hysteria2" ||
               protocol == "tuic") {
      auto address = jsonFirstString(server, {"address", "server", "host"});
      if (address.isEmpty()) {
        address = jsonFirstString(settings, {"address", "server", "host"});
      }
      auto port = jsonFirstInt(server, {"port", "server_port", "serverPort"});
      if (port <= 0) {
        port = jsonFirstInt(settings, {"port", "server_port", "serverPort"});
      }
      if (!address.isEmpty()) result["server"] = address;
      if (port > 0) result["server_port"] = port;

      auto upMbps = jsonFirstInt(server, {"up_mbps", "upMbps", "up", "upmbps"});
      if (upMbps <= 0) {
        upMbps = jsonFirstInt(settings, {"up_mbps", "upMbps", "up", "upmbps"});
      }
      auto downMbps =
          jsonFirstInt(server, {"down_mbps", "downMbps", "down", "downmbps"});
      if (downMbps <= 0) {
        downMbps =
            jsonFirstInt(settings, {"down_mbps", "downMbps", "down", "downmbps"});
      }
      if (upMbps > 0) result["up_mbps"] = upMbps;
      if (downMbps > 0) result["down_mbps"] = downMbps;

      if (protocol == "hysteria") {
        auto hy2Password = jsonFirstString(server, {"password"});
        if (hy2Password.isEmpty()) {
          hy2Password = jsonFirstString(settings, {"password"});
        }
        if (hy2Password.isEmpty()) {
          hy2Password = jsonFirstString(hysteriaSettings, {"password", "auth"});
        }
        auto auth = jsonFirstString(server, {"auth", "auth_str", "auth-str"});
        if (auth.isEmpty()) {
          auth = jsonFirstString(settings, {"auth", "auth_str", "auth-str"});
        }
        if (auth.isEmpty()) {
          auth = jsonFirstString(hysteriaSettings, {"auth", "auth_str", "auth-str"});
        }
        if (!hy2Password.isEmpty() && auth.isEmpty()) {
          result["type"] = "hysteria2";
          result["password"] = hy2Password;
        } else if (!auth.isEmpty()) {
          result["auth_str"] = auth;
        }
        auto obfs = jsonFirstString(server, {"obfs", "obfsPassword", "obfs-password"});
        if (obfs.isEmpty()) {
          obfs = jsonFirstString(settings, {"obfs", "obfsPassword", "obfs-password"});
        }
        if (!obfs.isEmpty()) {
          if (result["type"].toString() == "hysteria2") {
            result["obfs"] = QJsonObject{
                {"type", "salamander"},
                {"password", obfs},
            };
          } else {
            result["obfs"] = obfs;
          }
        }
      } else if (protocol == "hysteria2") {
        auto password = jsonFirstString(server, {"password", "auth"});
        if (password.isEmpty()) {
          password = jsonFirstString(settings, {"password", "auth"});
        }
        if (password.isEmpty()) {
          password = jsonFirstString(hysteriaSettings, {"password", "auth"});
        }
        if (!password.isEmpty()) result["password"] = password;
        auto obfs = jsonFirstString(server, {"obfs-password", "obfsPassword", "obfs"});
        if (obfs.isEmpty()) {
          obfs = jsonFirstString(settings, {"obfs-password", "obfsPassword", "obfs"});
        }
        if (!obfs.isEmpty()) {
          result["obfs"] = QJsonObject{
              {"type", "salamander"},
              {"password", obfs},
          };
        }
      } else if (protocol == "tuic") {
        auto uuid = jsonFirstString(server, {"uuid", "id"});
        if (uuid.isEmpty()) uuid = jsonFirstString(settings, {"uuid", "id"});
        auto password = jsonFirstString(server, {"password"});
        if (password.isEmpty()) password = jsonFirstString(settings, {"password"});
        if (!uuid.isEmpty()) result["uuid"] = uuid;
        if (!password.isEmpty()) result["password"] = password;
      }
    }
  }

  if ((protocol == "hysteria" || protocol == "hysteria2" ||
       protocol == "tuic") &&
      result["server"].toString().isEmpty()) {
    auto address = jsonFirstString(settings, {"address", "server", "host"});
    auto port = jsonFirstInt(settings, {"port", "server_port", "serverPort"});
    if (!address.isEmpty()) result["server"] = address;
    if (port > 0) result["server_port"] = port;
  }
  if (protocol == "hysteria" && result["auth"].toString().isEmpty() &&
      result["auth_str"].toString().isEmpty()) {
    auto auth = jsonFirstString(settings, {"auth", "auth_str", "auth-str"});
    if (auth.isEmpty()) {
      auth = jsonFirstString(hysteriaSettings, {"auth", "auth_str", "auth-str"});
    }
    if (!auth.isEmpty()) result["auth_str"] = auth;
  } else if (protocol == "hysteria2" &&
             result["password"].toString().isEmpty()) {
    auto password = jsonFirstString(settings, {"password", "auth"});
    if (password.isEmpty()) {
      password = jsonFirstString(hysteriaSettings, {"password", "auth"});
    }
    if (!password.isEmpty()) result["password"] = password;
  }

  auto security = streamSettings["security"].toString();
  auto network = streamSettings["network"].toString();
  if (network.isEmpty() || network=="raw") network = "tcp";
  if(network=="h2")network="http";
  if(!QStringList{"tcp","ws","http","grpc","httpupgrade","splithttp","xhttp"}.contains(network)){
    MW_show_log(QObject::tr("Неизвестный транспорт Xray. Запись пропущена."));
    return {};
  }

  if (security == "tls" || security == "reality" || security == "xtls") {
    QJsonObject tls;
    tls["enabled"] = true;
    const auto tlsOptions=streamSettings["tlsSettings"].toObject();
    if(tlsOptions["allowInsecure"].toBool()){
      MW_show_log(QObject::tr("В конфигурации запрошено отключение проверки TLS. Проверка остаётся включённой."));
    }
    auto sni = streamSettings["sni"].toString();
    if (sni.isEmpty()) {
      auto sObj = streamSettings["tlsSettings"].toObject();
      sni = sObj["serverName"].toString();
    }
    tls["server_name"] = sni;
    auto fp = streamSettings["fingerprint"].toString();
    if (fp.isEmpty()) {
      auto sObj = streamSettings["tlsSettings"].toObject();
      fp = sObj["fingerprint"].toString();
    }
    if (security == "reality") {
      QJsonObject reality;
      reality["enabled"] = true;
      auto rs = streamSettings["realitySettings"].toObject();
      // Current Xray calls this password; keep the older publicKey alias.
      reality["public_key"] = jsonFirstString(rs, {"password", "publicKey"});
      reality["short_id"] = rs["shortId"].toString();
      auto rSni = rs["serverName"].toString();
      if (!rSni.isEmpty()) tls["server_name"] = rSni;
      if (fp.isEmpty()) fp = rs["fingerprint"].toString();
      tls["reality"] = reality;
      if (!fp.isEmpty()) {
        QJsonObject utls;
        utls["enabled"] = true;
        utls["fingerprint"] = fp;
        tls["utls"] = utls;
      }
    } else {
      if (!fp.isEmpty()) {
        QJsonObject utls;
        utls["enabled"] = true;
        utls["fingerprint"] = fp;
        tls["utls"] = utls;
      }
      auto alpn = streamSettings["alpn"].toString();
      auto tlsAlpn = streamSettings["tlsSettings"].toObject()["alpn"].toArray();
      if (!tlsAlpn.isEmpty()) {
        tls["alpn"] = tlsAlpn;
      } else if (!alpn.isEmpty()) {
        tls["alpn"] = QJsonArray{alpn};
      }
    }
    result["tls"] = tls;
  }

  if (protocol == "hysteria" || protocol == "hysteria2" || protocol == "tuic") {
    return result;
  }

  QJsonObject transport;
  transport["type"] = network;
  if (network == "ws") {
    auto ws = streamSettings["wsSettings"].toObject();
    transport["path"] = ws["path"].toString();
    auto headers = ws["headers"].toObject();
    transport["host"] = ws["host"].toString(headers["Host"].toString(headers["host"].toString()));
    transport["headers"]=headers;
    transport["max_early_data"]=ws["maxEarlyData"].toInt();
    transport["early_data_header_name"]=ws["earlyDataHeaderName"].toString();
  } else if (network == "grpc") {
    auto grpc = streamSettings["grpcSettings"].toObject();
    transport["service_name"] = grpc["serviceName"].toString();
  } else if (network == "h2" || network == "http") {
    auto h2 = streamSettings["httpSettings"].toObject();
    transport["path"] = h2["path"].toString();
    auto hosts = h2["host"].toArray();
    if (!hosts.isEmpty()) transport["host"] = hosts;
    else transport["host"]=h2["host"].toString();
    transport["method"]=h2["method"].toString();
  } else if (network == "httpupgrade") {
    auto s = streamSettings["httpupgradeSettings"].toObject();
    transport["path"] = s["path"].toString();
    transport["host"] = s["host"].toString();
  } else if (network == "splithttp") {
    auto s = streamSettings["splithttpSettings"].toObject();
    transport["type"]="xhttp";
    transport["mode"]=s["mode"].toString();
    transport["path"] = s["path"].toString();
    transport["host"] = s["host"].toString();
  } else if (network == "xhttp") {
    auto s = streamSettings["xhttpSettings"].toObject();
    if(s["extra"].isObject())transport["extra"]=s["extra"];
    transport["path"] = s["path"].toString();
    transport["host"] = s["host"].toString();
    transport["mode"] = s["mode"].toString();
  }
  result["transport"] = transport;
  return result;
}

static void normalizeHysteriaOutbound(QJsonObject &out) {
  const auto type = out["type"].toString();
  if (type == "hysteria") {
    const bool hasUp = out.contains("up") || out.contains("up_mbps");
    const bool hasDown = out.contains("down") || out.contains("down_mbps");
    if (!hasUp) out["up_mbps"] = 100;
    if (!hasDown) out["down_mbps"] = 100;
  }
  if (type == "hysteria" || type == "hysteria2") {
    auto tls = out["tls"].toObject();
    if (tls.isEmpty()) {
      tls["enabled"] = true;
    }
    if (tls["server_name"].toString().isEmpty()) {
      tls["server_name"] = out["server"].toString();
    }
    tls.remove("utls");
    out["tls"] = tls;
  } else if (type == "tuic") {
    auto tls = out["tls"].toObject();
    if (!tls.isEmpty()) {
      tls.remove("utls");
      out["tls"] = tls;
    }
  }
}

static QJsonObject sanitizeSingBoxConfig(const QJsonObject &json) {
  auto result = json;
  result.remove("remarks");
  auto dns = result["dns"].toObject();
  dns.remove("queryStrategy");
  auto fakeip = dns["fakeip"].toObject();
  if (fakeip.isEmpty()) {
    fakeip = QJsonObject{
        {"inet4_range", "198.18.0.0/15"},
    };
  }
  auto servers = dns["servers"].toArray();
  QJsonArray cleanServers;
  QJsonArray dnsRules;
  QJsonObject fakeDnsSrv;
  int tagIdx = 0;
  QString fallbackDnsTag;
  for (auto s : servers) {
    if (s.isString()) {
      auto str = s.toString();
      if (str == "fakedns") {
        fakeDnsSrv["tag"] = "fakedns";
        fakeDnsSrv["type"] = "fakeip";
      } else {
        QJsonObject srv;
        srv["tag"] = "dns-" + QString::number(tagIdx++);
        srv["address"] = str;
        if (fallbackDnsTag.isEmpty()) fallbackDnsTag = srv["tag"].toString();
        cleanServers.append(migrateDnsServerToSingBox112(srv, fakeip));
      }
    } else if (s.isObject()) {
      auto obj = s.toObject();
      auto tag = obj.contains("tag") ? obj["tag"].toString() : "dns-" + QString::number(tagIdx++);
      auto domains = obj["domains"].toArray();
      obj["tag"] = tag;
      obj.remove("domains");
      if (fallbackDnsTag.isEmpty()) fallbackDnsTag = tag;
      cleanServers.append(migrateDnsServerToSingBox112(obj, fakeip));
      if (!domains.isEmpty()) {
        QJsonObject rule;
        rule["domain"] = domains;
        rule["server"] = tag;
        dnsRules.append(rule);
      }
    }
  }
  if (!fakeDnsSrv.isEmpty()) cleanServers.append(migrateDnsServerToSingBox112(fakeDnsSrv, fakeip));
  dns["servers"] = cleanServers;
  if (!dnsRules.isEmpty()) {
    auto existingRules = dns["rules"].toArray();
    for (auto r : existingRules) dnsRules.append(r);
    dns["rules"] = dnsRules;
  }
  auto fakeIp = result["fakedns"].toArray();
  if (!fakeIp.isEmpty() && fakeDnsSrv.isEmpty()) {
    QJsonObject fakeServer;
    fakeServer["tag"] = "fakedns";
    fakeServer["type"] = "fakeip";
    fakeServer["inet4_range"] = fakeip["inet4_range"].toString("198.18.0.0/15");
    auto serversWithFake = dns["servers"].toArray();
    serversWithFake.append(fakeServer);
    dns["servers"] = serversWithFake;
  }
  result.remove("fakedns");
  dns.remove("fakeip");
  result["dns"] = dns;
  auto outbounds = result["outbounds"].toArray();
  QJsonArray cleanOutbounds;
  for (auto o : outbounds) {
    if (!o.isObject()) continue;
    auto out = o.toObject();
    if (out.contains("protocol") && !out.contains("type")) {
      out = convertV2RayNToSingBox(out);
    }
    cleanOutbounds.append(out);
  }
  result["outbounds"] = cleanOutbounds;
  result["inbounds"] = QJsonArray();
  QJsonArray cleanObs;
  QString defaultOutboundTag;
  for (auto o : result["outbounds"].toArray()) {
    if (!o.isObject()) { continue; }
    auto out = o.toObject();
    if (out.isEmpty()) continue;
    QStringList keysToRemove;
    for (auto key : out.keys()) {
      if (out[key].isNull() || out[key].isUndefined()) {
        keysToRemove.append(key);
      }
    }
    for (auto &k : keysToRemove) out.remove(k);
    auto tr = out["transport"].toObject();
    auto type = out["type"].toString();
    if (type == "hysteria" || type == "hysteria2" || type == "tuic" ||
        tr.isEmpty() || (tr["type"].toString() == "tcp" && tr.size() <= 1)) {
      out.remove("transport");
    }
    normalizeHysteriaOutbound(out);
    if (defaultOutboundTag.isEmpty() && type != "direct" && type != "block" &&
        type != "dns") {
      auto tag = out["tag"].toString();
      if (tag.isEmpty()) {
        tag = "proxy";
        out["tag"] = tag;
      }
      defaultOutboundTag = tag;
    }
    cleanObs.append(out);
  }
  result["outbounds"] = cleanObs;
  const bool hasV2RayNRouting = result.contains("routing");
  auto routing =
      hasV2RayNRouting ? result["routing"].toObject() : result["route"].toObject();
  auto rules = routing["rules"].toArray();
  QJsonArray cleanRules;
  for (auto r : rules) {
    if (!r.isObject()) continue;
    auto rule = r.toObject();
    if (hasV2RayNRouting || rule.contains("outboundTag")) {
      auto outTag = rule["outboundTag"].toString();
      if (outTag == "dns-out") continue;
      rule.remove("type");
      rule.remove("outboundTag");
      rule["action"] = "route";
      if (!outTag.isEmpty()) rule["outbound"] = outTag;
      auto inTag = rule["inboundTag"].toArray();
      rule.remove("inboundTag");
      if (!inTag.isEmpty()) {
        QJsonArray inArr;
        for (auto t : inTag) inArr.append(t.toString());
        rule["inbound"] = inArr;
      }
    }
    QStringList ruleKeysToRemove;
    for (auto key : rule.keys()) {
      if (rule[key].isNull() || rule[key].isUndefined()) {
        ruleKeysToRemove.append(key);
      }
    }
    for (auto &k : ruleKeysToRemove) rule.remove(k);
    auto domains = rule["domain"].toArray();
    if (!domains.isEmpty()) {
      QJsonArray domSuffix;
      QJsonArray domFull;
      for (auto d : domains) {
        auto ds = d.toString();
        if (ds.startsWith("domain:")) {
          auto val = ds.mid(7);
          domSuffix.append(val);
        } else if (ds.startsWith("full:")) {
          domFull.append(ds.mid(5));
        } else {
          domFull.append(ds);
        }
      }
      rule.remove("domain");
      if (!domSuffix.isEmpty()) rule["domain_suffix"] = domSuffix;
      if (!domFull.isEmpty()) rule["domain"] = domFull;
    }
    cleanRules.append(rule);
  }
  routing["rules"] = cleanRules;
  routing.remove("domainMatcher");
  routing.remove("domainStrategy");
  // Full configs own their final outbound; only synthesize a missing default.
  if (!defaultOutboundTag.isEmpty() && routing["final"].toString().isEmpty())
    routing["final"] = defaultOutboundTag;
  routing["auto_detect_interface"] = true;
  if (!fallbackDnsTag.isEmpty()) {
    QJsonObject defResolver;
    defResolver["server"] = fallbackDnsTag;
    routing["default_domain_resolver"] = defResolver;
  }
  result.remove("routing");
  result.remove("route");
  result["route"] = routing;
  auto dnsServer = result["dns"].toObject();
  auto dnsServers = dnsServer["servers"].toArray();
  QJsonArray finalDns;
  for (auto s : dnsServers) {
    auto srv = s.toObject();
    finalDns.append(srv);
  }
  dnsServer["servers"] = finalDns;
  result["dns"] = dnsServer;
  QJsonObject experimentalObj;
  QJsonObject clash_api;
  clash_api["default_mode"] = "";
  if (Configs::dataStore->core_box_clash_api > 0) {
    clash_api["external_controller"] = Configs::dataStore->core_box_clash_listen_addr +
        ":" + QString::number(Configs::dataStore->core_box_clash_api);
    clash_api["secret"] = Configs::dataStore->core_box_clash_api_secret;
    clash_api["external_ui"] = "dashboard";
  }
  experimentalObj["clash_api"] = clash_api;
  result["experimental"] = experimentalObj;
  return result;
}

void RawUpdater::update(const QString &str3) {
  // Base64 encoded subscription
  if(str3.size()>MaxPayload || str3.contains(QChar::Null))return;
  int remaining=MaxRecords+1;
  qsizetype budget=MaxPayload*4;
  QList<QString> stack = {str3.trimmed()};
  QString str;

  std::shared_ptr<Configs::ProxyEntity> ent;

  bool json_contains_outbounds;
  bool json_contains_inbounds;
  bool json_contains_endpoints;
  QJsonParseError error{};
  QJsonDocument jsonDocument;
  bool json_ok;
  QJsonObject json;

  // A provider can list the same node in automatic and regional pools.
  // Prefer the most specific pool's label, independent of the outbound tag.
  struct XrayNode { QJsonObject config; QString label; qsizetype poolSize; };
  QList<XrayNode> xrayNodes;
  QHash<QByteArray, qsizetype> xrayIndex;
  auto addFullJsonProxy = [&](const QJsonObject &json, const QString &remarks) {
    // Full Xray configs cannot be run by the internal sing-box core. Import
    // their remote nodes without adopting provider listeners or routing rules.
    QJsonArray nodes;
    bool xray = false;
    for (const auto &value : json["outbounds"].toArray()) {
      const auto out = value.toObject();
      if (out["protocol"].toString().isEmpty()) continue;
      xray = true;
      for (const auto &variant : expandXray(out)) {
        const auto node = convertV2RayNToSingBox(variant.toObject());
        if (remoteNode(node)) nodes.append(node);
      }
    }
    if (xray) {
      int index = 0;
      for (const auto &node : nodes) {
        auto name = remarks;
        auto config = node.toObject();
        const auto tag = config.take("tag").toString();
        if (name.isEmpty()) name = tag;
        if (nodes.size() > 1) {
          if (name.isEmpty()) name=config["server"].toString();
          name += QString(" · %1").arg(++index);
        }
        const auto key = QJsonDocument(config).toJson(QJsonDocument::Compact);
        const auto existing = xrayIndex.constFind(key);
        if (existing == xrayIndex.cend()) {
          xrayIndex.insert(key, xrayNodes.size());
          xrayNodes.append({config, name, nodes.size()});
        } else if (auto &old = xrayNodes[*existing]; nodes.size() < old.poolSize) {
          old.label = name;
          old.poolSize = nodes.size();
        }
      }
      return;
    }
    ent = Configs::ProfileManager::NewProxyEntity("custom");
    auto bean = ent->unlock(ent->CustomBean());
    bean->core = "internal-full";
    auto cleanJson = sanitizeSingBoxConfig(json);
    if (!hasRemote(cleanJson)) return;
    bean->config_simple =
        QString(QJsonDocument(cleanJson).toJson(QJsonDocument::Compact));
    auto obs = cleanJson["outbounds"].toArray();
    QString dp;
    for (const auto &outbound : obs) {
      auto ft = outbound.toObject();
      auto ot = ft["type"].toString().toUpper();
      if (ot.isEmpty() || ot == "DIRECT" || ot == "BLOCK" || ot == "DNS") {
        continue;
      }
      auto tr = ft["transport"].toObject()["type"].toString().toUpper();
      dp = ot;
      if (!tr.isEmpty() && tr != "TCP") dp += "/" + tr;
      dp += "/JSON";
      break;
    }
    if (!remarks.isEmpty()) ent->name = remarks;
    if (!dp.isEmpty()) ent->display_type = dp;
    AddProxy(ent);
  };

ret_loop:
  if (stack.size() != 0) {
    str = stack.takeFirst();
    if(--remaining<0 || (budget-=str.size())<0 || stack.size()>MaxRecords ||
       proxies.size()>MaxRecords || xrayNodes.size()>MaxRecords){
      proxies.clear();ignore_map.clear();return;
    }
  } else {
    for (const auto &node : xrayNodes)
      updateSingBox(QJsonObject{{"outbounds", QJsonArray{node.config}}}, node.label);
    return;
  }

  {
    int i = 4;
  loop:
    if (i > 0) {
      auto encoded=str;
      if(!str.contains("://") && !str.contains('{') && !str.contains(':')){
        encoded.remove(QRegularExpression("\\s+"));
        encoded.replace('-','+').replace('_','/');
        if(encoded.size()%4==2)encoded+="==";
        else if(encoded.size()%4==3)encoded+="=";
      }
      if (auto str2 = DecodeB64IfValid(encoded); !str2.isEmpty()) {
        str = str2.trimmed();
        i--;
        goto loop;
      }
    }
  }


  if(str.isEmpty() || str.contains(QChar::Null))goto ret_loop;
  if(str.count('\n')>50000 || str.size()>MaxPayload){proxies.clear();ignore_map.clear();return;}
  int scheme_index ;
  QString scheme;

  {
    int slash_count = 0;
    int colon_index = -1;
    int index = 0;
    int count = str.size();
    if (count > 30){
        // there is no scheme name with a size greater than 27
        count = 30;
    }
    while (index < count){
      auto ch = str[index].unicode();
      if (colon_index >= 0){
        if (ch == '/'){
          slash_count ++;
          if (slash_count == 2){
            break;
          } else {
            index ++;
            continue;
          }
        } else {
          break;
        }
      }
      // check if letter, digit, or scheme symbol (+ - .) per RFC 3986
      if (QChar::isLetterOrNumber(ch) || ch == '+' || ch == '-' || ch == '.'){
          index ++;
          continue;
        } else {
          if (ch == ':'){
            colon_index = index;
            index ++;
            continue;
          } else {
            break;
          }
        }
    }
    if (colon_index > 0 && slash_count == 2){
      scheme_index = colon_index;
    } else {
      scheme_index = -1;
    }
  }


  if (scheme_index == -1) {
  jsonDocument = QJsonDocument::fromJson(str.toUtf8(), &error);
  json_ok = error.error == error.NoError;
  if (json_ok) {
    if (jsonDocument.isArray()) {
      if(jsonDocument.array().size()>MaxRecords){proxies.clear();ignore_map.clear();return;}
      for (auto i : jsonDocument.array()) {
        if (i.isObject()) {
          auto json = i.toObject();
          if (errorEnvelope(json)) continue;
          if (json.contains("proxy")) {
            stack << json["proxy"].toString();
          } else if(remoteNode(json)) {
            updateSingBox(QJsonObject{{"outbounds",QJsonArray{json}}});
          } else if (json.contains("outbounds") || json.contains("endpoints")) {
            auto remarks = json["remarks"].toString();
            if (json.contains("inbounds") || json.contains("routing") ||
                json.contains("route") || json.contains("dns")) {
              addFullJsonProxy(json, remarks);
            } else {
              updateSingBox(json, remarks);
            }
          }
        } else if (i.isString()) {
          stack << i.toString();
        }
      }
      goto ret_loop;
    } else if (!jsonDocument.isObject()) {
      goto ret_loop;
    } else {
      json = jsonDocument.object();
    }
    }
  } else {
    json_ok = false;
  }
  if (json_ok) {
    if (errorEnvelope(json)) goto ret_loop;
    json_contains_endpoints = json.contains("endpoints");
    json_contains_outbounds = json.contains("outbounds");
    json_contains_inbounds = json.contains("inbounds");
    // SingBox
    if ((json_contains_outbounds || json_contains_endpoints)) {
      if (json_contains_inbounds || json.contains("routing") ||
          json.contains("route") || json.contains("dns")) {
        addFullJsonProxy(json, json["remarks"].toString());
      } else {
        updateSingBox(json);
      }
      goto ret_loop;
    }

    // SIP008
    if (json.contains("version") && json.contains("servers")) {
      updateSIP008(json);
      goto ret_loop;
    }
    goto parse_json;
  }

#ifdef DEBUG_MODE
  qDebug() << "I am here?";
#endif

  if (scheme_index == -1){
    // Clash
    if (str.contains(QRegularExpression(R"((?m)^\s*proxies\s*:)")) && updateClash(str)) {
      goto ret_loop;
    }

   // Wireguard Config
    if (updateWireguardFileConfig(str)){
      goto ret_loop;
    }
  }

#ifdef DEBUG_MODE
  qDebug() << "Multi Line here?";
#endif

  // Multi line
  if (str.count("\n") > 0) {
#ifdef DEBUG_MODE
  qDebug() << "Yes, it is";
#endif
    auto list = Disect(str);
    // Do not keep retrying an invalid multiline object without making progress.
    if (list.size() == 1 && list[0].trimmed() == str)
      goto ret_loop;
    for (const auto &str2 : list) {
      stack << str2.trimmed();
    }
    goto ret_loop;
  }
#ifdef DEBUG_MODE
  else {
    qDebug() << "No, it isn't";
  }
#endif

parse_json:

  // Json
  if (json_ok) {
    ent = Configs::ProfileManager::NewProxyEntity("custom");
    auto bean = ent->unlock(ent->CustomBean());
    if ((json_contains_outbounds || json_contains_endpoints) &&
        (json_contains_inbounds || json_contains_endpoints)) {
      bean->core = "internal-full";
      bean->config_simple = str;
    } else if (remoteNode(json)) {
      bean->core = "internal";
      bean->config_simple = str;
    } else {
      goto ret_loop;
    }
    AddProxy(ent);
    goto ret_loop;
  }

  if (str.startsWith("//") || str.startsWith("#") || str.length() < 2) {
    goto ret_loop;
  }

  if (scheme_index > 0) {
    scheme = str.sliced(0, scheme_index).toLower();
  } else {
    goto ret_loop;
  }

  if (scheme == "happ" || scheme=="extracore" || scheme=="custom" || scheme=="https") goto ret_loop;

  bool quic_enabled = false;

  // Nekoray format
  if (scheme == "nekoray") {
    auto link = QUrl(str);
    if (!link.isValid()) {
      goto ret_loop;
    }
    ent = Configs::ProfileManager::NewProxyEntity(link.host());
    if (!ent->isValid()) {
      goto ret_loop;
    }
    if (!ent->unlock(ent->bean())->TryParseNekorayLink(link)) {
      goto ret_loop;
    };
  } else { // Other formats
    ent = Configs::ProfileManager::NewProxyEntity(scheme, true);
    if (!ent->isValid()){
      goto ret_loop;
    }
    auto bean = ent->unlock(ent->bean());
    auto ok = bean->TryParseLink(str);
    if (!ok) {
      goto ret_loop;
    }
  }

  if (ent == nullptr)
    goto ret_loop;

  // Fix
  RawUpdater_FixEnt(ent);

  // End
  AddProxy(ent);

  goto ret_loop;
}

void RawUpdater::updateSIP008(const QJsonObject &json) {
  for (auto o : json["servers"].toArray()) {
    auto out = o.toObject();
    if (out.isEmpty() || out["server"].toString().trimmed().isEmpty() ||
        out["server_port"].toVariant().toInt()<1 || out["server_port"].toVariant().toInt()>65535 ||
        out["method"].toString().isEmpty()) {
      MW_show_log("invalid server object");
      continue;
    }

    auto ent = Configs::ProfileManager::NewProxyEntity("shadowsocks");
    auto ok = ent->unlock(ent->ShadowSocksBean())->TryParseFromSIP008(out);
    if (ok) {
      AddProxy(ent);
    }
  }
}

namespace {

// One outbound of a sing-box json that turned into a profile.
struct SingBoxItem {
  std::shared_ptr<Configs::ProxyEntity> ent;
  QString tag;
  QString detour;
  // index of the item this one is dialed through, -1 for none
  int next = -1;
  // some other item is dialed through this one
  bool referenced = false;
};

std::shared_ptr<Configs::ProxyEntity> ParseSingBoxOutbound(QJsonObject &out) {
  QString out_type = out["type"].toString();

  if (out_type.isEmpty() && !out["protocol"].toString().isEmpty()) {
    out = convertV2RayNToSingBox(out);
    out_type = out["type"].toString();
  }

  auto ent = Configs::ProfileManager::NewProxyEntity(out_type, true);
  if (!ent->isValid()) {
    return nullptr;
  }
  auto bean = ent->unlock(ent->bean());
  if (!bean->TryParseJson(out)) {
    return nullptr;
  }
  RawUpdater_FixEnt(ent);
  return ent;
}

// Fills next/referenced from "detour". A detour that leads nowhere we can
// follow (another tag that is not a profile, direct, itself, a loop) is
// dropped, the outbound then stays a plain profile like it always was.
// Returns true when at least one outbound is dialed through another one.
bool ResolveSingBoxDetours(QList<SingBoxItem> &items) {
  QMap<QString, int> byTag;
  for (int i = 0; i < items.size(); i++) {
    if (items[i].tag.isEmpty() || byTag.contains(items[i].tag)) continue;
    byTag.insert(items[i].tag, i);
  }

  for (int i = 0; i < items.size(); i++) {
    const QString detour = items[i].detour;
    if (detour.isEmpty()) continue;
    auto it = byTag.constFind(detour);
    if (it == byTag.constEnd()) {
      if (detour != "direct") {
        MW_show_log("[Chain] Unknown detour ignored");
      }
    } else if (it.value() == i) {
      MW_show_log("[Chain] Self reference ignored");
    } else {
      items[i].next = it.value();
    }
  }

  for (int i = 0; i < items.size(); i++) {
    QList<int> path;
    for (int cur = i; cur >= 0; cur = items[cur].next) {
      if (path.contains(cur)) {
        MW_show_log("[Chain] Detour loop ignored");
        for (int k : path) items[k].next = -1;
        break;
      }
      path << cur;
    }
  }

  bool any = false;
  for (int i = 0; i < items.size(); i++) {
    if (items[i].next < 0) continue;
    items[items[i].next].referenced = true;
    any = true;
  }
  return any;
}

} // namespace

// Imports outbounds that are dialed through each other as hops plus chains.
// Returns false, having stored nothing, when the input has no such outbounds;
// the plain import of every outbound then takes over.
bool RawUpdater::updateSingBoxChains(const QJsonArray &items,
                                     const QJsonObject &json,
                                     const QString &name) {
  // Worth parsing only when a detour names an outbound of this input that
  // can carry traffic; a tag alone, such as "direct", says nothing.
  QSet<QString> carriers;
  for (auto o : items) {
    const auto out = o.toObject();
    auto type = out["type"].toString();
    if (type.isEmpty()) type = out["protocol"].toString();
    if (type == "direct" || type == "block" || type == "dns" ||
        type == "freedom" || type == "blackhole") {
      continue;
    }
    const auto tag = out["tag"].toString();
    if (!tag.isEmpty()) carriers.insert(tag);
  }
  bool has_detour = false;
  for (auto o : items) {
    if (carriers.contains(o.toObject()["detour"].toString())) {
      has_detour = true;
      break;
    }
  }
  if (!has_detour) {
    return false;
  }

  QList<SingBoxItem> parsed;
  for (auto o : items) {
    auto out = o.toObject();
    if (out.isEmpty()) {
      continue;
    }

    auto ent = ParseSingBoxOutbound(out);
    if (ent == nullptr) {
      continue;
    }
    SingBoxItem item;
    item.ent = ent;
    item.tag = out["tag"].toString();
    item.detour = out["detour"].toString();
    parsed << item;
  }

  if (!ResolveSingBoxDetours(parsed)) {
    return false;
  }

  // Outbounds nobody is dialed through are what the user picks: either a
  // plain profile, or the end of a chain. Everything on the way to the end of
  // a chain is a hop. The first of them is the main entry: sing-box's default
  // (the first outbound when route.final is unset), except that hops are
  // skipped.
  QList<int> exits;
  for (int i = 0; i < parsed.size(); i++) {
    if (!parsed[i].referenced) exits << i;
  }
  if (exits.isEmpty()) {
    return false;
  }
  const int main_exit = exits.first();

  const QString remarks = name.isEmpty() ? json["remarks"].toString() : name;
  ChainImport unit;
  QList<std::shared_ptr<Configs::ProxyEntity>> plain;
  QList<std::shared_ptr<Configs::ProxyEntity>> hops;
  QSet<int> hop_done;

  for (int exit : exits) {
    const bool is_main = exit == main_exit;
    const auto &tag = parsed[exit].tag;
    QString title = remarks.isEmpty() ? tag : remarks;
    if (!is_main && !remarks.isEmpty() && !tag.isEmpty()) {
      title += " / " + tag;
    }

    if (parsed[exit].next < 0) {
      parsed[exit].ent->name = title;
      plain << parsed[exit].ent;
      unit.order << parsed[exit].ent;
      continue;
    }

    // in to out: the hop the client dials first, then the ones behind it
    QList<int> path;
    for (int cur = exit; cur >= 0; cur = parsed[cur].next) path.prepend(cur);

    QMap<QString, int> type_count;
    for (int i : path) type_count[parsed[i].ent->type]++;

    ChainImport::Chain chain;
    if (title.isEmpty()) title = QObject::tr("Chain Proxy");
    chain.ent = Configs::ProfileManager::NewProxyEntity("chain");
    chain.ent->name = title;
    // The name follows the order of the input, the entry does not: an update
    // finds the chain it replaces by the remarks and the tag of its end.
    if (!tag.isEmpty()) {
      chain.ent->unlock(chain.ent->ChainBean())->import_key =
          QJsonDocument(QJsonArray{remarks, tag}).toJson(QJsonDocument::Compact);
    }
    if (is_main) {
      chain.ent->display_type = QObject::tr("Chain Proxy") + " (main)";
    }
    for (int i : path) {
      auto &hop = parsed[i];
      chain.hops << hop.ent;
      if (hop_done.contains(i)) continue;
      hop_done.insert(i);
      QString label = hop.ent->type;
      if (type_count[label] > 1 && !hop.tag.isEmpty()) label += " " + hop.tag;
      hop.ent->name = title + " / " + label;
      hop.ent->chain_link = true;
      hops << hop.ent;
    }
    unit.chains << chain;
    unit.order << chain.ent;
  }

  for (const auto &ent : plain) AddProxy(ent);
  for (const auto &ent : hops) {
    AddProxy(ent);
    unit.order << ent;
  }
  chain_imports << unit;
  return true;
}

void RawUpdater::updateSingBox(const QJsonObject &json, const QString &name) {
  auto outbounds = json["outbounds"].toArray();
  auto endpoints = json["endpoints"].toArray();
  QJsonArray items;
  for (auto &&outbound : outbounds) {
    if (!outbound.isObject())
      continue;
    const auto out = outbound.toObject();
    if (!out["protocol"].toString().isEmpty() && !out.contains("type")) {
      const auto variants = expandXray(out);
      int index=0;
      for (const auto &variant:variants) {
        auto node=convertV2RayNToSingBox(variant.toObject());
        if (!remoteNode(node)) continue;
        if (variants.size()>1) {
          auto label=name.isEmpty()?node["tag"].toString():name;
          if(label.isEmpty())label=node["server"].toString();
          node["tag"]=label+QString(" · %1").arg(++index);
        }
        items.append(node);
      }
    } else {
      const auto type=out["type"].toString();
      if ((type=="http" || type=="socks" || type=="vless" || type=="vmess" ||
           type=="trojan" || type=="shadowsocks") && !remoteNode(out)) continue;
      items.append(out);
    }
  }
  for (auto &&endpoint : endpoints) {
    if (!endpoint.isObject())
      continue;
    items.append(endpoint.toObject());
  }

  if (allow_chains && updateSingBoxChains(items, json, name)) {
    return;
  }

  for (auto o : items) {
    auto out = o.toObject();
    if (out.isEmpty()) {
      MW_show_log(QString("invalid outbound of type: ") +
                  QJsonType2QString(o.type()));
      continue;
    }

    std::shared_ptr<Configs::ProxyEntity> ent;
    std::shared_ptr<Configs::AbstractBean> bean;
    QString out_type = out["type"].toString();

    if (out_type.isEmpty() && !out["protocol"].toString().isEmpty()) {
      out = convertV2RayNToSingBox(out);
      out_type = out["type"].toString();
    }

    // All Types
    {
      ent = Configs::ProfileManager::NewProxyEntity(out_type, true);
      if (!ent->isValid()){
        continue;
      }
      bean = ent->unlock(ent->bean());
      auto ok = bean->TryParseJson(out);
      if (!ok) {
        continue;
      }
    }

    if (ent == nullptr)
      continue;

    if (!name.isEmpty() && items.size() == 1) {
      ent->name = name;
    }

    RawUpdater_FixEnt(ent);

    AddProxy(ent);
  }
}

int RawUpdater::ProfileId(
    const std::shared_ptr<Configs::ProxyEntity> &ent) const {
  if (ent->id >= 0) return ent->id;
  auto it = ignore_map.constFind(Configs::ProfileFilterKey(ent, false));
  if (it == ignore_map.constEnd() || it.key().key == nullptr) return -1;
  return it.key().key->id;
}

void RawUpdater::FinalizeChains() {
  const int gid =
      gid_add_to < 0 ? Configs::dataStore->current_group : gid_add_to;
  auto group = Configs::profileManager->GetGroup(gid);
  // existing profiles whose role or label this update changes
  QList<std::shared_ptr<Configs::ProxyEntity>> changed;
  // what the chains of this update go through
  QSet<int> hop_ids;
  // chains with hops no old chain has, stored once every exact match is known
  QList<std::shared_ptr<Configs::ProxyEntity>> pending;

  for (const auto &unit : chain_imports) {
    for (const auto &chain : unit.chains) {
      QList<int> ids;
      for (const auto &hop : chain.hops) {
        const int id = ProfileId(hop);
        if (id < 0) break;
        ids << id;
      }
      if (ids.size() != chain.hops.size()) {
        MW_show_log("[Chain] A hop was not stored, the chain is skipped");
        continue;
      }
      chain.ent->unlock(chain.ent->ChainBean())->list = ids;
      for (int id : ids) hop_ids.insert(id);

      // Same hops again: the chain is already there, only its place in the
      // input may have moved.
      if (!AddProxy(chain.ent)) {
        auto kept = ignore_map.constFind(Configs::ProfileFilterKey(chain.ent, false));
        const auto &old = kept != ignore_map.constEnd() ? kept.key().key : nullptr;
        if (old != nullptr && (old->name != chain.ent->name ||
                               old->display_type != chain.ent->display_type)) {
          old->name = chain.ent->name;
          old->display_type = chain.ent->display_type;
          changed << old;
        }
        continue;
      }
      pending << chain.ent;
    }
  }

  // Hops changed under the chain of the same entry: keep its id, routing
  // rules and the running profile point at it. Exact matches are claimed by
  // now, so an unchanged chain is never taken over. Two old or two new chains
  // of one entry (inputs of one subscription may repeat remarks and tags)
  // leave it open which one is meant, so none is taken.
  QMap<QString, int> pending_keys;
  for (const auto &ent : pending) pending_keys[ent->ChainBean()->import_key]++;
  QSet<std::shared_ptr<Configs::ProxyEntity>> fresh;
  for (const auto &ent : pending) {
    const auto key = ent->ChainBean()->import_key;
    QList<QMap<Configs::ProfileFilterKey, bool>::iterator> candidates;
    for (auto it = ignore_map.begin();
         !key.isEmpty() && pending_keys[key] == 1 && it != ignore_map.end(); ++it) {
      const auto &old = it.key().key;
      if (it.value() || old == nullptr || old->type != "chain" ||
          old->gid != gid || old->ChainBean() == nullptr ||
          old->ChainBean()->import_key != key) {
        continue;
      }
      candidates << it;
    }
    bool replaced = false;
    if (candidates.size() == 1 &&
        Configs::profileManager->ReplaceProfile(candidates.first().key().key->id,
                                                ent)) {
      candidates.first().value() = true;
      replaced = true;
      MW_show_log("[Chain] Hops updated");
    }
    if (replaced) {
      proxies.removeOne(ent);
    } else {
      Configs::profileManager->AddProfile(ent, gid);
      fresh << ent;
    }
  }

  // chain first, then the other entries, the hops last; what this run
  // stores moves, older profiles keep their place
  for (const auto &unit : chain_imports) {
    QList<int> want;
    for (const auto &ent : unit.order) {
      const bool is_fresh =
          ent->type == "chain" ? fresh.contains(ent) : proxies.contains(ent);
      if (is_fresh && ent->id >= 0) want << ent->id;
    }
    if (group == nullptr || want.isEmpty()) continue;
    Configs::profileManager->lock();
    auto &profiles = group->profiles;
    QList<qsizetype> positions;
    for (int id : want) {
      auto at = profiles.indexOf(id);
      if (at >= 0) positions << at;
    }
    if (positions.size() == want.size()) {
      std::sort(positions.begin(), positions.end());
      for (qsizetype k = 0; k < positions.size(); k++) {
        profiles[positions[k]] = want[k];
      }
      group->Save();
    }
    Configs::profileManager->unlock();
  }
  chain_imports.clear();

  // A profile this update reuses keeps its id, but takes the role the input
  // gives it now: a hop exactly when a chain of this update goes through it.
  for (auto it = ignore_map.constBegin(); it != ignore_map.constEnd(); ++it) {
    const auto &old = it.key().key;
    if (!it.value() || old == nullptr || old->type == "chain") continue;
    const bool hop = hop_ids.contains(old->id);
    if (old->chain_link == hop) continue;
    old->chain_link = hop;
    changed << old;
  }
  if (changed.isEmpty()) return;
  Configs::profileManager->lock();
  for (const auto &ent : changed) ent->Save();
  Configs::profileManager->unlock();
}

bool RawUpdater::updateWireguardFileConfig(const QString &str) {
  auto ent = Configs::ProfileManager::NewProxyEntity("wireguard");
  auto ok = ent->unlock(ent->WireguardBean())->parseWgConfig(str);
  if (!ok)
    return false;
  AddProxy(ent);
  return true;
}


// Mihomo stores a base64 ECHConfigList; sing-box expects ECH CONFIGS PEM.
static bool ParseClashEch(Configs::V2rayStreamSettings *stream,
                          const YAML::Node &ech) {
  if (!ech.IsDefined()) return true;
  if (!ech.IsMap()) return false;
  try {
    const auto enabled = ech["enable"];
    const bool enable_ech = enabled.IsDefined() ? enabled.as<bool>() : false;
    const auto config = ech["config"];
    if (config.IsDefined() && !config.IsScalar()) return false;
    const QString encoded = config.IsDefined()
                                ? QString::fromStdString(config.as<std::string>())
                                : QString();
    QString ech_config;
    if (!encoded.isEmpty()) {
      // Go's standard base64 decoder permits CR/LF, but requires padding.
      QString normalized = encoded;
      normalized.remove('\r').remove('\n');
      const auto decoded = DecodeB64IfValid(normalized);
      const bool valid_config = normalized.size() % 4 == 0 && !decoded.isEmpty();
      if (enable_ech && !valid_config) return false;
      // Mihomo ignores config while ECH is disabled. Retain invalid disabled
      // text without silently changing it into DNS-only ECH.
      ech_config = "-----BEGIN ECH CONFIGS-----\n" +
                   (valid_config ? QString::fromLatin1(decoded.toBase64()) : encoded) +
                   "\n-----END ECH CONFIGS-----\n";
    }
    const auto query = ech["query-server-name"];
    if (query.IsDefined() && !query.IsScalar()) return false;
    const QString query_server_name = query.IsDefined()
                                          ? QString::fromStdString(query.as<std::string>())
                                          : QString();
    // Keep disabled and DNS-only ECH distinct; commit only validated fields.
    stream->enable_ech = enable_ech;
    stream->ech_config = ech_config;
    stream->query_server_name = query_server_name;
    return true;
  } catch (const YAML::Exception &) {
    return false;
  }
}

// https://wiki.metacubex.one/en/config/proxies
bool RawUpdater::updateClash(const QString &str) {
  try {
    // Disable YAML aliases/tags and bound nesting before invoking yaml-cpp.
    if(str.contains(QRegularExpression(R"((?:^|[\s,\[\{])(?:[&*!][^\s]+))")))return true;
    int depth=0;
    for(auto c:str){
      if(c=='[' || c=='{'){if(++depth>64)return true;}
      else if(c==']' || c=='}')depth=qMax(0,depth-1);
    }
    if(str.contains(QRegularExpression(R"((?m)^[ \t]{129})")))return true;
    YAML::Node yaml_node = YAML::Load(str.toStdString());
    YAML::Node proxies   = yaml_node["proxies"];
    if(!proxies.IsSequence() || proxies.size()>MaxRecords)return true;
    if (proxies.IsNull()){
      return false;
    }
    bool ret = false;
    for (auto proxy : proxies) {
      #ifdef DEBUG_MODE
        qDebug() << "Clash iterating";
      #endif
      ret = true;
      auto type = Node2QString(proxy["type"]).toLower();
      auto type_clash = type;

      if (type == "ss" || type == "ssr")
        type = "shadowsocks";
      if (type == "socks5")
        type = "socks";

      auto ent = Configs::ProfileManager::NewProxyEntity(type);
      if (!ent->isValid())
        continue;
      bool needFix = false;

      // common
      ent->name = Node2QString(proxy["name"]);
      ent->serverAddress = Node2QString(proxy["server"]);
      ent->serverPort = Node2Int(proxy["port"]);

      if (type_clash == "ss") {
        auto bean = ent->unlock(ent->ShadowSocksBean());
        bean->method = Node2QString(proxy["cipher"]).replace("dummy", "none");
        bean->password = Node2QString(proxy["password"]);

        // UDP over TCP
        if (Node2Bool(proxy["udp-over-tcp"])) {
          bean->uot = Node2Int(proxy["udp-over-tcp-version"]);
          if (bean->uot == 0)
            bean->uot = 2;
        }
        *bean->network = Node2QString(proxy["network"]);

        if (proxy["plugin"].IsDefined() && proxy["plugin-opts"].IsDefined()) {
          auto plugin_n = proxy["plugin"];
          auto pluginOpts_n = proxy["plugin-opts"];
          QStringList ssPlugin;
          auto plugin = Node2QString(plugin_n);
          if (plugin == "obfs") {
            ssPlugin << "obfs-local";
            ssPlugin << "obfs=" + Node2QString(pluginOpts_n["mode"]);
            ssPlugin << "obfs-host=" + Node2QString(pluginOpts_n["host"]);
          } else if (plugin == "v2ray-plugin") {
            auto mode = Node2QString(pluginOpts_n["mode"]);
            auto host = Node2QString(pluginOpts_n["host"]);
            auto path = Node2QString(pluginOpts_n["path"]);
            ssPlugin << "v2ray-plugin";
            if (!mode.isEmpty() && mode != "websocket")
              ssPlugin << "mode=" + mode;
            if (Node2Bool(pluginOpts_n["tls"]))
              ssPlugin << "tls";
            if (!host.isEmpty())
              ssPlugin << "host=" + host;
            if (!path.isEmpty())
              ssPlugin << "path=" + path;
            // clash only: skip-cert-verify
            // clash only: headers
            // clash: mux=?
          }
          bean->plugin = ssPlugin.join(";");
        }

        // sing-mux
        auto smux = NodeChild(proxy, {"smux"});
        if (!smux.IsNull() && Node2Bool(smux["enabled"]))
          bean->mux_state = 1;
        bean.reset();
      } else if (type == "socks") {
        auto bean = ent->unlock(ent->SocksBean());
        bean->username = Node2QString(proxy["username"]);
        bean->password = Node2QString(proxy["password"]);
        bean.reset();
      } else if (type == "http") {
        auto bean = ent->unlock(ent->HttpBean());
        bean->username = Node2QString(proxy["username"]);
        bean->password = Node2QString(proxy["password"]);
        if (type == "http" && Node2Bool(proxy["tls"])) {
          bean->stream->security = "tls";
          if (Node2Bool(proxy["skip-cert-verify"]))
            bean->stream->allow_insecure = true;
          bean->stream->sni = FIRST_OR_SECOND(
              Node2QString(proxy["sni"]), Node2QString(proxy["servername"]));
          bean->stream->alpn = Node2QStringList(proxy["alpn"]).join(",");
          bean->stream->utlsFingerprint =
              Node2QString(proxy["client-fingerprint"]);
          if (bean->stream->utlsFingerprint.isEmpty()) {
            bean->stream->utlsFingerprint = Configs::dataStore->utlsFingerprint;
          }

          auto reality = NodeChild(proxy, {"reality-opts"});
          if (reality.IsMap()) {
            bean->stream->reality_pbk = Node2QString(reality["public-key"]);
            bean->stream->reality_sid = Node2QString(reality["short-id"]);
          }
        }
        bean.reset();
      } else if (type == "trojan" || type == "vless") {
        needFix = true;
        auto bean = ent->unlock(ent->TrojanVLESSBean());
        if (type == "vless") {
          bean->flow = Node2QString(proxy["flow"]);
          bean->password = Node2QString(proxy["uuid"]);
          // meta packet encoding
          if (Node2Bool(proxy["packet-addr"])) {
            *bean->stream->packet_encoding = "packetaddr";
          } else {
            // For VLESS, default to use xudp
            *bean->stream->packet_encoding = "xudp";
          }
        } else {
          bean->password = Node2QString(proxy["password"]);
        }
        bean->stream->security = "tls";
        *bean->stream->network = Node2QString(proxy["network"], "tcp");
        bean->stream->sni = FIRST_OR_SECOND(Node2QString(proxy["sni"]),
                                            Node2QString(proxy["servername"]));
        bean->stream->alpn = Node2QStringList(proxy["alpn"]).join(",");
        bean->stream->allow_insecure = Node2Bool(proxy["skip-cert-verify"]);
        bean->stream->utlsFingerprint =
            Node2QString(proxy["client-fingerprint"]);
        if (bean->stream->utlsFingerprint.isEmpty()) {
          bean->stream->utlsFingerprint = Configs::dataStore->utlsFingerprint;
        }

        // sing-mux
        auto smux = NodeChild(proxy, {"smux"});
        if (!smux.IsNull() && Node2Bool(smux["enabled"]))
          bean->mux_state = 1;

        // opts
        auto ws = NodeChild(proxy, {"ws-opts", "ws-opt"});
        if (ws.IsMap()) {
          auto headers = ws["headers"];
          if (headers.IsMap()) {
            for (auto header : headers) {
              if (Node2QString(header.first).toLower() == "host") {
                if (header.second.IsScalar())
                  bean->stream->host = Node2QString(header.second);
                else if (header.second.IsSequence() &&
                         header.second[0].IsScalar())
                  bean->stream->host = Node2QString(header.second[0]);
                break;
              }
            }
          }
          bean->stream->path = Node2QString(ws["path"]);
          bean->stream->ws_early_data_length = Node2Int(ws["max-early-data"]);
          bean->stream->ws_early_data_name =
              Node2QString(ws["early-data-header-name"]);
        }

        auto grpc = NodeChild(proxy, {"grpc-opts", "grpc-opt"});
        if (grpc.IsMap()) {
          bean->stream->path = Node2QString(grpc["grpc-service-name"]);
        }

        if (type == "vless" && static_cast<QString>(*bean->stream->network) == "xhttp") {
          auto xhttp = NodeChild(proxy, {"xhttp-opts"});
          if (xhttp.IsMap()) {
            bean->stream->path = Node2QString(xhttp["path"]);
            bean->stream->host = Node2QString(xhttp["host"]);
            bean->stream->xhttp_mode =
                Node2QString(xhttp["mode"], bean->stream->xhttp_mode);
          }
        }

        auto reality = NodeChild(proxy, {"reality-opts"});
        if (reality.IsMap()) {
          bean->stream->reality_pbk = Node2QString(reality["public-key"]);
          bean->stream->reality_sid = Node2QString(reality["short-id"]);
        }
        bean.reset();
      } else if (type == "vmess") {
        needFix = true;
        auto bean = ent->unlock(ent->VMessBean());
        bean->uuid = Node2QString(proxy["uuid"]);
        bean->aid = Node2Int(proxy["alterId"]);
        bean->security = Node2QString(proxy["cipher"], bean->security);
        *bean->stream->network =
            Node2QString(proxy["network"], "tcp").replace("h2", "http");
        bean->stream->sni = FIRST_OR_SECOND(Node2QString(proxy["sni"]),
                                            Node2QString(proxy["servername"]));
        bean->stream->alpn = Node2QStringList(proxy["alpn"]).join(",");
        if (Node2Bool(proxy["tls"]))
          bean->stream->security = "tls";
        if (Node2Bool(proxy["skip-cert-verify"]))
          bean->stream->allow_insecure = true;
        bean->stream->utlsFingerprint =
            Node2QString(proxy["client-fingerprint"]);
        if (bean->stream->utlsFingerprint.isEmpty()) {
          bean->stream->utlsFingerprint = Configs::dataStore->utlsFingerprint;
        }

        // sing-mux
        auto smux = NodeChild(proxy, {"smux"});
        if (!smux.IsNull() && Node2Bool(smux["enabled"]))
          bean->mux_state = 1;

        // meta packet encoding
        if (Node2Bool(proxy["xudp"]))
          *bean->stream->packet_encoding = "xudp";
        if (Node2Bool(proxy["packet-addr"]))
          *bean->stream->packet_encoding = "packetaddr";

        // opts
        auto ws = NodeChild(proxy, {"ws-opts", "ws-opt"});
        if (ws.IsMap()) {
          auto headers = ws["headers"];
          if (headers.IsMap()) {
            for (auto header : headers) {
              if (Node2QString(header.first).toLower() == "host") {
                bean->stream->host = Node2QString(header.second);
                break;
              }
            }
          }
          bean->stream->path = Node2QString(ws["path"]);
          bean->stream->ws_early_data_length = Node2Int(ws["max-early-data"]);
          bean->stream->ws_early_data_name =
              Node2QString(ws["early-data-header-name"]);
          // for Xray
          if (Node2QString(ws["early-data-header-name"]) ==
              "Sec-WebSocket-Protocol") {
            bean->stream->path += "?ed=" + Node2QString(ws["max-early-data"]);
          }
        }

        auto grpc = NodeChild(proxy, {"grpc-opts", "grpc-opt"});
        if (grpc.IsMap()) {
          bean->stream->path = Node2QString(grpc["grpc-service-name"]);
        }

        auto h2 = NodeChild(proxy, {"h2-opts", "h2-opt"});
        if (h2.IsMap()) {
          auto hosts = h2["host"];
          for (auto host : hosts) {
            bean->stream->host = Node2QString(host);
            break;
          }
          bean->stream->path = Node2QString(h2["path"]);
        }
        auto tcp_http = NodeChild(proxy, {"http-opts", "http-opt"});
        if (tcp_http.IsMap()) {
          *bean->stream->network = "tcp";
          bean->stream->header_type = "http";
          auto headers = tcp_http["headers"];
          if (headers.IsMap()) {
            for (auto header : headers) {
              if (Node2QString(header.first).toLower() == "host") {
                bean->stream->host = Node2QString(header.second);
                break;
              }
            }
          }
          auto paths = tcp_http["path"];
          if (paths.IsScalar())
            bean->stream->path = Node2QString(paths);
          else if (paths.IsSequence() && paths[0].IsScalar())
            bean->stream->path = Node2QString(paths[0]);
        }
        bean.reset();
      } else if (type == "anytls" || type == "shadowtls") {
        std::shared_ptr<Configs::AbstractBean> bean_common;
        needFix = true;
        std::shared_ptr<Configs::V2rayStreamSettings> stream;
        if (type == "anytls") {
          auto bean = ent->unlock(ent->AnyTLSBean());
          bean->password = Node2QString(proxy["password"]);
          stream = bean->stream;
          bean_common = bean;
        } else {
          auto bean = ent->unlock(ent->ShadowTLSBean());
          bean->password = Node2QString(proxy["password"]);
          bean->shadowtls_version = Node2Int(proxy["version"]);
          stream = bean->stream;
          bean_common = bean;
        }
        stream->security = "tls";
        if (Node2Bool(proxy["skip-cert-verify"]))
          stream->allow_insecure = true;
        stream->sni = FIRST_OR_SECOND(Node2QString(proxy["sni"]),
                                      Node2QString(proxy["servername"]));
        stream->alpn = Node2QStringList(proxy["alpn"]).join(",");
        stream->utlsFingerprint = Node2QString(proxy["client-fingerprint"]);
        if (stream->utlsFingerprint.isEmpty()) {
          stream->utlsFingerprint = Configs::dataStore->utlsFingerprint;
        }

        auto reality = NodeChild(proxy, {"reality-opts"});
        if (reality.IsMap()) {
          stream->reality_pbk = Node2QString(reality["public-key"]);
          stream->reality_sid = Node2QString(reality["short-id"]);
        }
        bean_common.reset();
      } else if (type == "hysteria") {
        auto bean = ent->unlock(ent->QUICBean());

        bean->allowInsecure = Node2Bool(proxy["skip-cert-verify"]);
        auto alpn = Node2QStringList(proxy["alpn"]);
        bean->caText = Node2QString(proxy["ca-str"]);
        if (!alpn.isEmpty())
          bean->alpn = alpn[0];
        bean->sni = Node2QString(proxy["sni"]);

        auto auth_str = FIRST_OR_SECOND(Node2QString(proxy["auth_str"]),
                                        Node2QString(proxy["auth-str"]));
        auto auth = Node2QString(proxy["auth"]);
        if (!auth_str.isEmpty()) {
          bean->authPayloadType = Configs::QUICBean::hysteria_auth_string;
          bean->authPayload = auth_str;
        }
        if (!auth.isEmpty()) {
          bean->authPayloadType = Configs::QUICBean::hysteria_auth_base64;
          bean->authPayload = auth;
        }
        bean->obfsPassword = Node2QString(proxy["obfs"]);

        if (Node2Bool(proxy["disable_mtu_discovery"]) ||
            Node2Bool(proxy["disable-mtu-discovery"]))
          bean->disableMtuDiscovery = true;
        bean->streamReceiveWindow = Node2Int(proxy["recv-window"]);
        bean->connectionReceiveWindow = Node2Int(proxy["recv-window-conn"]);

        auto upMbps = Node2QString(proxy["up"]).split(" ")[0].toInt();
        auto downMbps = Node2QString(proxy["down"]).split(" ")[0].toInt();
        if (upMbps > 0)
          bean->uploadMbps = upMbps;
        if (downMbps > 0)
          bean->downloadMbps = downMbps;

        auto ports = Node2QString(proxy["ports"]);
        if (!ports.isEmpty()) {
          QStringList serverPorts;
          ports.replace("/", ",");
          for (const QString &port : ports.split(",", Qt::SkipEmptyParts)) {
            if (port.isEmpty()) {
              continue;
            }
            QString modifiedPort = port;
            modifiedPort.replace("-", ":");
            serverPorts.append(modifiedPort);
          }
          bean->serverPorts = serverPorts;
        }
        bean.reset();
      } else if (type == "hysteria2") {
        auto bean = ent->unlock(ent->QUICBean());

        bean->allowInsecure = Node2Bool(proxy["skip-cert-verify"]);
        bean->caText = Node2QString(proxy["ca-str"]);
        bean->sni = Node2QString(proxy["sni"]);

        bean->obfsPassword = Node2QString(proxy["obfs-password"]);
        bean->password = Node2QString(proxy["password"]);

        bean->uploadMbps = Node2QString(proxy["up"]).split(" ")[0].toInt();
        bean->downloadMbps = Node2QString(proxy["down"]).split(" ")[0].toInt();

        auto ports = Node2QString(proxy["ports"]);
        if (!ports.isEmpty()) {
          QStringList serverPorts;
          ports.replace("/", ",");
          for (const QString &port : ports.split(",", Qt::SkipEmptyParts)) {
            if (port.isEmpty()) {
              continue;
            }
            QString modifiedPort = port;
            modifiedPort.replace("-", ":");
            serverPorts.append(modifiedPort);
          }
          bean->serverPorts = serverPorts;
        }
        bean.reset();
      } else if (type == "tuic") {
        auto bean = ent->unlock(ent->QUICBean());

        bean->uuid = Node2QString(proxy["uuid"]);
        bean->password = Node2QString(proxy["password"]);

        if (Node2Int(proxy["heartbeat-interval"]) != 0) {
          bean->heartbeat =
              QString::number(Node2Int(proxy["heartbeat-interval"])) + "ms";
        }

        bean->udpRelayMode =
            Node2QString(proxy["udp-relay-mode"], bean->udpRelayMode);
        bean->congestionControl = Node2QString(proxy["congestion-controller"],
                                               bean->congestionControl);

        bean->disableSni = Node2Bool(proxy["disable-sni"]);
        bean->zeroRttHandshake = Node2Bool(proxy["reduce-rtt"]);
        bean->allowInsecure = Node2Bool(proxy["skip-cert-verify"]);
        bean->alpn = Node2QStringList(proxy["alpn"]).join(",");
        bean->caText = Node2QString(proxy["ca-str"]);
        bean->sni = Node2QString(proxy["sni"]);

        if (Node2Bool(proxy["udp-over-stream"]))
          bean->uos = true;

        if (!Node2QString(proxy["ip"]).isEmpty()) {
          if (bean->sni.isEmpty())
            bean->sni = bean->entity->serverAddress;
          bean->entity->serverAddress = Node2QString(proxy["ip"]);
        }
        bean.reset();
      } else {
        continue;
      }

      {
        auto bean = ent->unlock(ent->bean());
        auto stream = Configs::GetStreamSettings(bean.get());
        if (stream && stream->security == "tls" &&
            !ParseClashEch(stream, proxy["ech-opts"])) {
          MW_show_log("invalid Clash ECH options");
          continue;
        }
      }

      if (needFix)
        RawUpdater_FixEnt(ent);

      AddProxy(ent);
    }
    return ret;
  } catch (const YAML::Exception &ex) {
    //         runOnUiThread([=,this] {
  //  qDebug() << ("YAML Exception") << ex.what();
    //       });
    return false;
  }
  return true;
}

bool RawUpdater::AddProxy(std::shared_ptr<Configs::ProxyEntity> ent){
  if (!ent || !ent->isValid() || ent->type=="extracore") return false;
  if ((ent->type=="socks" || ent->type=="http" || ent->type=="trojan" ||
       ent->type=="shadowsocks" || ent->type=="vless" || ent->type=="vmess") &&
      (ent->serverAddress.trimmed().isEmpty() || ent->serverPort<1 || ent->serverPort>65535))
    return false;
  auto key = Configs::ProfileFilterKey(ent, false);
  if (ignore_map.contains(key)){
    ignore_map[key] = true;
    return false;
  } else {
    proxies << ent;
    return true;
  }
};

static QMutex importMutex;

static void removeExactDuplicates(RawUpdater &parser){
  if(!parser.chain_imports.isEmpty() || parser.proxies.size()<2)return;
  decltype(parser.proxies) unique;
  Configs::ProfileFilter::Uniq(parser.proxies,unique,false,false);
  parser.proxies=std::move(unique);
}

bool GroupUpdater::setGroupHwid(const std::shared_ptr<Configs::Group> &group, bool enabled) {
  if (!group || group->archive || !group->is_subscription) return false;
  auto extra=group->getExtraUnlocked();
  const auto origin=hwidOrigin(QUrl(extra->url));
  if (origin.isEmpty()) return false;
  const auto previousScope=extra->hwid_scope;
  const bool previousEnabled=extra->enable_hwid;
  extra->hwid_scope=enabled ? origin : QStringLiteral("off");
  // Older imports saved a deny in the custom header settings. Only an
  // explicit choice for this subscription may change it.
  if (extra->enable_custom_headers) extra->enable_hwid=enabled;
  if (extra->Save()) return true;
  extra->hwid_scope=previousScope;
  extra->enable_hwid=previousEnabled;
  return false;
}

void GroupUpdater::ImportPaste(const QString &text,bool remote,
    const std::function<void(std::shared_ptr<Configs::Group>)> &after,
    const std::function<void()> &finish, bool grantHwid){
  auto fail=[finish](QString error){subscriptionError(error);if(finish)finish();};
  if(remote){
    const auto url=canonicalLink(text);
    if(url.isEmpty())return fail(tr("Не удалось прочитать адрес HTTPS."));
    std::shared_ptr<Configs::Group> match;
    for(const auto &[id,g]:Configs::profileManager->groups){
      if(!g || !g->is_subscription || canonicalLink(g->getExtra()->url)!=url)continue;
      if(g->archive || match)return fail(tr("Найдены несколько групп или архивная подписка. Выберите группу вручную."));
      match=g;
    }
    auto create=[](bool *ok,bool *add,const QString&){*ok=*add=true;return QString{};};
    if(match){
      if(grantHwid && !setGroupHwid(match,true))return fail(tr("Не удалось сохранить разрешение на отправку HWID."));
      AsyncUpdateGroup(match,[after](auto group){
        after(group);
        MW_dialog_message("SubUpdater","select-group:"+QString::number(group->id));
      },create,finish);
    }else{
      // Inherit the global setting unless the user opted in for this URL.
      runOnNewThread([=,this]{
        int gid=-1;
        Update([&](auto group){
          gid=group->id;
          after(group);
        },url,-1,true,true,{},{},false,grantHwid);
        if(gid>=0)MW_dialog_message("SubUpdater","select-group:"+QString::number(gid));
        emit asyncUpdateCallback(gid);
        if(finish)finish();
      });
    }
    return;
  }
  const int destination=Configs::dataStore->current_group;
  runOnNewThread([=,this]{
    auto done=qScopeGuard([&]{if(finish)finish();});
    QMutexLocker lock(&importMutex);
    auto group=Configs::profileManager->GetGroup(destination);
    if(!group || group->archive || group->is_subscription){
      group=nullptr;
      for(const auto &[id,g]:Configs::profileManager->groups)
        if(g && !g->archive && !g->is_subscription && g->name=="Импорт"){group=g;break;}
    }
    RawUpdater parser;
    if(group)for(auto id:group->profiles){
      if(auto p=Configs::profileManager->GetProfile(id))parser.ignore_map[Configs::ProfileFilterKey(p,false)]=false;
    }
    parser.update(text);
    removeExactDuplicates(parser);
    if(parser.proxies.size()>MaxRecords)return subscriptionError(tr("Слишком много серверов."));
    if(parser.proxies.isEmpty() && !parser.ignore_map.values().contains(true))
      return subscriptionError(tr("Нет поддерживаемых серверов. Проверьте формат и параметры."));
    if(!group){
      group=Configs::ProfileManager::NewGroup();group->name="Импорт";
      if(!Configs::profileManager->AddGroup(group))return subscriptionError(tr("Не удалось создать группу."));
    }
    parser.gid_add_to=group->id;
    const auto before=group->profiles.size();
    if(!Configs::profileManager->AddProfileBatch(parser.proxies,group->id,true))
      return subscriptionError(tr("Не удалось сохранить серверы."));
    parser.FinalizeChains();
    MW_dialog_message("SubUpdater",QString("local-import:%1:%2:%3").arg(group->id).arg(group->profiles.size()-before).arg(group->profiles.size()));
    emit asyncUpdateCallback(group->id);
  });
}

void GroupUpdater::AsyncUpdateGroup(
    std::shared_ptr<Configs::Group> group,
    const std::function<void(std::shared_ptr<Configs::Group>)> PreFinishJob,
    const std::function<QString(bool*,bool*,const QString&)> &info,
    const std::function<void()> &finish,
    const std::function<std::shared_ptr<const Configs::GroupExtra>(
        std::shared_ptr<const Configs::GroupExtra>)> &updater
){
    if (group->is_subscription){
        auto extra = group->getExtra();
        bool custom_payload = extra->enable_custom_payload;
        if (custom_payload && updater != nullptr){
            auto & javascript = extra->javascript_payload;
            if (!javascript.isEmpty()){
                extra = updater(extra);
            }
        }
        QByteArray payload = {};
        const bool headers_enabled = extra->enable_custom_headers;
        QMap<QString, QString> headers;
        // Never accept a device identity from a custom request header.
        if (headers_enabled){
            for (auto [key, value] : asKeyValueRange(extra->custom_headers)){
                headers.insert(key, value.toString());
            }
        }
        if (custom_payload){
            payload = extra->text_payload.toUtf8();
        }
        AsyncUpdate(PreFinishJob, extra->url, info, group->id, finish, headers, payload, headers_enabled && !extra->enable_hwid);
    }
};

//
void GroupUpdater::AsyncUpdate(
    const std::function<void(std::shared_ptr<Configs::Group>)> PreFinishJob,
    const QString &str,
    const std::function<QString(bool *, bool *, const QString &)> &info,
    int _sub_gid, const std::function<void()> &finish,
    const QMap<QString, QString> &headers,
    const QByteArray & array, bool no_hwid) {
  auto content = str.trimmed();
  bool asURL = false;
  bool createNewGroup = false;
  QString groupName = "";

  if (_sub_gid < 0 &&
      (content.startsWith("http://") || content.startsWith("https://") || content.startsWith("happ://"))) {
    bool ok = false;
    groupName = info(&ok, &createNewGroup, content);
    asURL = true;
    if (ok == false) {
      return;
    }
    if (!createNewGroup && groupName == "link") {
      asURL = false;
    }
  }

  runOnNewThread([=, this] {
    auto gid = _sub_gid;
    if (createNewGroup) {
      auto group = Configs::ProfileManager::NewGroup();
      group->name = groupName.isEmpty() ? QUrl(content).host() : groupName;
      group->is_subscription = true;
      Configs::profileManager->AddGroup(group);
      auto extra = group->getExtraUnlocked();

      extra->url = content;
      if(no_hwid){extra->enable_custom_headers=true;extra->enable_hwid=false;}
      gid = group->id;
    }
    bool completed = false;
    Update([&](auto group) {
      completed = true;
      PreFinishJob(group);
    }, str, gid, asURL, createNewGroup && groupName.isEmpty(),
           headers, array, no_hwid);
    if (!completed && !createNewGroup && gid>=0)
      MW_dialog_message("SubUpdater", "failed-group:" + QString::number(gid));
    if (createNewGroup) {
      if (completed)
        MW_dialog_message("SubUpdater", "select-group:" + QString::number(gid));
      else
        Configs::profileManager->DeleteGroup(gid);
    }
    emit asyncUpdateCallback(gid);
    if (finish != nullptr)
      finish();
  });
}

/*

*/

void GroupUpdater::Update(
    const std::function<void(std::shared_ptr<Configs::Group>)> PreFinishJob,
    const QString &_str, int _sub_gid, bool _not_sub_as_url, bool _auto_name,
    const QMap<QString, QString> &headers,
    const QByteArray & array, bool no_hwid, bool grantHwid) {
  //
  QMutexLocker lock(&importMutex);
  Configs::dataStore->imported_count = 0;
  auto rawUpdater = std::make_unique<RawUpdater>();
  rawUpdater->gid_add_to = _sub_gid;

  //
  QString sub_user_info, pendingTitle;
  QString permissionHint;
  bool asURL = _sub_gid >= 0 || _not_sub_as_url;
  auto content = _str.trimmed();

  if (content.startsWith("happ://")) {
    const auto parsed=parsePaste(content);
    if(!parsed.remote)return subscriptionError(QObject::tr("Требуется открытый адрес HTTPS."));
    content=parsed.text;
    asURL=true;
  }

  auto originalUrl = content;
  auto group = Configs::profileManager->GetGroup(_sub_gid);
  if (_sub_gid>=0 && (!group || group->archive))
    return subscriptionError(QObject::tr("Группа недоступна."));

  //
  if (asURL) {
    const QUrl endpoint(content, QUrl::StrictMode);
    auto groupName = endpoint.host();
    MW_show_log(">>>>>>>> " +
                QObject::tr("Requesting subscription: %1").arg(groupName));

    const bool buzz = isBuzzHost(endpoint);
    QString scope;
    if (group) {
      const auto extra=group->getExtra();
      no_hwid = no_hwid || (extra->enable_custom_headers && !extra->enable_hwid);
      scope=extra->hwid_scope;
    } else if (grantHwid) {
      scope=hwidOrigin(endpoint);
    }
    if (canonicalLink(content).isEmpty())
      return subscriptionError(QObject::tr("Для загрузки требуется корректная ссылка HTTPS."));
    QByteArray body;
    bool tooLarge=false;
    qsizetype received=0;
    QElapsedTimer timer;
    timer.start();
    cpr::Response reply;
    auto address=canonicalLink(content);
    const auto userAgent=Configs::dataStore->GetUserAgent();
    QSet<QString> visited;
    for(;;){
      visited.insert(address);
      body.clear();
      cpr::Session session;
      if (buzz) {
        if (!buzzEndpoint(endpoint))
          return subscriptionError(QObject::tr("Скопируйте прямую ссылку на подписку в личном кабинете провайдера."));
        const bool allowed = allowDevice(Configs::dataStore->sub_send_hwid, no_hwid, true,
            Configs::windowSettings && Configs::windowSettings->settings().value("flux/buzzId",false).toBool());
        if (!allowed) permissionHint = no_hwid
            ? QObject::tr(" В группе запрещён ID устройства. Проверьте настройки заголовков группы.")
            : QObject::tr(" Buzz может требовать ID. В меню «Подписки» разрешите «ID установки для Buzz» и повторите обновление.");
        QByteArray id;
        if (allowed) id = Configs::windowSettings ? buzzHwid(Configs::windowSettings->settings()) : buzzInstallationId();
        if (allowed && id.isEmpty())
          return subscriptionError(QObject::tr("Не удалось прочитать или сохранить ID установки рядом с Fluxy.exe."));
        Configs_network::BuildSession(endpoint.toString(QUrl::FullyEncoded), false, session,
            buzzHeaders(userAgent, id, QSysInfo::productType() == "windows" ? "Windows" : QSysInfo::productType(), QSysInfo::productVersion()));
      } else {
        const bool allowed=ordinaryHwidAllowed(Configs::dataStore->sub_send_hwid,no_hwid,scope,endpoint);
        if (!allowed) permissionHint=QObject::tr(" HWID не отправлен. При вставке ссылки отметьте «Отправлять HWID этой подписке».");
        auto safe=filteredHeaders(headers,false);
        for(auto it=safe.begin();it!=safe.end();){
          const auto key=it.key().trimmed().toLower();
          if(key=="host" || key=="user-agent" || key=="content-length" || key=="transfer-encoding" ||
             key=="proxy-authorization" || key.contains(':'))it=safe.erase(it);
          else ++it;
        }
        safe.insert("User-Agent",userAgent);
        Configs_network::BuildSession(address, allowed, session, safe, array);
      }
      session.SetVerifySsl(cpr::VerifySsl{true});
      session.SetRedirect(cpr::Redirect{false});
      const auto ms=25000-timer.elapsed();
      if(ms<=0)return subscriptionError(QObject::tr("Время загрузки истекло."));
      session.SetTimeout(cpr::Timeout{long(ms)});
      session.SetConnectTimeout(cpr::ConnectTimeout{8000});
      session.SetWriteCallback(cpr::WriteCallback{[&](std::string_view chunk,intptr_t){
        if(chunk.size()>size_t(MaxPayload-received)){tooLarge=true;return false;}
        received+=chunk.size();
        body.append(chunk.data(),qsizetype(chunk.size()));return true;
      }});
      reply = session.Get();
      if(tooLarge || reply.text.size()>MaxPayload)return subscriptionError(QObject::tr("Ответ больше 4 МБ. Список сохранён."));
      if (reply.error)
        return subscriptionError(QObject::tr("Ошибка сети при загрузке подписки. Серверы сохранены."));
      const auto code=reply.status_code;
      if(code<300 || code>=400)break;
      if(buzz || !array.isEmpty() || (code!=301 && code!=302 && code!=303 && code!=307 && code!=308))
        return subscriptionError(QObject::tr("Перенаправление заблокировано. Нужна прямая ссылка HTTPS.")+permissionHint);
      QString location;
      for(const auto &[key,val]:reply.header)
        if(QString::fromStdString(key).compare("Location",Qt::CaseInsensitive)==0)
          location=QString::fromStdString(val);
      const auto next=safeRedirect(QUrl(address),location);
      if(next.isEmpty())return subscriptionError(QObject::tr("Переход на другой адрес или небезопасную ссылку запрещён. Вставьте прямую ссылку HTTPS."));
      if(visited.size()>=4 || visited.contains(next))
        return subscriptionError(QObject::tr("Цикл или слишком много перенаправлений."));
      address=next;
    }
    if(reply.status_code==401 || reply.status_code==403)
      return subscriptionError(QObject::tr("Доступ запрещён. Проверьте авторизацию, срок подписки и лимит устройств.")+permissionHint);
    if(reply.status_code==404 || reply.status_code==410)
      return subscriptionError(QObject::tr("Ссылка недействительна или устарела."));
    if(reply.status_code==429)
      return subscriptionError(QObject::tr("Запросы ограничены. Повторите позже."));
    if (reply.status_code != 200)
      return subscriptionError(QObject::tr("Подписка недоступна (HTTP %1). Серверы сохранены.").arg(reply.status_code) + permissionHint);
    auto header=[&](const QString &name){
      for(const auto &[key,val]:reply.header)
        if(QString::fromStdString(key).compare(name,Qt::CaseInsensitive)==0)
          return QString::fromUtf8(val.data(),qMin<qsizetype>(val.size(),2048));
      return QString{};
    };
    if(body.isEmpty())body=QByteArray::fromStdString(reply.text);
    const auto prefix = body.trimmed().left(512).toLower();
    if (prefix.isEmpty() || prefix.startsWith("<") || prefix.contains("<!doctype html") || prefix.contains("<html") ||
        header("Content-Type").startsWith("text/html", Qt::CaseInsensitive))
      return subscriptionError(QObject::tr("Вместо серверов получена страница входа, веб-страница или пустой ответ. Скопируйте прямую ссылку на подписку.") + permissionHint);

    content = QString::fromUtf8(body);
    sub_user_info = header("Subscription-Userinfo");
    bool validLimit=false;
    const auto limit=header("X-Device-Limit").toInt(&validLimit);
    if(validLimit && limit>0)sub_user_info+=";device-limit="+QString::number(limit);

    {
      if (_auto_name){
        auto profileTitleRaw = header("Profile-Title");
        if (!profileTitleRaw.isEmpty()) {
          QString profileTitle = profileTitleRaw.trimmed();
          int counter = 0;
          while (profileTitle.startsWith("base64:") && counter < 33) {
            counter ++;
            auto b64 = profileTitle.mid(7).toUtf8();
            auto decoded = QByteArray::fromBase64(b64, QByteArray::OmitTrailingEquals);
            if (!decoded.isEmpty()) {
              profileTitle = QString::fromUtf8(decoded).trimmed();
            }
          }
          pendingTitle = profileTitle.contains("://") || profileTitle.contains('<') ? endpoint.host() : profileTitle.simplified().left(96);
        } else {
          pendingTitle = QUrl(originalUrl).host();
        }
      }
    }

    MW_show_log(
        "<<<<<<<< " +
        QObject::tr("Subscription request fininshed: %1").arg(groupName));
  }

  //
  //  QMap<Configs::ProfileFilterKey, bool> profile_map;

  /*
- Fix core dump (nullpointer exceptions)
- Improve table responsibility
- Improve ram usage
- Use LRU (Least Recently Used) cache for storing proxies
  */
  bool sub_clear = Configs::dataStore->sub_clear;
  rawUpdater->ignore_map.clear();
  QString change_text;
  QList<int> ProfilesToDrop;
  QSet<int> unresolvedIds;
  QJsonArray removed;
  int missing=0;
  auto recordMissing=[&](const auto &profile){
    ++missing;
    if(removed.size()<100)removed.append(profile->DisplayName().simplified().left(160));
  };

  if (group != nullptr) {
    // Retain profile IDs for large subscriptions as well.
    //
    if (!sub_clear) {
      for (auto id : group->profiles){
        auto profile = Configs::profileManager->GetProfile(id);
        // A failed lookup need not mean the stored profile is gone. Keep its ID
        // for a later retry, but never insert a null key into the matching map.
        if (profile == nullptr) {
          continue;
        }
        auto key = Configs::ProfileFilterKey(profile, false);
        // found duplicate profile
        if (rawUpdater->ignore_map.contains(key)){
          ProfilesToDrop << key.key->Id();
          change_text += "[-] " + key.key->DisplayTypeAndName() + "\n";
        }
        rawUpdater->ignore_map[ 
           key
        ] = false;
      }
    }

  }

  {
  auto count = rawUpdater->ignore_map.count() ;
  auto small_count = count < 150;
  MW_show_log(">>>>>>>> " + QObject::tr("Processing subscription data..."));
  rawUpdater->update(content);
  removeExactDuplicates(*rawUpdater);
  if(rawUpdater->proxies.size()>MaxRecords)return subscriptionError(QObject::tr("Слишком много серверов. Прежняя группа сохранена."));
  if (asURL && rawUpdater->proxies.isEmpty() && !rawUpdater->ignore_map.values().contains(true))
    return subscriptionError(QObject::tr("В подписке не распознано ни одного сервера. Прежний список сохранён.") + permissionHint);
  // A pasted subscription becomes persistent only after a successful parse.
  if(asURL && _auto_name && _sub_gid<0){
    for(const auto &[id,existing]:Configs::profileManager->groups){
      if(existing && existing->is_subscription && canonicalLink(existing->getExtra()->url)==originalUrl)
        return subscriptionError(QObject::tr("Эта подписка уже добавлена. Обновите группу."));
    }
    group=Configs::ProfileManager::NewGroup();
    group->name=pendingTitle.isEmpty()?QUrl(originalUrl).host():pendingTitle;
    group->is_subscription=true;
    if(!Configs::profileManager->AddGroup(group))
      return subscriptionError(QObject::tr("Не удалось создать группу."));
    _sub_gid=rawUpdater->gid_add_to=group->id;
    auto extra=group->getExtraUnlocked();
    extra->url=originalUrl;
    if(grantHwid)extra->hwid_scope=hwidOrigin(QUrl(originalUrl));
    if(no_hwid){extra->enable_custom_headers=true;extra->enable_hwid=false;}
  }
  if (group != nullptr) {
    if(Configs::profileManager->GetGroup(_sub_gid)!=group || group->archive)
      return subscriptionError(QObject::tr("Группа изменилась во время загрузки."));
    if (!pendingTitle.isEmpty()) group->name=pendingTitle;
    if (sub_clear) {
      // A full replacement assigns new IDs even to unchanged servers.
      QMap<Configs::ProfileFilterKey,bool> incoming;
      for(const auto &p:rawUpdater->proxies)if(p)incoming.insert(Configs::ProfileFilterKey(p,false),true);
      for(int id:group->profiles){
        auto p=Configs::profileManager->GetProfile(id);
        if(!p && id!=Configs::dataStore->started_id)unresolvedIds.insert(id);
        if(p&&!incoming.contains(Configs::ProfileFilterKey(p,false)))recordMissing(p);
      }
      // Keep old rows until their replacements have been written.
      ProfilesToDrop=group->profiles;
    }
    group->Save();
    auto extra = group->getExtraUnlocked();
    extra->sub_last_update = QDateTime::currentMSecsSinceEpoch() / 1000;
    extra->info = sub_user_info;
  }
  // Already on the subscription worker: finish writing beans before reporting
  // completion, so an immediate refresh can match the newly assigned IDs.
  if(!Configs::profileManager->AddProfileBatch(rawUpdater->proxies,
                                           rawUpdater->gid_add_to,group!=nullptr))
    return subscriptionError(QObject::tr("Группа недоступна. Обновление не применено."));
  rawUpdater->FinalizeChains();

  if (count > 0){
    for ( auto [key, save] : asKeyValueRange(rawUpdater->ignore_map) ){
      if (!save){
        recordMissing(key.key);
        ProfilesToDrop << key.key->Id();
        if (small_count){
          change_text += "[-] " + key.key->DisplayTypeAndName() + "\n";
        }
      }
    }
    change_text += QObject::tr("--- Dropt %1 proxies\n").arg(ProfilesToDrop.count());
  }
  MW_show_log(">>>>>>>> " + QObject::tr("Process complete, applying..."));
  if (group && !unresolvedIds.empty()) {
    // BatchDeleteProfiles skips missing records. After a successful full
    // replacement, unlink stale IDs without deleting any unreadable beans.
    group->profiles.removeIf([&](int id){
      return id!=Configs::dataStore->started_id && unresolvedIds.contains(id);
    });
    group->Save();
  }
  Configs::profileManager->BatchDeleteProfiles(ProfilesToDrop);
  }
  
  rawUpdater->ignore_map.clear();

  if (group != nullptr) {
    auto count = rawUpdater->proxies.count();
    // all is new profile
    if (count < 150){
      for (const auto &ent : rawUpdater->proxies) {
        change_text += "[+] " + ent->DisplayTypeAndName() + "\n";
      }
    } 
    change_text += QObject::tr("--- Added %1 proxies\n").arg(count);

    MW_show_log(QObject::tr("Подписка обновлена. Добавлено серверов: %1").arg(count));
    PreFinishJob(group);
    QJsonObject result{{"id",group->id},{"missing",missing},{"names",removed},
                       {"time",qint64(group->getExtra()->sub_last_update)}};
    MW_dialog_message("SubUpdater","summary:"+QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)));

    MW_dialog_message("SubUpdater", "finish-dingyue");
  } else {
    Configs::dataStore->imported_count = rawUpdater->proxies.count();
    MW_dialog_message("SubUpdater", "finish");
  }
}
} // namespace Subscription

bool UI_update_all_groups_Updating = false;

#define should_skip_group(g)                                                   \
  (g == nullptr || !g->is_subscription || g->archive ||                           \
   (onlyAllowed && g->getExtra()->skip_auto_update))

void serialUpdateSubscription(
    const std::function<void(std::shared_ptr<Configs::Group>)> PreFinishJob,
    const QList<int> &groupsTabOrder,
    const std::function<QString(bool *, bool *, const QString &)> &info,
    int _order, bool onlyAllowed,     const std::function<std::shared_ptr<const Configs::GroupExtra>(
            std::shared_ptr<const Configs::GroupExtra>)> &updater) {
  if (_order >= groupsTabOrder.size()) {
    UI_update_all_groups_Updating = false;
    return;
  }

  // calculate this group
  auto group = Configs::profileManager->GetGroup(groupsTabOrder[_order]);
  if (group == nullptr || should_skip_group(group)) {
    serialUpdateSubscription(PreFinishJob, groupsTabOrder, info, _order + 1,
                             onlyAllowed, updater);
    return;
  }

  int nextOrder = _order + 1;
  while (nextOrder < groupsTabOrder.size()) {
    auto nextGid = groupsTabOrder[nextOrder];
    auto nextGroup = Configs::profileManager->GetGroup(nextGid);
    if (!should_skip_group(nextGroup)) {
      break;
    }
    nextOrder += 1;
  }

  // Async update current group
  UI_update_all_groups_Updating = true;
  Subscription::groupUpdater->AsyncUpdateGroup( group,
      PreFinishJob, info, [=] {
        serialUpdateSubscription(PreFinishJob, groupsTabOrder, info, nextOrder,
                                 onlyAllowed, updater);
      }, updater);
}

void UI_update_all_groups(
    const std::function<void(std::shared_ptr<Configs::Group>)> PreFinishJob,
    bool onlyAllowed,
    const std::function<QString(bool *, bool *, const QString &)> &info,
    const std::function<std::shared_ptr<const Configs::GroupExtra>(
            std::shared_ptr<const Configs::GroupExtra>)> &updater
        ) {
  if (UI_update_all_groups_Updating) {
    MW_show_log("The last subscription update has not exited.");
    return;
  }

  auto groupsTabOrder = Configs::profileManager->groupsTabOrder;
  serialUpdateSubscription(PreFinishJob, groupsTabOrder, info, 0, onlyAllowed, updater);
}

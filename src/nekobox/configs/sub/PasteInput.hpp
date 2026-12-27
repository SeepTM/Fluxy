#pragma once
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QDateTime>
#include <QLocale>
#include <QSet>
#include <QMap>

namespace Subscription {
constexpr int MaxPayload=4*1024*1024;
constexpr int MaxRecords=4096;
struct PasteInput {
    QString text, error;
    bool remote=false;
};
inline bool telegramHost(QString host){
    if(host.endsWith('.'))host.chop(1);
    for(const auto domain:{"t.me","telegram.me","telegram.org","telegram.dog"})
        if(host==domain || host.endsWith("."+QString(domain)))return true;
    return false;
}
inline QString canonicalLink(QString value){
    const QUrl u(value.trimmed(),QUrl::StrictMode);
    if(value.size()>8192 || !u.isValid() || u.scheme()!="https" || u.host().isEmpty() ||
       telegramHost(u.host()) || !u.userInfo().isEmpty() || u.authority().contains('@') || u.port(443)==0 || value.contains('\\'))return {};
    auto clean=u.adjusted(QUrl::RemoveFragment);
    if(clean.port()==443)clean.setPort(-1);
    if(clean.path().isEmpty())clean.setPath("/");
    return clean.toString(QUrl::FullyEncoded);
}
inline QString safeRedirect(const QUrl &from,const QString &location){
    if(location.isEmpty() || location.size()>8192 || location.contains('\\'))return {};
    const auto relative=QUrl(location,QUrl::StrictMode);
    if(!relative.isValid())return {};
    const auto next=from.resolved(relative);
    if(next.host()!=from.host() || next.port(443)!=from.port(443))return {};
    return canonicalLink(next.toString(QUrl::FullyEncoded));
}
inline PasteInput parsePaste(QString text){
    text=text.trimmed();
    auto fail=[](QString message){return PasteInput{{},message,false};};
    if(text.isEmpty() || text.size()>MaxPayload || text.contains(QChar::Null))
        return fail("Введите ссылку или конфигурацию до 4 МБ.");
    if(text.startsWith('{') || (text.startsWith('[') && !text.contains("](") && (text.trimmed().endsWith(']'))) ||
       text.contains(QRegularExpression(R"((?m)^\s*proxies\s*:)")))return {text,{},false};
    static const QRegularExpression token(R"re(([a-zA-Z][a-zA-Z0-9+.-]{1,23})://[^\s<>"'«»]+)re");
    static const QStringList wrappers={"happ","v2raytun","v2rayng","nekobox","nekoray","clash","clashmeta","sing-box","hiddify","streisand","incy","fluxy","v2box"};
    static const QStringList schemes={"vless","vmess","trojan","ss","ssr","socks","socks4","socks5","hy2","hysteria","hysteria2","tuic","anytls","wireguard","wg","ssh","naive","mieru","juicity","shadowtls","snell"};
    QSet<QString> urls;
    QStringList profiles;
    auto matches=token.globalMatch(text);
    int seen=0;
    bool telegram=false;
    while(matches.hasNext()){
        if(++seen>MaxRecords)return fail("Слишком много адресов.");
        auto match=matches.next();
        auto raw=match.captured();
        auto scheme=match.captured(1).toLower();
        if(raw!=text){
            if(raw.endsWith(')') && raw.count(')')>raw.count('('))raw.chop(1);
            if(raw.endsWith(']') && raw.count(']')>raw.count('['))raw.chop(1);
            if(raw.endsWith(',') || raw.endsWith(';') || raw.endsWith('.'))raw.chop(1);
        }
        if(scheme=="tg" || ((scheme=="https" || scheme=="http") && telegramHost(QUrl(raw).host()))){
            telegram=true;continue;
        }
        if(schemes.contains(scheme)){profiles<<raw;continue;}
        if(scheme=="http")return fail("Для подписки нужна защищённая ссылка HTTPS.");
        if(scheme=="https"){urls.insert(canonicalLink(raw));continue;}
        if(!wrappers.contains(scheme))return fail("Неизвестная схема. Скопируйте прямую ссылку HTTPS.");
        const QUrl u(raw);
        if(!QStringList{"add","add-subscription","install-config","install","import","subscription","sub","addprofile","import-remote-profile","install-sub"}.contains(u.host()))
            return fail("Нужна открытая ссылка импорта или прямая ссылка HTTPS.");
        QString tail=raw.mid(raw.indexOf("://")+3+u.host().size());
        while(tail.startsWith('/'))tail.remove(0,1);
        if(tail.startsWith("https://",Qt::CaseInsensitive))urls.insert(canonicalLink(tail));
        else if(tail.startsWith("https%3A",Qt::CaseInsensitive))
            urls.insert(canonicalLink(QUrl::fromPercentEncoding(tail.toUtf8())));
        else{
            bool found=false;
            for(const auto &pair:QUrlQuery(u).queryItems(QUrl::FullyDecoded)){
                if(!QStringList{"url","uri","link","subscription","sub","target","config"}.contains(pair.first.toLower()))continue;
                found=true;urls.insert(canonicalLink(pair.second));
            }
            if(!found)return fail("В ссылке импорта нет открытого адреса HTTPS.");
        }
    }
    if(urls.contains(""))return fail("Проверьте адрес подписки. Нужна полная ссылка HTTPS без логина и пароля.");
    if(urls.size()>1 || (!urls.isEmpty() && !profiles.isEmpty()))
        return fail("Найдено несколько ссылок. Оставьте одну подписку или список серверов.");
    if(!urls.isEmpty())return {*urls.begin(),{},true};
    if(!profiles.isEmpty()){profiles.removeDuplicates();return {profiles.join('\n'),{},false};}
    if(telegram)return fail("Это ссылка на Telegram. Скопируйте адрес подписки из кнопки бота.");
    if(text.size()>=12 && text.contains(QRegularExpression(R"(^[A-Za-z0-9+/=_\s-]+$)")))return {text,{},false};
    return fail("Не удалось найти ссылку. Вставьте HTTPS, URI сервера, Base64, JSON или Clash YAML.");
}
inline QString usageText(const QString &info){
    QMap<QString,qint64> values;
    for(const auto &field:info.left(2048).split(';')){
        bool ok=false;
        auto n=field.section('=',1).trimmed().toLongLong(&ok);
        if(ok && n>=0)values[field.section('=',0,0).trimmed().toLower()]=n;
    }
    QStringList lines;
    auto size=[](qint64 n){return QLocale(QLocale::Russian).formattedDataSize(n,2);};
    if(values.contains("upload"))lines<<"Отправлено  "+size(values["upload"]);
    if(values.contains("download"))lines<<"Получено  "+size(values["download"]);
    if(values.contains("total")){
        auto total=values["total"];
        lines<<(total?"Лимит  "+size(total):QString("Трафик без ограничения"));
        if(total && values.contains("upload") && values.contains("download"))
            lines<<"Осталось  "+size(qMax<qint64>(0,qMax<qint64>(0,total-values["upload"])-values["download"]));
    }
    if(values.contains("expire")){
        auto t=values["expire"];
        if(!t)lines<<"Без срока действия";
        else if(t<=253402300799LL)lines<<(t<QDateTime::currentSecsSinceEpoch()?"Истекла  ":"Действует до  ")+QDateTime::fromSecsSinceEpoch(t).toString("dd.MM.yyyy HH:mm");
    }
    if(values.contains("device-limit") && values["device-limit"]>0)lines<<"Лимит устройств  "+QString::number(values["device-limit"]);
    return lines.join('\n');
}
}

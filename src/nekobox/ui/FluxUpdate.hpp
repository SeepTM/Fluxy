#pragma once
#include <nekobox/ui/FluxServices.hpp>
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <memory>
#include <functional>

namespace FluxUpdate {
struct Asset {
    QUrl url;
    QByteArray sha;
    qint64 size = 0;
};
inline Asset package(const QJsonObject &release, QString current) {
    const auto tag = release["tag_name"].toString();
    if (Fluxy::release(release,current).isEmpty() || !tag.startsWith('v')) return {};
    const auto name = "Fluxy-" + tag.mid(1) + "-Windows-x64.zip";
    const auto url = "https://github.com/SeepTM/Fluxy/releases/download/" + tag + "/" + name;
    for (auto value : release["assets"].toArray()) {
        auto a = value.toObject();
        auto digest = a["digest"].toString();
        const auto size = a["size"].toInteger();
        if (a["name"].toString() == name && a["state"].toString() == "uploaded" &&
            a["browser_download_url"].toString() == url && size > 0 && size <= 512*1024*1024 &&
            QRegularExpression("\\Asha256:[0-9a-f]{64}\\z").match(digest).hasMatch())
            return {QUrl(url),digest.mid(7).toLatin1(),size};
    }
    return {};
}

struct Download {
    QString root = QCoreApplication::applicationDirPath();
    QTemporaryDir work{root + "/.fluxy-update-XXXXXX"};
    QFile file;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QByteArray sha;
    bool restart = false;

    bool launch() {
        const auto helper = work.filePath("FluxyUpdate.exe");
        if (!QFile::copy(root+"/FluxyUpdate.exe",helper)) return false;
        if (!QProcess::startDetached(helper,{QDir::toNativeSeparators(root),
                QString::number(QCoreApplication::applicationPid()),QString::fromLatin1(sha),
                restart ? "restart" : "exit"},root)) return false;
        work.setAutoRemove(false);
        return true;
    }
};
using Job = std::shared_ptr<Download>;
inline void fetch(QObject *owner, Asset asset, std::function<void(Job)> done) {
    auto job = std::make_shared<Download>();
    job->file.setFileName(job->work.filePath("release.zip"));
    if (!asset.size || !job->work.isValid() || !job->file.open(QIODevice::WriteOnly|QIODevice::NewOnly))
        return done({});
    auto *manager = new QNetworkAccessManager(owner);
    QNetworkRequest req(asset.url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(4);
    req.setTransferTimeout(60000);
    req.setRawHeader("User-Agent","Fluxy-Windows");
    auto *reply = manager->get(req);
    reply->setReadBufferSize(1024*1024);
    auto drain = [reply,job,asset] {
        const auto data = reply->readAll();
        if (job->file.pos()+data.size()>asset.size || job->file.write(data)!=data.size()) return false;
        job->hash.addData(data);
        return true;
    };
    QObject::connect(reply,&QNetworkReply::readyRead,reply,[reply,drain]{if(!drain())reply->abort();});
    QObject::connect(reply,&QNetworkReply::finished,owner,[=]{
        manager->deleteLater();
        bool ok = !reply->error() && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200 &&
            drain() && job->file.pos()==asset.size && job->file.flush() && job->hash.result().toHex()==asset.sha;
        job->file.close();
        job->sha=asset.sha;
        done(ok ? job : Job{});
    });
}
}

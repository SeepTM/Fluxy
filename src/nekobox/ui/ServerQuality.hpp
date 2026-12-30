#pragma once
#include <QtCore>
namespace Fluxy {
inline int serverCost(int latency,const QList<int> &recent,QString rate,bool udp,bool gaming){
    if(latency<=0)return INT_MAX;
    qint64 errors=0,jitter=0,previous=0,count=0;
    for(int ms:recent){
        if(ms<=0){++errors;continue;}
        if(previous){jitter+=qAbs(previous-ms);++count;}
        previous=ms;
    }
    qint64 score=latency;
    if(!recent.empty())score+=errors*600/recent.size();
    if(count)score+=qMin<qint64>(500,jitter/count)*(gaming?2:1);
    static const QRegularExpression speed(R"(^([0-9]+(?:\.[0-9]+)?)\s*([KMGk]?)bps$)");
    auto match=speed.match(rate.trimmed());
    if(match.hasMatch()){
        auto unit=match.captured(2).toUpper();
        double mbps=match.captured(1).toDouble()*(unit=="G"?1000.:unit=="M"?1.:unit=="K"?.001:.000001);
        score+=int((gaming?20:80)/(1.+mbps/10.));
    }
    if(udp)score-=gaming?25:5;
    return int(qBound(qint64(1),score,qint64(INT_MAX-1)));
}
}

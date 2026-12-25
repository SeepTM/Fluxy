#pragma once
#include "FluxyArt.hpp"
#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QComboBox>
#include <QVariantAnimation>
#include <QGraphicsOpacityEffect>
#include <QTimer>
#include <QPointer>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QListWidget>
namespace Fluxy {
inline int motion(){return qApp->property("fluxMotion").isValid()?qApp->property("fluxMotion").toInt():2;}
inline bool animate(QWidget*w){return motion() && w->isVisible() && !w->window()->isMinimized();}
inline QVariantAnimation* tween(QObject* owner,const QVariant &from,const QVariant &to,const std::function<void(QVariant)>&fn){
 auto *a=new QVariantAnimation(owner);a->setObjectName("fluxMotion");a->setStartValue(from);a->setEndValue(to);a->setDuration(motion()==1?150:220);a->setEasingCurve(QEasingCurve::OutCubic);
 QObject::connect(a,&QVariantAnimation::valueChanged,owner,fn);a->start(QAbstractAnimation::DeleteWhenStopped);return a;
}
inline void fade(QWidget*w,bool slide=true){
 if(!animate(w))return;
 auto *mask=new QLabel(w);mask->setAttribute(Qt::WA_TransparentForMouseEvents);mask->resize(w->size());mask->setPixmap(w->grab());mask->setScaledContents(true);
 auto *fx=new QGraphicsOpacityEffect(mask);mask->setGraphicsEffect(fx);mask->show();mask->raise();
 auto *a=tween(mask,1.,0.,[=](QVariant v){fx->setOpacity(v.toReal());if(slide)mask->move(-qRound((1-v.toReal())*(motion()==1?4:8)),0);});
 QObject::connect(a,&QVariantAnimation::finished,mask,&QObject::deleteLater);
}
inline void moveHighlight(QPushButton*b){
 auto *parent=b->parentWidget();auto target=b->geometry();auto prev=parent->property("fluxPrev").toRect();parent->setProperty("fluxPrev",target);
 if(!animate(b)||prev==target||!prev.isValid())return;
 auto *band=new QLabel(parent);band->setAttribute(Qt::WA_TransparentForMouseEvents);band->setStyleSheet("background:rgba(78,213,167,65);border-radius:8px;");band->setGeometry(prev);band->show();band->raise();
 auto *a=tween(band,prev,target,[band](QVariant v){band->setGeometry(v.toRect());});
 QObject::connect(a,&QVariantAnimation::finished,band,&QObject::deleteLater);
}
inline void toast(QWidget*w,QString text){
 if(!w->isVisible()||w->isMinimized())return;
 if(auto *prev=w->findChild<QLabel*>("fluxToast")){prev->hide();prev->setObjectName("");prev->deleteLater();}
 auto *note=new QLabel(w);note->setObjectName("fluxToast");note->setAttribute(Qt::WA_TransparentForMouseEvents);note->setTextFormat(Qt::PlainText);
 note->setStyleSheet("background:#16322f;color:#e3fff6;border:1px solid #47b999;border-radius:10px;padding:10px;");
 bool error=text.contains("ошиб",Qt::CaseInsensitive)||text.contains("не удалось",Qt::CaseInsensitive);
 if(error)note->setStyleSheet("background:#42282e;color:#ffe4e4;border:1px solid #d87c86;border-radius:12px;padding:12px;");
 note->setWordWrap(true);note->setFixedWidth(qMin(370,w->width()-30));note->setText((error?"⚠  ":text.startsWith("Подключено")?"✓  ":"ⓘ  ")+text.section('\n',0,0).left(160));note->adjustSize();QPoint pos(w->width()-note->width()-18,39);note->move(pos);note->show();note->raise();
 if(animate(note))tween(note,pos+QPoint(0,8),pos,[note](QVariant p){note->move(p.toPoint());});
 QTimer::singleShot(3400,note,&QObject::deleteLater);
}
inline void count(QLabel *label,QString text){
 if(label->property("fluxTarget")==text)return;
 label->setProperty("fluxTarget",text);
 static QRegularExpression re("^([0-9]+(?:[.,][0-9]+)?)(.*)$");
 auto before=re.match(label->text()),after=re.match(text);
 if(!animate(label)||!before.hasMatch()||!after.hasMatch()||before.captured(2)!=after.captured(2)){label->setText(text);return;}
 auto *a=tween(label,before.captured(1).replace(',','.').toDouble(),after.captured(1).replace(',','.').toDouble(),[=](QVariant v){if(label->property("fluxTarget")==text)label->setText(QString::number(v.toDouble(),'f',1)+after.captured(2));});
 QObject::connect(a,&QVariantAnimation::finished,label,[=]{if(label->property("fluxTarget")==text)label->setText(text);});
}
inline void busy(QPushButton*b,bool on){
 auto *timer=b->findChild<QTimer*>("fluxSpinner");
 if(!on){if(timer)timer->stop();b->setIcon(QIcon());return;}
 if(!timer){timer=new QTimer(b);timer->setObjectName("fluxSpinner");QObject::connect(timer,&QTimer::timeout,b,[b,timer,angle=0]()mutable{
 if(!animate(b)){timer->stop();b->setIcon(QIcon());return;}
 QPixmap px(20,20);px.fill(Qt::transparent);QPainter p(&px);p.setRenderHint(QPainter::Antialiasing);p.setPen(QPen(b->palette().color(QPalette::Link),3,Qt::SolidLine,Qt::RoundCap));p.drawArc(3,3,14,14,angle,3880);angle=(angle-360)%5760;p.end();b->setIcon(QIcon(px));
 });}
 if(animate(b)&&!timer->isActive())timer->start(40);
}
}

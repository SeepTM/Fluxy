#pragma once
#include <QWidget>
#include <QTimer>
#include <QVariantAnimation>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QEvent>
#include <QEasingCurve>

namespace StudioDesign {
// A tiny, mouse-transparent drawing on the Dashboard viewport. No system
// hooks, windows, settings, images or external resources.
class CatPeek final : public QWidget {
public:
    explicit CatPeek(QWidget *viewport,int firstDelayMs=3500)
        :QWidget(viewport),firstDelay_(firstDelayMs){
        setObjectName("showyCatPeek");
        setFixedSize(75,54);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();
        viewport->installEventFilter(this);
        appearance_.setSingleShot(true);
        hold_.setSingleShot(true);
        slide_.setDuration(210);
        slide_.setEasingCurve(QEasingCurve::InOutCubic);
        connect(&appearance_,&QTimer::timeout,this,[this]{peek();});
        connect(&hold_,&QTimer::timeout,this,[this]{hidePeek();});
        connect(&slide_,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){progress_=v.toReal();update();});
        connect(&slide_,&QVariantAnimation::finished,this,[this]{
            if(phase_==Entering){phase_=Visible;hold_.start(1000);}
            else if(phase_==Leaving){phase_=Hidden;hide();schedule();}
        });
        position();
        if(viewport->isVisible())schedule();
    }
protected:
    bool eventFilter(QObject *watched,QEvent *event)override{
        if(watched==parentWidget()){
            if(event->type()==QEvent::Resize){
                position();
                if(!fits()){cancel();if(parentWidget()->isVisible())schedule();}
                else if(!appearance_.isActive() && phase_==Hidden && parentWidget()->isVisible())schedule();
            }else if(event->type()==QEvent::Hide){cancel();}
            else if(event->type()==QEvent::Show){
                position();schedule();
            }
        }
        return QWidget::eventFilter(watched,event);
    }
    void paintEvent(QPaintEvent *)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing,true);
        p.translate((1.0-progress_)*width(),0);
        const QColor outline("#6c747c"), fur("#d0d5da"), shadow("#858f98"), ear("#b28f92"), eyes("#19282c"), accent("#65e5bd");
        // The soft silhouette slides out from behind the right border.
        QPainterPath head;
        head.moveTo(20,27);head.quadTo(13,17,17,5);head.quadTo(19,3,33,15);
        head.quadTo(43,11,52,15);head.quadTo(64,2,68,6);head.quadTo(72,20,66,29);
        head.cubicTo(75,46,58,51,43,51);head.cubicTo(25,51,12,43,20,27);head.closeSubpath();
        p.setPen(QPen(outline,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(fur);p.drawPath(head);
        p.setPen(Qt::NoPen);p.setBrush(ear);
        QPainterPath left;left.moveTo(19,9);left.lineTo(22,21);left.lineTo(29,17);left.closeSubpath();p.drawPath(left);
        QPainterPath right;right.moveTo(66,10);right.lineTo(64,21);right.lineTo(57,17);right.closeSubpath();p.drawPath(right);
        // Friendly almond eyes and a tiny quiet smile, no sound or interaction.
        p.setBrush(eyes);p.drawEllipse(QRectF(28,27,6.2,8.0));p.drawEllipse(QRectF(50,27,6.2,8.0));
        p.setBrush(QColor("#f8fcfb"));p.drawEllipse(QRectF(29.3,28.2,2,2));p.drawEllipse(QRectF(51.3,28.2,2,2));
        p.setBrush(ear);p.drawEllipse(QRectF(23.8,36,6.5,3.8));p.drawEllipse(QRectF(54.5,36,6.5,3.8));
        QPainterPath nose;nose.moveTo(39,35.8);nose.quadTo(42.5,34,46,35.8);nose.quadTo(43,39.6,42.5,39.4);nose.quadTo(41,39.3,39,35.8);nose.closeSubpath();
        p.setBrush(QColor("#797079"));p.drawPath(nose);
        p.setPen(QPen(eyes,1.1,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(42.5,39),QPointF(42.5,41));
        QPainterPath smile;smile.moveTo(36.8,42);smile.quadTo(39.2,45,42.5,41);smile.quadTo(45.8,45,48.2,42);p.drawPath(smile);
        p.setPen(QPen(shadow,0.9,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(20,35),QPointF(10,32));p.drawLine(QPointF(20,39),QPointF(9,40));
        p.drawLine(QPointF(65,35),QPointF(73,32));p.drawLine(QPointF(65,39),QPointF(74,40));
        // Two little paws visible at the edge, with a tiny mint collar detail.
        p.setPen(QPen(outline,1.05));p.setBrush(fur);p.drawRoundedRect(QRectF(26,44,12,10),5,5);p.drawRoundedRect(QRectF(49,44,12,10),5,5);
        p.setPen(QPen(shadow,0.9,Qt::SolidLine,Qt::RoundCap));p.drawLine(QPointF(31,48),QPointF(31,52));p.drawLine(QPointF(34,48),QPointF(34,52));p.drawLine(QPointF(54,48),QPointF(54,52));p.drawLine(QPointF(57,48),QPointF(57,52));
        p.setPen(Qt::NoPen);p.setBrush(accent);p.drawEllipse(QRectF(40,47,5.5,5.5));
    }
private:
    enum Phase{Hidden,Entering,Visible,Leaving};
    Phase phase_=Hidden;
    QTimer appearance_{this},hold_{this};
    QVariantAnimation slide_{this};
    int firstDelay_;
    bool first_=true;
    qreal progress_=0;
    bool fits() const { return parentWidget() && parentWidget()->width()>=600 && parentWidget()->height()>=64; }
    void position(){if(parentWidget())move(qMax(0,parentWidget()->width()-width()-4),1);}
    void schedule(){
        if(!parentWidget() || !parentWidget()->isVisible() || appearance_.isActive() || phase_!=Hidden)return;
        appearance_.start(first_?firstDelay_:QRandomGenerator::global()->bounded(25000,40001));
    }
    void cancel(){
        appearance_.stop();hold_.stop();slide_.stop();progress_=0;phase_=Hidden;hide();
    }
    void peek(){
        if(!fits() || !parentWidget()->isVisible()){first_=false;schedule();return;}
        first_=false;phase_=Entering;progress_=0;position();show();raise();
        slide_.setStartValue(0.0);slide_.setEndValue(1.0);slide_.start();
    }
    void hidePeek(){
        phase_=Leaving;slide_.setStartValue(progress_);slide_.setEndValue(0.0);slide_.start();
    }
};
}

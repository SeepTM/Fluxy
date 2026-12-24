#pragma once
#include <QPainter>
#include <QPainterPath>
#include <QDate>
#include <QPixmap>
namespace Fluxy {
inline QStringList pets(){return {"cat","llama","fox","capybara","raccoon","penguin"};}
inline void draw(QPainter &p,int type,QPointF gaze={},int emotion=0,bool holiday=false){
    p.setRenderHint(QPainter::Antialiasing);
    QColor ink("#112431"),cream("#fff4d9"),mint("#50ebbd");
    const QColor fur=QColor(QStringList{"#f6e8cd","#fff1de","#f98443","#bc8353","#9daec0","#273e55"}.at(qBound(0,type,5)));
    auto line=[&](QColor c,double n){p.setPen(QPen(c,n,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));};
    auto oval=[&](double x,double y,double w,double h,QColor c){p.setPen(Qt::NoPen);p.setBrush(c);p.drawEllipse(QRectF(x,y,w,h));};
    p.save();p.translate(50,0);
    for(int s:{-1,1}){
        p.save();p.scale(s,1);
        if(type<3){
            QPainterPath ear; ear.moveTo(9,27);ear.lineTo(32,6);ear.quadTo(39,1,39,13);ear.lineTo(41,49);ear.closeSubpath();
            line(ink,4);p.setBrush(type==2?ink:fur);p.drawPath(ear);
            p.setPen(Qt::NoPen);p.setBrush(QColor("#fc9a98"));p.drawPolygon(QPolygonF{{18,30},{33,14},{35,39}});
        }else if(type!=5){oval(17,12,24,24,ink);oval(21,16,16,16,fur);}
        p.restore();
    }
    QPainterPath head;head.moveTo(-41,45);head.cubicTo(-38,11,38,11,41,45);head.cubicTo(51,92,-51,92,-41,45);
    line(ink,4);p.setBrush(fur);p.drawPath(head);
    if(type==1)for(int x:{-16,0,16})oval(x-11,14,22,18,cream);
    if(type==3)oval(-26,45,52,30,QColor("#825435"));
    for(int s:{-1,1}){
        p.save();p.scale(s,1);
        if(type==4)oval(4,32,34,26,ink);
        if(type==5)oval(-2,29,39,44,cream);
        if(type==2)oval(-3,48,38,20,cream);
        auto eye=type==4?cream:ink;
        if(emotion==2||emotion==3){line(eye,3.8);p.setBrush(Qt::NoBrush);p.drawArc(QRectF(11,41,13,9),emotion==2?180*16:0,180*16);}
        else {oval(12+gaze.x()*s,38+gaze.y(),10,14,eye);oval(14+gaze.x()*s,40+gaze.y(),3,4,type==4?ink:Qt::white);}
        if(emotion==4){line(eye,2.7);p.drawLine(11,32,22,36);}
        oval(22,53,10,5,QColor("#fa9188"));
        p.restore();
    }
    if(type==5){p.setBrush(QColor("#ffb63d"));p.drawPolygon(QPolygonF{{-10,52},{10,52},{0,63}});}
    else {
        oval(-5,50,10,6,ink);line(ink,2.8);p.setBrush(Qt::NoBrush);
        QPainterPath smile;smile.moveTo(-9,58);smile.quadTo(-4,64,0,56);smile.quadTo(4,64,9,58);p.drawPath(smile);
    }
    line(ink,3.5);p.setBrush(mint);p.drawPolygon(QPolygonF{{-18,76},{-32,72},{-43,90},{-25,96}});
    QPainterPath scarf;scarf.moveTo(-31,66);scarf.quadTo(0,77,31,66);scarf.quadTo(39,73,30,83);scarf.quadTo(0,94,-30,83);scarf.quadTo(-39,73,-31,66);
    p.drawPath(scarf);line(QColor("#16a58c"),2.8);p.drawLine(-20,75,-23,81);p.drawLine(-13,76,-16,82);
    if(holiday){p.setBrush(QColor("#ef595f"));p.setPen(Qt::NoPen);p.drawPolygon(QPolygonF{{-20,21},{21,20},{-8,1}});oval(-14,0,11,11,Qt::white);p.setBrush(Qt::white);p.drawRoundedRect(-21,17,43,8,4,4);}
    p.restore();
}
inline QPixmap logo(int size,int status=-1){
    QPixmap pix(size,size);pix.fill(Qt::transparent);QPainter p(&pix);p.scale(size/100.,size/100.);draw(p,0);
    if(status>=0){
        p.setPen(QPen(QColor("#0c2027"),4));p.setBrush(QColor(QStringList{"#9ca8b6","#ffc551","#45efac","#ff6868"}.at(status)));
        p.drawEllipse(QRect(58,56,41,41));p.setPen(QPen(QColor("#10242c"),5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if(status==0)p.drawLine(70,77,87,77);
        if(status==1)p.drawPolyline(QPolygonF{{78,65},{78,77},{86,81}});
        if(status==2)p.drawPolyline(QPolygonF{{68,77},{75,84},{88,70}});
        if(status==3){p.drawLine(78,66,78,78);p.drawPoint(78,86);}
    }
    return pix;
}
}

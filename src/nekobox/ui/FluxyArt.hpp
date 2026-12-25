#pragma once
#include <QPainter>
#include <QPainterPath>
#include <QDate>
#include <QPixmap>
namespace Fluxy {
inline QStringList pets(){return {"cat","llama","fox","capybara","raccoon","penguin","panda"};}
inline QStringList petLabels(){return {"Кот","Лама","Лиса","Капибара","Енот","Пингвин","Панда"};}
inline void drawLlama(QPainter &p,QPointF gaze,int emotion,QColor scarfColor) {
        p.save();p.translate(2,0);
        const QColor wool("#f6e5cb"), cream("#fff3df"), shadow("#dfc5a4");
        const QColor ink("#392e32"), pink("#e6a09a");
        const QPen stroke(QColor("#ad907b"),1.35,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
        p.translate(48,0);
        p.setPen(stroke);
        p.setBrush(wool);
        QPainterPath neck;
        neck.moveTo(-14,46);
        neck.cubicTo(-18,60,-11,75,-19,89);
        neck.quadTo(-28,88,-30,96);
        neck.quadTo(-38,95,-38,108);
        neck.quadTo(0,111,38,108);
        neck.quadTo(38,95,30,96);
        neck.quadTo(28,88,19,89);
        neck.cubicTo(11,75,18,60,14,46);
        neck.closeSubpath();
        p.drawPath(neck);
        p.setPen(Qt::NoPen);
        p.setBrush(shadow);
        p.drawEllipse(QRectF(-15,46,30,23));
        p.setBrush(cream);
        p.drawRoundedRect(QRectF(-9,64,18,44),9,9);
        // Long, inward-curving ears and a soft inner fold.
        for(int side:{-1,1}){
            p.save();p.scale(side,1);
            QPainterPath ear;
            ear.moveTo(13,27);
            ear.cubicTo(12,13,22,5,28,3);
            ear.cubicTo(31,12,30,22,23,30);
            ear.closeSubpath();
            p.setPen(stroke);p.setBrush(wool);p.drawPath(ear);
            QPainterPath fold;
            fold.moveTo(17,24);fold.quadTo(18,16,26,9);fold.quadTo(26,21,21,25);
            p.setPen(Qt::NoPen);p.setBrush(pink);p.drawPath(fold);
            p.restore();
        }
        QPainterPath face;
        face.moveTo(-22,26);
        face.quadTo(-33,33,-26,45);
        face.cubicTo(-32,53,-21,61,-15,59);
        face.cubicTo(-7,68,7,68,15,59);
        face.cubicTo(21,61,32,53,26,45);
        face.quadTo(33,33,22,26);
        face.quadTo(0,12,-22,26);
        p.setBrush(wool);p.setPen(stroke);p.drawPath(face);
        QPainterPath curls;
        curls.moveTo(-24,30);
        curls.cubicTo(-28,23,-22,18,-16,19);
        curls.quadTo(-13,10,-5,15);
        curls.cubicTo(-1,7,11,11,11,16);
        curls.quadTo(19,13,21,21);
        curls.cubicTo(29,22,26,35,18,32);
        curls.quadTo(12,37,8,31);
        curls.quadTo(2,39,-5,32);
        curls.quadTo(-13,37,-16,30);
        curls.quadTo(-21,34,-24,30);
        p.setBrush(cream);p.drawPath(curls);
        p.setPen(QPen(shadow,1.3));p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(-7,16,11,10),30*16,225*16);
        for(int side:{-1,1}){
            p.save();p.scale(side,1);
            p.setPen(Qt::NoPen);p.setBrush(pink);p.drawEllipse(QRectF(16,46,8,4));
            if(emotion==2||emotion==3){
                p.setPen(QPen(ink,2.4,Qt::SolidLine,Qt::RoundCap));p.setBrush(Qt::NoBrush);
                p.drawArc(QRectF(9,39,9,5),emotion==2?180*16:0,180*16);
            }else{
                p.translate(side*gaze.x()*.8,gaze.y()*.65);
                p.setBrush(ink);p.drawEllipse(QRectF(10,37,6.6,8.5));
                p.setBrush(Qt::white);p.drawEllipse(QRectF(11,38,2.4,2.4));
                if(emotion==4){p.setPen(QPen(ink,1.8));p.drawLine(9,34,17,36);}
            }
            p.restore();
        }
        p.setPen(Qt::NoPen);p.setBrush(cream);p.drawEllipse(QRectF(-12,43,24,19));
        p.setBrush(ink);p.drawRoundedRect(QRectF(-3.5,46,7,4.5),2,2);
        QPainterPath smile;
        smile.moveTo(0,49);smile.lineTo(0,53);smile.quadTo(4,57,6,53);
        smile.moveTo(0,53);smile.quadTo(-4,57,-6,53);
        p.setBrush(Qt::NoBrush);p.setPen(QPen(ink,1.5,Qt::SolidLine,Qt::RoundCap));p.drawPath(smile);
        QPainterPath scarf;
        scarf.moveTo(-16,73);scarf.quadTo(0,80,16,73);scarf.lineTo(16,81);
        scarf.quadTo(0,91,-16,81);scarf.closeSubpath();
        p.setPen(QPen(scarfColor.darker(165),1));p.setBrush(scarfColor);
        p.drawPolygon(QPolygonF{{6,82},{16,78},{24,93},{16,97}});
        p.drawPath(scarf);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#277e6f"));
        for(int x:{-9,0,9})p.drawEllipse(QPointF(x,x?80:81),1.5,1.5);
        p.restore();
}
inline void draw(QPainter &p,int type,QPointF gaze={},int emotion=0,bool holiday=false,QColor scarfColor=QColor("#50ebbd")){
    p.setRenderHint(QPainter::Antialiasing);
    QColor ink("#112431"),cream("#fff4d9"),mint=scarfColor;
    const QColor fur=QColor(QStringList{"#f6e8cd","#fff1de","#f98443","#bc8353","#9daec0","#273e55","#fffdf7"}.at(qBound(0,type,6)));
    auto line=[&](QColor c,double n){p.setPen(QPen(c,n,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));};
    auto oval=[&](double x,double y,double w,double h,QColor c){p.setPen(Qt::NoPen);p.setBrush(c);p.drawEllipse(QRectF(x,y,w,h));};
    if(type==1){
        drawLlama(p,gaze,emotion,mint);
        if(holiday){
            p.save();p.translate(50,1);p.setPen(Qt::NoPen);p.setBrush(QColor("#ef595f"));
            p.drawPolygon(QPolygonF{{-16,16},{16,16},{-7,1}});oval(-11,0,8,8,Qt::white);
            p.setBrush(Qt::white);p.drawRoundedRect(-17,13,34,6,3,3);p.restore();
        }
        return;
    }
    p.save();p.translate(50,0);
    for(int s:{-1,1}){
        p.save();p.scale(s,1);
        if(type<3){
            QPainterPath ear; ear.moveTo(9,27);ear.lineTo(32,6);ear.quadTo(39,1,39,13);ear.lineTo(41,49);ear.closeSubpath();
            line(ink,4);p.setBrush(type==2?ink:fur);p.drawPath(ear);
            p.setPen(Qt::NoPen);p.setBrush(QColor("#fc9a98"));p.drawPolygon(QPolygonF{{18,30},{33,14},{35,39}});
        }else if(type==6){
            oval(14,5,32,32,ink);oval(20,11,20,20,QColor("#374455"));
        }else if(type!=5){oval(17,12,24,24,ink);oval(21,16,16,16,fur);}
        p.restore();
    }
    QPainterPath head;head.moveTo(-41,45);head.cubicTo(-38,11,38,11,41,45);head.cubicTo(51,92,-51,92,-41,45);
    line(ink,4);p.setBrush(fur);p.drawPath(head);
    if(type==3)oval(-26,45,52,30,QColor("#825435"));
    for(int s:{-1,1}){
        p.save();p.scale(s,1);
        if(type==4)oval(4,32,34,26,ink);
        if(type==6){
            p.save();p.translate(19,45);p.rotate(-32);
            oval(-11,-15,22,30,ink);p.restore();
        }
        if(type==5)oval(-2,29,39,44,cream);
        if(type==2)oval(-3,48,38,20,cream);
        auto eye=type==4||type==6?cream:ink;
        if(emotion==2||emotion==3){line(eye,3.8);p.setBrush(Qt::NoBrush);p.drawArc(QRectF(11,41,13,9),emotion==2?180*16:0,180*16);}
        else if(type==6){
            oval(11,37,13,15,Qt::white);
            oval(13+gaze.x()*s,39+gaze.y(),9,11,ink);
            oval(14+gaze.x()*s,40+gaze.y(),3,3,Qt::white);
        }else {oval(12+gaze.x()*s,38+gaze.y(),10,14,eye);oval(14+gaze.x()*s,40+gaze.y(),3,4,type==4?ink:Qt::white);}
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
    p.drawPath(scarf);line(mint.darker(145),2.8);p.drawLine(-20,75,-23,81);p.drawLine(-13,76,-16,82);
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

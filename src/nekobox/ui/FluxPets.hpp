#pragma once
#include "FluxyMotion.hpp"
#include <QDialog>
#include <QColorDialog>
#include <QLineEdit>
#include <QSettings>
#include <QGridLayout>
#include <QMouseEvent>
#include <QSlider>
#include <QCheckBox>
#include <QWindow>
#include <QToolButton>
#include <cmath>

namespace Fluxy {
inline int petId(){return qBound(0,qApp->property("fluxId").toInt(),6);}
inline QColor scarf(int id){auto c=QColor(qApp->property(("scarf"+QByteArray::number(id)).constData()).toString());return c.isValid()?c:QColor("#50ebbd");}
inline bool petOn(){return !qApp->property("petsOff").toBool();}
inline QString petName(int id){
 auto n=qApp->property(("petName"+QByteArray::number(id)).constData()).toString();
 return n.isEmpty()?petLabels().at(id):n;
}
inline void loadPets(QSettings &s){
 qApp->setProperty("petsOff",s.value("flux/petsOff",false));
 for(int i=0;i<7;++i)for(auto field:{"scarf","petName"}){
    auto key=QByteArray(field)+QByteArray::number(i);
    qApp->setProperty(key.constData(),s.value("flux/"+key));
 }
}
inline void portrait(QPainter &p,int id,QPointF gaze,int mood,bool festive,QColor tint,double phase){
 p.save();p.setRenderHint(QPainter::Antialiasing);
 const double wave=std::sin(phase),lift=(1-std::cos(phase))*.5;
 auto ink=QColor("#112431");
 auto oval=[&](QRectF r,QColor c){p.setPen(QPen(ink,2));p.setBrush(c);p.drawEllipse(r);};
 if(phase>0&&mood!=2){
    p.translate(50,56);
    if(id==1){p.rotate(wave*5);gaze.setX(2*wave);}
    if(id==2){p.translate(0,-6*lift);p.rotate(wave*6);}
    if(id==3){p.translate(0,-2*lift);if(lift>.6)mood=2;}
    if(id==4)p.rotate(wave*8);
    if(id==5){p.translate(5*wave,-4*lift);p.rotate(-wave*13);}
    if(id==6){p.translate(0,1.8*std::sin(phase*4));gaze.setY(1.7);}
    p.translate(-50,-56);
 }
 draw(p,id,gaze,mood,festive,tint);
 if(phase>0&&mood!=2){
    if(id==0){p.translate(19+lift*17,78-lift*30);p.rotate(-18);oval({-10,-9,21,29},QColor("#f6e8cd"));for(int i:{-5,0,5})oval({double(i-1),-5,2,4},QColor("#ec9992"));}
    if(id==1){p.setPen(QPen(QColor("#f0af58"),2.5));p.drawLine(87,22,87,32);p.drawLine(82,27,92,27);p.drawEllipse(QPointF(87,27),2+lift*2,2+lift*2);}
    if(id==2){p.translate(76,80);p.rotate(30*wave);oval({-7,-26,15,36},QColor("#f98443"));oval({-6,-30,13,16},QColor("#fff4d9"));}
    if(id==3){oval({37,6-3*lift,26,22},QColor("#ffac37"));oval({49,3-3*lift,11,6},QColor("#5fb981"));}
    if(id==4){for(int s:{-1,1})oval({42+s*(23-8*lift),58-10*lift,16,20},ink);}
    if(id==5){p.setPen(QPen(QColor("#86ccee"),2));p.drawLine(8,98,90,98);oval({25+wave*8,88,22,8},QColor("#ffa83c"));oval({55+wave*8,88,22,8},QColor("#ffa83c"));}
    if(id==6){p.translate(53,59+std::sin(phase*4)*2);p.rotate(24+wave*7);p.setPen(QPen(QColor("#72b249"),5,Qt::SolidLine,Qt::RoundCap));p.drawLine(0,0,44,0);
      p.setPen(QPen(QColor("#2e713f"),2));p.drawLine(16,-3,16,3);p.drawLine(33,-3,33,3);
      p.setBrush(QColor("#91db61"));p.drawEllipse(QRectF(27,-12,18,8));p.drawEllipse(QRectF(35,1,16,7));oval({18,0,15,13},ink);}
 }
 p.restore();
}
class PetView:public QWidget{
 QTimer timer;int fixedId;double phase=0;
public:
 QColor preview;bool play=true;
 explicit PetView(int id=-1,QWidget*owner=nullptr):QWidget(owner),fixedId(id){
   setFixedSize(84,94);connect(&timer,&QTimer::timeout,this,[this]{
      if(!play||!animate(this)){phase=0;update();timer.stop();return;}
      phase=std::fmod(phase+.135,6.283185);update();
   });
 }
 void sync(){timer.stop();phase=0;if(play&&motion()&&isVisible())timer.start(motion()==1?90:55);update();}
 void showEvent(QShowEvent*)override{sync();}
 void hideEvent(QHideEvent*)override{timer.stop();}
 void paintEvent(QPaintEvent*)override{
    int id=fixedId<0?petId():fixedId;
    QPainter p(this);p.translate(width()/2.,height()/2.);
    auto k=qMin(width()/120.,height()/124.);p.scale(k,k);p.translate(-50,-55);
    portrait(p,id,{},0,false,preview.isValid()?preview:scarf(id),motion()?phase:0);
 }
};
class FloatWindow:public QWidget{
 QPoint offset;bool dragging=false;
public:
 explicit FloatWindow(QWidget*owner):QWidget(owner,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint){
    setAttribute(Qt::WA_DeleteOnClose);setAttribute(Qt::WA_TranslucentBackground);
 }
 void mousePressEvent(QMouseEvent *e)override{
    if(e->button()==Qt::LeftButton){offset=e->globalPosition().toPoint()-frameGeometry().topLeft();dragging=true;}
 }
 void mouseMoveEvent(QMouseEvent *e)override{if(dragging&&e->buttons().testFlag(Qt::LeftButton))move(e->globalPosition().toPoint()-offset);}
 void mouseReleaseEvent(QMouseEvent*)override{dragging=false;}
};
inline void petDialog(QWidget *owner,QComboBox *source,QSettings &s,std::function<void()> changed){
 auto *layout=new QVBoxLayout(owner);layout->setSpacing(10);
 auto *grid=new QGridLayout;layout->addLayout(grid);
 auto *name=new QLineEdit;name->setMaxLength(24);name->setPlaceholderText("Имя питомца");
 auto *color=new QPushButton("Цвет шарфа");auto *off=new QCheckBox("Скрыть всех питомцев");off->setChecked(!petOn());
 auto *desk=new QCheckBox("Выпустить на рабочий стол");desk->setChecked(s.value("flux/desktopPet",false).toBool());
 QList<PetView*> views;QList<QPushButton*> cards;
 for(int i=0;i<7;++i){
   auto *card=new QPushButton;card->setCheckable(true);card->setFixedSize(116,132);
   card->setStyleSheet("QPushButton{min-height:128px;max-height:128px;padding:0;border:2px solid #435058;border-radius:12px;} QPushButton:checked{border:2px solid #53cca9;background:rgba(78,211,172,35);}");
   auto *v=new QVBoxLayout(card);v->setContentsMargins(2,2,2,5);v->setSpacing(0);
   auto *face=new PetView(i,card);face->setAttribute(Qt::WA_TransparentForMouseEvents);v->addWidget(face,0,Qt::AlignCenter);
   auto*l=new QLabel(petLabels()[i]);l->setAlignment(Qt::AlignCenter);l->setAttribute(Qt::WA_TransparentForMouseEvents);v->addWidget(l);
   grid->addWidget(card,i/4,i%4);cards<<card;views<<face;
 }
 auto update=[=,file=s.fileName()]{
    QSettings prefs(file,QSettings::IniFormat);
    int current=owner->property("petIndex").toInt();
    prefs.setValue("flux/scarf"+QString::number(current),color->property("scarf").toString());
    prefs.setValue("flux/petName"+QString::number(current),name->text().trimmed());
    prefs.setValue("flux/petsOff",off->isChecked());
    prefs.setValue("flux/desktopPet",desk->isChecked()&&!off->isChecked());prefs.sync();
    loadPets(prefs);source->setCurrentIndex(current);changed();
 };
 auto setColor=[color](QColor c){color->setProperty("scarf",c.name());color->setText("Шарф  "+c.name());};
 auto select=[=](int i){
   owner->setProperty("petIndex",i);name->setText(petName(i));setColor(scarf(i));
   for(int j=0;j<cards.size();++j){cards[j]->setChecked(i==j);views[j]->play=i==j;views[j]->sync();}
 };
 for(int i=0;i<cards.size();++i)QObject::connect(cards[i],&QPushButton::clicked,owner,[=]{select(i);update();});
 select(qBound(0,source->currentIndex(),6));
 QObject::connect(color,&QPushButton::clicked,owner,[=]{
    int current=owner->property("petIndex").toInt();
    auto c=QColorDialog::getColor(scarf(current),owner,"Цвет шарфа");if(!c.isValid())return;
    views[current]->preview=c;views[current]->update();setColor(c);update();
 });
 auto *row=new QHBoxLayout;row->addWidget(name);row->addWidget(color);layout->addLayout(row);
 auto *buttons=new QHBoxLayout;buttons->addWidget(desk);buttons->addWidget(off);layout->addLayout(buttons);
 QObject::connect(off,&QCheckBox::toggled,desk,&QCheckBox::setDisabled);desk->setDisabled(off->isChecked());
 QObject::connect(name,&QLineEdit::editingFinished,owner,update);
 QObject::connect(off,&QCheckBox::clicked,owner,update);
 QObject::connect(desk,&QCheckBox::clicked,owner,update);
 layout->addStretch();
}
class Mini:public FloatWindow{
public:
 QLabel *server,*speed,*ping;QPushButton *toggle,*switcher;PetView *face;QSlider *opacity;QToolButton *pin;
 explicit Mini(QWidget*owner):FloatWindow(owner){
   setObjectName("fluxMini");setWindowTitle("Fluxy Mini");setFixedWidth(318);
   auto *outer=new QVBoxLayout(this);outer->setContentsMargins(0,0,0,0);
   auto *panel=new QFrame;panel->setObjectName("miniCard");panel->setStyleSheet("QFrame#miniCard{background:#151c23;border:1px solid #45535d;border-radius:16px;} QLabel{color:#eaf5fa;background:transparent;} QPushButton{padding:5px 8px;}");
   outer->addWidget(panel);auto *v=new QVBoxLayout(panel);v->setContentsMargins(14,10,14,13);
   auto *top=new QHBoxLayout;auto *title=new QLabel("✦  Fluxy Mini");title->setStyleSheet("font-weight:700;color:#6ce4bd;");top->addWidget(title,1);
   pin=new QToolButton;pin->setText("Поверх");pin->setCheckable(true);pin->setChecked(true);top->addWidget(pin);
   auto *closeBtn=new QToolButton;closeBtn->setText("×");top->addWidget(closeBtn);v->addLayout(top);
   connect(closeBtn,&QToolButton::clicked,this,&QWidget::close);
   connect(pin,&QToolButton::toggled,this,[this](bool on){auto at=pos();setWindowFlag(Qt::WindowStaysOnTopHint,on);move(at);show();});
   auto *center=new QHBoxLayout;face=new PetView;face->setFixedSize(72,78);face->setVisible(petOn());center->addWidget(face);
   auto *readings=new QVBoxLayout;server=new QLabel;server->setTextFormat(Qt::PlainText);server->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
   speed=new QLabel;ping=new QLabel;readings->addWidget(server);readings->addWidget(ping);readings->addWidget(speed);center->addLayout(readings,1);v->addLayout(center);
   auto *buttons=new QHBoxLayout;toggle=new QPushButton("Подключить");toggle->setStyleSheet("background:#65e5bd;color:#10271e;");switcher=new QPushButton("Сервер");buttons->addWidget(toggle,1);buttons->addWidget(switcher);v->addLayout(buttons);
   opacity=new QSlider(Qt::Horizontal);opacity->setRange(45,100);opacity->setValue(100);opacity->setToolTip("Прозрачность окна");v->addWidget(opacity);
   connect(opacity,&QSlider::valueChanged,this,[this](int n){setWindowOpacity(n/100.);});
 }
};
}

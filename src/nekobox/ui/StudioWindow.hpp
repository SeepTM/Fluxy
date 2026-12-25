#pragma once

#include "FluxyMotion.hpp"
#include "FluxPets.hpp"
#include <QAbstractButton>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QVariantAnimation>
#include <QWindow>
#include <QSettings>

namespace StudioWindow {

inline void toggleMaximized(QWidget *window) {
    if (window->isMaximized()) window->showNormal();
    else window->showMaximized();
}

class CaptionButton final : public QAbstractButton {
public:
    enum Action { Minimize, Maximize, Close };

    CaptionButton(Action action, QWidget *parent) : QAbstractButton(parent), action_(action) {
        setFixedSize(46, 34);
        setObjectName(action == Close ? "studioClose" : action == Maximize ? "studioMaximize" : "studioMinimize");
        setFocusPolicy(Qt::ClickFocus);
        refresh();
        connect(this, &QAbstractButton::clicked, this, [this] {
            if (action_ == Minimize) window()->showMinimized();
            else if (action_ == Maximize) toggleMaximized(window());
            else window()->close(); // Let MainWindow::closeEvent handle the tray.
        });
    }

    void refresh() {
        const auto text = action_ == Close ? QStringLiteral("Закрыть")
            : action_ == Minimize ? QStringLiteral("Свернуть")
            : window()->isMaximized() ? QStringLiteral("Восстановить") : QStringLiteral("Развернуть");
        setAccessibleName(text);
        setToolTip(text);
        update();
    }

protected:
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        if (underMouse() || isDown()) {
            p.fillRect(rect(), action_ == Close
                ? QColor(isDown() ? "#b83240" : "#c42b36")
                : QColor(255, 255, 255, isDown() ? 32 : 20));
        }
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(underMouse()&&action_==Close?QColor(Qt::white):palette().color(QPalette::WindowText), 1.1));
        p.translate(23.5, 17.5);
        if (action_ == Minimize) p.drawLine(-5, 0, 5, 0);
        else if (action_ == Close) {
            p.drawLine(-5, -5, 5, 5);
            p.drawLine(-5, 5, 5, -5);
        } else if (window()->isMaximized()) {
            p.drawRect(-5, -3, 8, 8);
            p.drawPolyline(QPolygonF{QPointF(-3,-3), QPointF(-3,-5), QPointF(5,-5),
                                     QPointF(5,3), QPointF(3,3)});
        } else p.drawRect(-5, -5, 10, 10);
    }

private:
    Action action_;
};

// Let the platform perform drag/resize in native coordinates, including monitor changes.
class Grip final : public QWidget {
public:
    Grip(QWidget *parent, Qt::Edges edges, Qt::CursorShape cursor)
        : QWidget(parent), edges_(edges) { setCursor(cursor); }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && window()->windowHandle())
            window()->windowHandle()->startSystemResize(edges_);
    }

private:
    Qt::Edges edges_;
};

class Caption final : public QWidget {
public:
    explicit Caption(QMainWindow *host) : QWidget(host->centralWidget()), host_(host) {
        setObjectName("studioCaption");
        host->installEventFilter(this);
        parentWidget()->installEventFilter(this);
        arrange();
    }

protected:
    bool eventFilter(QObject *obj, QEvent *e) override {
        if (e->type() == QEvent::Resize || e->type() == QEvent::Show ||
            e->type() == QEvent::WindowStateChange) arrange();
        return QWidget::eventFilter(obj, e);
    }

    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && host_->windowHandle())
            host_->windowHandle()->startSystemMove();
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) toggleMaximized(host_);
    }

private:
    QMainWindow *host_;
    CaptionButton minimize_{CaptionButton::Minimize, this};
    CaptionButton maximize_{CaptionButton::Maximize, this};
    CaptionButton close_{CaptionButton::Close, this};
    Grip *grips_[8] = {
        new Grip(host_, Qt::TopEdge, Qt::SizeVerCursor),
        new Grip(host_, Qt::BottomEdge, Qt::SizeVerCursor),
        new Grip(host_, Qt::LeftEdge, Qt::SizeHorCursor),
        new Grip(host_, Qt::RightEdge, Qt::SizeHorCursor),
        new Grip(host_, Qt::TopEdge | Qt::LeftEdge, Qt::SizeFDiagCursor),
        new Grip(host_, Qt::BottomEdge | Qt::RightEdge, Qt::SizeFDiagCursor),
        new Grip(host_, Qt::TopEdge | Qt::RightEdge, Qt::SizeBDiagCursor),
        new Grip(host_, Qt::BottomEdge | Qt::LeftEdge, Qt::SizeBDiagCursor)
    };

    void arrange() {
        setGeometry(0, 0, parentWidget()->width(), 34);
        close_.move(width() - 46, 0);
        maximize_.move(width() - 92, 0);
        minimize_.move(width() - 138, 0);
        maximize_.refresh();
        raise();
        const int w = host_->width(), h = host_->height();
        constexpr int b = 5, c = 9;
        const QRect areas[] = {{c,0,w-2*c,b}, {c,h-b,w-2*c,b}, {0,c,b,h-2*c}, {w-b,c,b,h-2*c},
                               {0,0,c,c}, {w-c,h-c,c,c}, {w-c,0,c,c}, {0,h-c,c,c}};
        for (int i = 0; i < 8; ++i) {
            grips_[i]->setGeometry(areas[i]);
            grips_[i]->setVisible(!host_->isMaximized() && !host_->isFullScreen());
            grips_[i]->raise();
        }
    }
};

class SidebarCat final : public QWidget {
 int type=0,mood=0; qreal shown=0,phase=0;QPointF gaze;QPoint last;
 QTimer eyes,reset;QElapsedTimer idle;QVariantAnimation slide;
 bool tilt=false,asleep=false;
 void peek(bool up){
    if(!Fluxy::animate(this)){slide.stop();shown=1.;update();return;}
    slide.stop();slide.setDuration(Fluxy::motion()==1?150:220);slide.setStartValue(shown);slide.setEndValue(up?1.:0.);slide.setEasingCurve(QEasingCurve::OutCubic);slide.start();
 }
 void place(){
   auto*s=parentWidget();setFixedSize(s->width()<90?QSize(66,75):QSize(88,100));move((s->width()-width())/2,s->height()-height());
   bool fits=y()>=0;for(auto*b:s->findChildren<QAbstractButton*>())if(!b->isHidden()&&b->mapTo(s,QPoint()).y()+b->height()>y())fits=false;
   setVisible(fits&&Fluxy::petOn());
 }
public:
 explicit SidebarCat(QWidget*s):QWidget(s){
   setObjectName("showySidebarCat");setCursor(Qt::PointingHandCursor);setFixedSize(88,100);s->installEventFilter(this);idle.start();
   connect(&slide,&QVariantAnimation::valueChanged,this,[this](QVariant v){shown=v.toReal();update();});
   reset.setSingleShot(true);connect(&reset,&QTimer::timeout,this,[this]{mood=0;peek(underMouse());update();});
   connect(&eyes,&QTimer::timeout,this,[this]{
     if(!Fluxy::animate(this))return;
     if(underMouse()||mood==3){phase=std::fmod(phase+.24,6.283185);update();}
     else if(phase){phase=0;update();}
     auto pos=QCursor::pos();if(pos!=last){last=pos;idle.restart();}
     auto d=mapFromGlobal(pos)-rect().center();QPointF next(qBound(-2.,d.x()/65.,2.),qBound(-2.,d.y()/65.,2.));
     bool nap=idle.elapsed()>45000;if(nap!=asleep||gaze!=next){asleep=nap;gaze=next;update();}
   });place();
 }
 void syncMotion(){
   place();setToolTip(Fluxy::petName(type));slide.stop();eyes.stop();asleep=false;gaze={};phase=0;
   if(isVisible()&&Fluxy::motion())eyes.start(90);
   peek(true);reset.start(3100);update();
 }
 void choose(int i){if(i<0||i>=Fluxy::pets().size())return;type=i;qApp->setProperty("fluxId",i);setToolTip(Fluxy::petName(type));tilt=false;react(0);}
 void setLlama(bool on){choose(on?1:0);}
 void react(int m){mood=m;idle.restart();asleep=false;if(!isVisible()||window()->isMinimized())return;peek(true);reset.start(2600);update();}
protected:
 bool eventFilter(QObject*o,QEvent*e)override{
   if(e->type()==QEvent::Resize||e->type()==QEvent::LayoutRequest||e->type()==QEvent::Show)place();
   if(e->type()==QEvent::MouseMove||e->type()==QEvent::KeyPress)idle.restart();
   return QWidget::eventFilter(o,e);
 }
 void showEvent(QShowEvent*)override{syncMotion();}
 void hideEvent(QHideEvent*)override{eyes.stop();reset.stop();slide.stop();mood=0;}
 void enterEvent(QEnterEvent*)override{idle.restart();peek(true);}
 void leaveEvent(QEvent*)override{if(!reset.isActive())peek(false);}
 void mousePressEvent(QMouseEvent*)override{tilt=!tilt;react(3);}
 void paintEvent(QPaintEvent*)override{
   QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.scale(width()/88.,height()/100.);p.translate(44,55+(1-shown)*45);
   if(type==1){p.translate(0,-5-(1-shown)*10);p.rotate(tilt?-5:0);p.scale(.84,.84);p.translate(-50,-55);}
   else{p.rotate(tilt?-6:0);p.translate(-42,-42);p.scale(.84,.84);}
   auto now=QDate::currentDate();bool festive=(now.month()==12&&now.day()>=20)||(now.month()==1&&now.day()<=8)||qApp->property("fluxHoliday").toBool();
   if(phase){p.translate(50,55);p.scale(.91,.91);p.translate(-50,-55);}
   Fluxy::portrait(p,type,Fluxy::motion()?gaze:QPointF(),mood?mood:asleep?2:0,festive,Fluxy::scarf(type),phase);
   if(asleep&&!mood){p.setPen(qApp->palette().color(QPalette::Link));p.drawText(77,23,"Zz");}
 }
};
inline void bindPet(QComboBox *pet,QSettings &prefs){
    pet->setCurrentIndex(qMax(0,int(Fluxy::pets().indexOf(prefs.value("showybox/character","cat").toString()))));
    QObject::connect(pet,&QComboBox::currentIndexChanged,pet,[file=prefs.fileName()](int i){
        if(i>=0&&i<Fluxy::pets().size())QSettings(file,QSettings::IniFormat).setValue("showybox/character",Fluxy::pets().at(i));
    });
}
inline void install(QMainWindow *window, QWidget *sidebar) {
    if (!window || !window->centralWidget() || !sidebar || window->findChild<QWidget *>("studioCaption")) return;
    window->setWindowFlag(Qt::FramelessWindowHint);
    new Caption(window);
    auto *character = new SidebarCat(sidebar);
    if(auto *choice=window->findChild<QComboBox*>("fluxPet"))
        QObject::connect(choice,&QComboBox::currentIndexChanged,character,&SidebarCat::choose);
}

} // namespace StudioWindow

#pragma once
#include <nekobox/ui/StudioWindow.hpp>
#include <QButtonGroup>
#include <QHelpEvent>
#include <QToolTip>
#include <QGridLayout>
// Visual-only native layout helpers. No profile, core or network dependencies.
// Kept separate so a driver-free offscreen render can exercise the same layout.
#include <QBoxLayout>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QMainWindow>
#include <QGuiApplication>
#include <QScreen>
#include <QTableView>
#include <QSplitter>
#include <QStyle>
#include <QToolButton>
#include <QWidget>
#include <QPushButton>
#include <QCheckBox>
#include <QLineEdit>
#include <QTextBrowser>
#include <QMenu>
#include <QMenuBar>
#include <QStackedWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QEvent>
#include <QFileInfo>
#include <QFileIconProvider>
#include <QRegularExpression>
#include <QTimer>
#include <QPointer>
#include <QTabWidget>
#include <QTabBar>
#include <QListWidget>
#include <QItemSelectionModel>
#include <QPalette>
#include <QColor>
#include <QApplication>
#include <QPolygonF>
#include <QPainter>
#include <QIcon>
#include <QVariant>

namespace StudioDesign {
inline QPalette palette() {
    QPalette p;
    p.setColor(QPalette::Window,QColor("#101216"));
    p.setColor(QPalette::WindowText,QColor("#dce5ed"));
    p.setColor(QPalette::Base,QColor("#14171b"));
    p.setColor(QPalette::AlternateBase,QColor("#1b1f23"));
    p.setColor(QPalette::Text,QColor("#dce5ed"));
    p.setColor(QPalette::Button,QColor("#24292f"));
    p.setColor(QPalette::ButtonText,QColor("#dce5ed"));
    p.setColor(QPalette::BrightText,QColor("#ffffff"));
    p.setColor(QPalette::Highlight,QColor("#203b33"));
    p.setColor(QPalette::HighlightedText,QColor("#eafbf8"));
    p.setColor(QPalette::ToolTipBase,QColor("#243746"));
    p.setColor(QPalette::ToolTipText,QColor("#edf9fc"));
    p.setColor(QPalette::Link,QColor("#65e5bd"));
    p.setColor(QPalette::LinkVisited,QColor("#98bdde"));
    p.setColor(QPalette::Mid,QColor("#2b3846"));
    p.setColor(QPalette::Midlight,QColor("#314250"));
    p.setColor(QPalette::Dark,QColor("#0c141d"));
    p.setColor(QPalette::Light,QColor("#5b7485"));
    p.setColor(QPalette::Disabled,QPalette::Text,QColor("#798c9b"));
    p.setColor(QPalette::Disabled,QPalette::ButtonText,QColor("#798c9b"));
    p.setColor(QPalette::Disabled,QPalette::WindowText,QColor("#798c9b"));
    return p;
}
inline QLabel *label(const QString &name,const QString &text,QWidget *parent) {
    auto *l=new QLabel(text,parent);
    l->setObjectName(name);
    return l;
}
inline QFrame *frame(const QString &name,QWidget *parent) {
    auto *f=new QFrame(parent);
    f->setObjectName(name);
    f->setFrameShape(QFrame::NoFrame);
    return f;
}
inline QIcon toolbarIcon(int kind) {
    QPixmap pix(64,64); pix.fill(Qt::transparent); pix.setDevicePixelRatio(2);
    QPainter p(&pix); p.setRenderHint(QPainter::Antialiasing,true);
    QPen pen(qApp->palette().color(QPalette::WindowText),1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
    p.setPen(pen); p.setBrush(Qt::NoBrush);
    switch(kind){
    case 0:
        for(int y:{7,18}) for(int x:{7,18}) p.drawRoundedRect(QRectF(x,y,7,7),1.6,1.6);
        break;
    case 1:
        p.drawRoundedRect(QRectF(6,7,20,7),2,2); p.drawRoundedRect(QRectF(6,18,20,7),2,2);
        p.drawPoint(QPointF(10,10.5)); p.drawPoint(QPointF(10,21.5));
        p.drawLine(QPointF(16,10.5),QPointF(22,10.5)); p.drawLine(QPointF(16,21.5),QPointF(22,21.5));
        break;
    case 2:
        for(int y:{8,16,24}) p.drawLine(QPointF(6,y),QPointF(26,y));
        p.setBrush(QColor("#181c20")); p.drawEllipse(QPointF(12,8),2.6,2.6);
        p.drawEllipse(QPointF(21,16),2.6,2.6); p.drawEllipse(QPointF(15,24),2.6,2.6);
        break;
    case 3:
        p.drawLine(QPointF(9,16),QPointF(22,8)); p.drawLine(QPointF(9,16),QPointF(22,24));
        p.setBrush(QColor("#181c20")); p.drawEllipse(QPointF(8,16),3.3,3.3);
        p.drawEllipse(QPointF(24,7),3.3,3.3); p.drawEllipse(QPointF(24,25),3.3,3.3);
        break;
    default:
        p.drawEllipse(QPointF(16,16),10,10); p.drawPoint(QPointF(16,11));
        p.drawLine(QPointF(16,15),QPointF(16,22)); break;
    }
    p.end();
    return QIcon(pix);
}
inline void applyToolbarIcons(QMainWindow *window,bool studio=true){
    static const char *names[]={"toolButton_program","toolButton_server","toolButton_preferences","toolButton_routing","toolButton_update"};
    for(int i=0;i<5;++i){
        auto *button=window->findChild<QToolButton*>(names[i]); if(!button) continue;
        if(!button->property("studioOriginalIcon").isValid())
            button->setProperty("studioOriginalIcon",QVariant::fromValue(button->icon()));
        button->setIcon(studio?toolbarIcon(i):button->property("studioOriginalIcon").value<QIcon>());
    }
}

// Draw at twice the logical resolution to keep the fine strokes clean on HiDPI screens.
inline QIcon navigationIcon(const QString &key) {
    QPixmap pix(48,40);pix.fill(Qt::transparent);pix.setDevicePixelRatio(2);
    QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(qApp->palette().color(QPalette::WindowText),1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(key=="home") {
        p.drawPolygon(QPolygonF{{2,9},{10,2},{18,9},{18,18},{2,18}});
        p.drawRoundedRect(QRectF(8,13,4,5),.7,.7);
    } else if(key=="apps") {
        for(int x:{2,11})for(int y:{2,11})p.drawRoundedRect(QRectF(x,y,6.6,6.6),1.2,1.2);
    } else if(key=="servers") {
        for(int y:{2,11}){p.drawRoundedRect(QRectF(2,y,16,6.5),1.6,1.6);p.drawPoint(5,y+3);p.drawPoint(15,y+3);}
    } else if(key=="security") {
        p.drawPolygon(QPolygonF{{10,2},{18,5},{17,13},{10,19},{3,13},{2,5}});
        p.drawPolyline(QPolygonF{{6,10},{9,13},{14,7}});
    } else if(key=="stats") {
        for(int i=0;i<3;i++)p.drawRoundedRect(QRectF(2+i*6,12-i*5,4,6+i*5),1,1);
    } else if(key=="routes") {
        for(int sign:{1,-1}){
            p.save();p.translate(10,0);p.scale(sign,1);
            QPainterPath path(QPointF(0,18));path.cubicTo(0,10,1,9,8,3);
            p.drawPath(path);p.drawPolyline(QPolygonF{{3,3},{8,3},{8,8}});p.restore();
        }
    } else if(key=="logs") {
        p.drawRoundedRect(QRectF(3,2,14,16),2,2);
        for(int y:{7,10,13})p.drawLine(6,y,y==13?10:14,y);
    } else {
        p.translate(10,10);p.drawEllipse(QPointF(),2.6,2.6);
        QPainterPath gear;
        for(int i=0;i<8;i++){
            QTransform rot;rot.rotate(45*i);
            if(!i)gear.moveTo(-2.2,-6.7);
            for(auto point:QPolygonF{{-1.6,-8.6},{1.6,-8.6},{2.2,-6.7},{3.18,-6.29}})
                gear.lineTo(rot.map(point));
        }
        gear.closeSubpath();p.drawPath(gear);
    }
    p.end();return QIcon(pix);
}
class ServerTile final:public QWidget {
public:
    explicit ServerTile(QWidget *parent):QWidget(parent){setFixedSize(88,88);}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor("#30363c"));p.setBrush(QColor("#1a1f24"));
        p.drawRoundedRect(QRectF(0.5,0.5,87,87),18,18);
        p.setPen(QPen(QColor("#c5cad0"),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.translate(44,40);
        p.drawPolygon(QPolygonF{{-6,7},{-10,25},{10,25},{6,7},{0,1}});
        p.drawLine(0,17,0,19);
        p.rotate(45);
        for(int i=0;i<4;i++){p.drawPolygon(QPolygonF{{-1,2},{-2,21},{2,21},{1,2}});p.rotate(90);}
        p.drawEllipse(QPointF(),3.4,3.4);
    }
};
class ApplicationRow final:public QWidget {
    QIcon icon;
    QString name;
public:
    explicit ApplicationRow(QWidget *parent):QWidget(parent){setFixedHeight(46);hide();}
    void bind(QListWidgetItem *item) {
        setVisible(item!=nullptr);
        if(!item)return;
        QFileInfo info(item->data(Qt::UserRole).toString());
        if(info.filePath().isEmpty()){hide();return;}
        name=item->data(Qt::UserRole+1).toBool()?info.fileName():info.completeBaseName();
        if(name.isEmpty())name=item->text();
        setAccessibleName(name);setToolTip(info.filePath());
        icon=item->icon();
        if(icon.isNull())icon=QFileIconProvider().icon(info);
        update();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        p.setPen(QColor("#30363c"));p.drawLine(0,height()-1,width(),height()-1);
        icon.paint(&p,QRect(8,9,27,27));
        auto f=font();f.setPixelSize(15);p.setFont(f);p.setPen(palette().windowText().color());
        p.drawText(rect().adjusted(54,0,-3,0),Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(name,Qt::ElideMiddle,width()-57));
    }
};

class Sparkline final:public QWidget{
public:
    explicit Sparkline(QWidget *parent=nullptr):QWidget(parent){setObjectName("studioSparkline");setMinimumHeight(88);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void addSample(qreal received,qreal sent){
        auto prev=QPointF(rx.isEmpty()?0:rx.last(),tx.isEmpty()?0:tx.last());
        rx.append(qMax<qreal>(0,received));tx.append(qMax<qreal>(0,sent));
        auto id=++revision;
        if(Fluxy::animate(this))Fluxy::tween(this,prev,QPointF(rx.last(),tx.last()),[this,id](QVariant v){if(id==revision){rx.last()=v.toPointF().x();tx.last()=v.toPointF().y();update();}});
        while(rx.size()>60){rx.removeFirst();tx.removeFirst();}
        update();
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing,true);
        const auto bounds=QRectF(rect()).adjusted(2,7,-2,-7);
        p.setPen(QPen(QColor("#30363c"),1));p.drawLine(bounds.bottomLeft(),bounds.bottomRight());
        if(rx.size()<2){
            p.setPen(QColor("#9aa5ae"));
            p.drawText(bounds,Qt::AlignCenter,QStringLiteral("Пока нет данных"));
            return;
        }
        qreal maxValue=1.0;for(auto v:rx)maxValue=qMax(maxValue,v);for(auto v:tx)maxValue=qMax(maxValue,v);
        auto points=[&](const QList<qreal>& v){QPolygonF result;for(int i=0;i<v.size();++i)
            result<<QPointF(bounds.left()+bounds.width()*i/(v.size()-1),bounds.bottom()-bounds.height()*v[i]/maxValue);return result;};
        const auto down=points(rx),up=points(tx);
        const QColor accent=qApp->palette().color(QPalette::Link);
        auto smooth=[](const QPolygonF &points){
            QPainterPath path(points.first());
            for(int i=1;i<points.size();++i){
                const auto a=points[i-1],b=points[i];
                const auto mid=(a.x()+b.x())/2;
                path.cubicTo(mid,a.y(),mid,b.y(),b.x(),b.y());
            }
            return path;
        };
        auto line=smooth(down),fill=line;
        fill.lineTo(bounds.bottomRight());fill.lineTo(bounds.bottomLeft());fill.closeSubpath();
        QLinearGradient gradient(bounds.topLeft(),bounds.bottomLeft());
        QColor shade=accent;shade.setAlpha(45);gradient.setColorAt(0,shade);
        shade.setAlpha(0);gradient.setColorAt(1,shade);p.fillPath(fill,gradient);
        p.setPen(QPen(QColor("#71808a"),1.5));p.drawPath(smooth(up));
        p.setPen(QPen(accent,2));p.drawPath(line);
    }
    bool event(QEvent*e)override{
        if(e->type()==QEvent::ToolTip&&!rx.isEmpty()){
            auto *h=static_cast<QHelpEvent*>(e);
            int i=qBound(0,qRound((h->pos().x()-2.)/qMax(1,width()-4)*(rx.size()-1)),int(rx.size()-1));
            QToolTip::showText(h->globalPos(),QString("↓ %1/с   ↑ %2/с").arg(QLocale().formattedDataSize(rx[i]),QLocale().formattedDataSize(tx[i])),this);return true;
        }
        return QWidget::event(e);
    }
private:QList<qreal> rx,tx;quint64 revision=0;
};
inline void pushTrafficSample(QMainWindow *window,qreal down,qreal up){
    if(auto *chart=dynamic_cast<Sparkline*>(window->findChild<QWidget*>("studioSparkline")))chart->addSample(down,up);
}
inline void setTrafficTotals(QMainWindow *window,const QString &down,const QString &up){
    if(auto *l=window->findChild<QLabel*>("studioTrafficDown"))Fluxy::count(l,down);
    if(auto *l=window->findChild<QLabel*>("studioTrafficUp"))Fluxy::count(l,up);
}
inline void setProtocol(QMainWindow *window,const QString &protocol){
    if(auto *l=window->findChild<QLabel*>("studioProtocol"))l->setText(protocol);
}
inline void setAppModeState(QMainWindow *window,bool active,bool busy){
    auto *button=window->findChild<QPushButton*>("appProxyNav"); if(!button)return;
    button->setChecked(active);
    const auto value=active?QStringLiteral("active"):busy?QStringLiteral("pending"):QStringLiteral("idle");
    if(button->property("studioState").toString()!=value){
        button->setProperty("studioState",value);button->style()->unpolish(button);button->style()->polish(button);
    }
    if(auto *hint=window->findChild<QLabel*>("studioModeLabel")){
        QStringList modes;
        if(active)modes<<QStringLiteral("Только выбранные приложения");
        else if(busy)modes<<QStringLiteral("Прокси приложений меняет состояние…");
        for(auto *box:button->parentWidget()->findChildren<QCheckBox*>()){
            if(!box->isChecked())continue;
            if(box->objectName()=="checkBox_VPN")modes<<QStringLiteral("TUN");
            if(box->objectName()=="checkBox_SystemProxy")modes<<QStringLiteral("Системный прокси");
        }
        hint->setText(modes.isEmpty()?QStringLiteral("Без режима работает только локальный прокси. Для отдельных программ выберите «Приложения»."):modes.join(QStringLiteral("  ·  ")));
    }
}

inline void updateSelectedServer(QMainWindow *window) {
    auto *table=window->findChild<QTableView*>("proxyListTable");
    auto *selected=window->findChild<QLabel*>("studioSelectedProfile");
    if(!table||!selected||!table->selectionModel()) return;
    auto rows=table->selectionModel()->selectedRows();
    auto *stateBadge=window->findChild<QLabel*>("studioStatus");
    const bool active=stateBadge && stateBadge->property("studioState").toString()==QStringLiteral("active");
    QString name;
    if(!rows.isEmpty()) {
        const auto idx=rows.first();
        const int nameColumn=idx.model()->columnCount()>2?2:0;
        name=idx.sibling(idx.row(),nameColumn).data(Qt::DisplayRole).toString();
        if(!active){
            QString protocol=idx.sibling(idx.row(),0).data().toString();
            static const QRegularExpression latency(QStringLiteral("(\\d+)\\s*ms\\b"));
            const auto match=latency.match(idx.sibling(idx.row(),3).data().toString());
            if(match.hasMatch())protocol+=QStringLiteral("  ·  %1 мс").arg(match.captured(1));
            setProtocol(window,protocol);
        }
    }
    selected->setText(name.trimmed().isEmpty()?QStringLiteral("Сервер не выбран"):name);
    if(!active && rows.isEmpty())setProtocol(window,table->model()->rowCount()?QStringLiteral("Выберите строку в разделе «Серверы»"):QStringLiteral("Добавьте сервер или подписку"));
    selected->setToolTip(selected->text());
}
inline void setProfileState(QMainWindow *window,bool connected) {
    auto *badge=window->findChild<QLabel*>("studioStatus");
    if(!badge) return;
    const auto value=connected?QStringLiteral("active"):QStringLiteral("idle");
    if(badge->property("studioState").toString()!=value){
        badge->setProperty("studioState",value);
        badge->style()->unpolish(badge);
        badge->style()->polish(badge);
    }
    badge->setText(connected?QStringLiteral("●  Подключено"):QStringLiteral("○  Не подключено"));
    badge->setAccessibleName(connected?QStringLiteral("Подключено"):QStringLiteral("Не подключено"));
    if(auto *selected=window->findChild<QLabel*>("studioSelectedProfile")) selected->setVisible(!connected);
    if(auto *running=window->findChild<QLabel*>("label_running")) running->setVisible(connected);
    if(auto *card=window->findChild<QFrame*>("studioConnectionCard"))
        if(auto *choose=card->findChild<QPushButton*>("studioLink"))
            choose->setText(connected?QStringLiteral("Сменить сервер"):QStringLiteral("Выбрать сервер"));
    if(!connected) updateSelectedServer(window);
}
inline void setPrimaryVisible(QMainWindow *window,bool visible){
    if(auto *primary=window->findChild<QPushButton*>("studioConnect"))primary->setVisible(visible);
}
inline void syncPrimaryButton(QMainWindow *window,int phase,bool enabled){
    auto *primary=window->findChild<QPushButton*>("studioConnect");
    if(!primary)return;
    Fluxy::busy(primary,phase==1||phase==3);
    primary->setEnabled(enabled && phase!=1 && phase!=3);
    primary->setText(phase==1?QStringLiteral("Подключение…"):phase==2?QStringLiteral("Отключить"):phase==3?QStringLiteral("Отключение…"):QStringLiteral("Подключить"));
    if(auto *button=window->findChild<QPushButton*>("studioServerConnect")){
        button->setEnabled(primary->isEnabled() && !window->property("fluxAppPending").toBool());
        button->setText(window->property("fluxAppLive").toBool()?QStringLiteral("Сменить сервер"):
                        window->property("fluxAppPending").toBool()?QStringLiteral("Подождите…"):primary->text());
    }
}
class ResponsiveDashboard final: public QObject {
public:
    ResponsiveDashboard(QWidget *viewport,QBoxLayout *lower,QBoxLayout *modes,QBoxLayout *server):QObject(viewport),lower_(lower),modes_(modes),server_(server){viewport->installEventFilter(this);apply(viewport->width());}
    bool eventFilter(QObject *obj,QEvent *event)override{
        if(event->type()==QEvent::Resize)if(auto *widget=qobject_cast<QWidget*>(obj))apply(widget->width());
        return QObject::eventFilter(obj,event);
    }
private:
    QPointer<QBoxLayout> lower_,modes_,server_;
    void apply(int width){if(!lower_||!modes_||!server_)return;const auto dir=width<620?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight;
        if(lower_->direction()!=dir)lower_->setDirection(dir);
        auto modeDir=width<490?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight;
        if(modes_->direction()!=modeDir){
            modes_->setDirection(modeDir);
            for(int i=1;i<modes_->count();i+=2)
                modes_->itemAt(i)->widget()->setFixedSize(width<490?QSize(0,0):QSize(1,28));
        }
        if(server_->direction()!=dir)server_->setDirection(dir);
    }
};
inline void navigate(QMainWindow *window,const QString &page);
}
#include <nekobox/ui/FluxWorkspace.hpp>
namespace StudioDesign {
inline void navigate(QMainWindow *window,const QString &page) {
    if(page=="stats"||page=="security"){
        if(auto *button=window->findChild<QPushButton*>(page=="stats"?"fluxStats":"fluxSecurity"))button->click();
        return;
    }
    auto *stack=window->findChild<QStackedWidget*>("studioPages");
    if(!stack||!leaveDetail(stack)) return;
    auto *home=stack->findChild<QWidget*>("studioDashboard");
    auto *work=stack->findChild<QWidget*>("studioWorkspace");
    auto *settings=stack->findChild<QWidget*>("studioSettings");
    auto *servers=window->findChild<QTabWidget*>("tabWidget");
    auto *stats=window->findChild<QTabWidget*>("stats_widget");
    auto *filters=window->findChild<QFrame*>("studioServerFilters");
    auto *title=window->findChild<QLabel*>("studioWorkspaceTitle");
    auto *subtitle=window->findChild<QLabel*>("studioWorkspaceSubtitle");
    if(window->property("fluxPage")!=page){Fluxy::fade(stack);window->setProperty("fluxPage",page);}
    if(auto *button=window->findChild<QPushButton*>("studioServerConnect"))button->setVisible(page=="servers");
    if(auto *b=window->findChild<QPushButton*>("fluxActions")){
        b->hide();b->setText(page=="servers"?"★ Выбор":"Наборы");
    }
    if(auto *b=window->findChild<QPushButton*>("fluxStats"))b->hide();
    if(auto *routes=window->findChild<QWidget*>("studioRouteMenus"))routes->setVisible(page=="routes");
    if(auto *views=window->findChild<QFrame*>("studioLogViews"))views->setVisible(page=="logs");
    if(page=="home"){
        stack->setCurrentWidget(home); updateSelectedServer(window);
    }else if(page=="settings"){
        stack->setCurrentWidget(settings);
    }else {
        stack->setCurrentWidget(work);
        const bool serverPage=page=="servers";
        if(filters) filters->setVisible(serverPage);
        if(servers) servers->setVisible(serverPage);
        if(stats) {
            stats->setVisible(!serverPage);
            if(!serverPage){
                QWidget *target=nullptr;
                if(page=="apps") target=stats->findChild<QWidget*>("studioAppPage");
                else if(page=="routes") target=stats->findChild<QWidget*>("routes_tab");
                else if(page=="logs") target=stats->findChild<QWidget*>("Logs");
                if(target) stats->setCurrentWidget(target);
                stats->tabBar()->hide();
            }
        }
        if(title) title->setText(serverPage?QStringLiteral("Серверы"):page=="apps"?QStringLiteral("Приложения"):page=="routes"?QStringLiteral("Маршруты"):QStringLiteral("Журнал"));
        if(subtitle){
            subtitle->setVisible(!serverPage&&page!="apps");
            subtitle->setText(serverPage?QStringLiteral("Добавьте подписку или выберите сервер для подключения."):
                page=="apps"?QStringLiteral("Выберите программы для прокси. Для подключения нужны права администратора."):
                page=="routes"?QStringLiteral("Задайте, какие адреса открывать напрямую, через прокси или блокировать."):
                QStringLiteral("События клиента, активные соединения и расход трафика."));
        }
    }
    const auto nav=window->findChildren<QPushButton*>();
    for(auto *button:nav){
        if(!button->property("studioPage").isValid()) continue;
        const bool current=button->property("studioPage").toString()==page;
        if(button->property("studioNavActive").toBool()!=current){
            if(current)Fluxy::moveHighlight(button);
            button->setProperty("studioNavActive",current);
            button->style()->unpolish(button); button->style()->polish(button);
        }
    }
}
inline void syncAppSummary(QMainWindow *window,QWidget *panel) {
    auto *summary=window->findChild<QLabel*>("studioAppSummary");
    auto *list=panel->findChild<QListWidget*>("appProxyList");
    if(!summary||!list) return;
    QList<ApplicationRow*> rows;
    for(auto *child:summary->parentWidget()->children())
        if(auto *row=dynamic_cast<ApplicationRow*>(child))rows.append(row);
    const auto update=[summary,list,rows] {
        int folders=0;
        QList<QListWidgetItem*> enabled;
        for(int i=0;i<list->count();++i){
            auto *item=list->item(i);
            if(item->data(Qt::UserRole+4).toBool())continue;
            enabled<<item;if(item->data(Qt::UserRole+1).toBool())++folders;
        }
        for(int i=0;i<rows.size();++i)rows.at(i)->bind(enabled.value(i));
        summary->setVisible(enabled.isEmpty()||enabled.size()>3);
        summary->setText(enabled.size()?QStringLiteral("+ ещё %1").arg(enabled.size()-3):QStringLiteral("Нет выбранных приложений"));
        summary->setToolTip(QStringLiteral("%1 приложений · %2 папок").arg(enabled.size()-folders).arg(folders));
    };
    QObject::connect(list->model(),&QAbstractItemModel::rowsInserted,summary,[update]{update();});
    QObject::connect(list->model(),&QAbstractItemModel::rowsRemoved,summary,[update]{update();});
    QObject::connect(list->model(),&QAbstractItemModel::modelReset,summary,update);
    QObject::connect(list->model(),&QAbstractItemModel::dataChanged,summary,[update]{update();});
    update();
}
inline bool applyMainWindow(QMainWindow *window) {
    QWidget *central=window->centralWidget();
    if(!central || central->findChild<QStackedWidget*>("studioPages")) return false;
    auto *outer=qobject_cast<QVBoxLayout*>(central->layout());
    auto *toolbar=central->findChild<QHBoxLayout*>("horizontalLayout_2");
    auto *modes=central->findChild<QVBoxLayout*>("verticalLayout_4");
    auto *footer=central->findChild<QHBoxLayout*>("horizontalLayout");
    auto *splitter=central->findChild<QSplitter*>("splitter");
    auto *start=central->findChild<QToolButton*>("start_stop_button");
    auto *toolbox=central->findChild<QFrame*>("toolbox_group");
    auto *search=central->findChild<QLineEdit*>("searchBox");
    auto *test=central->findChild<QPushButton*>("url_test_button");
    auto *data=central->findChild<QTextBrowser*>("data_view");
    auto *running=central->findChild<QLabel*>("label_running");
    auto *speed=central->findChild<QLabel*>("label_speed");
    auto *inbound=central->findChild<QLabel*>("label_inbound");
    if(!outer||!toolbar||!modes||!footer||!splitter||!start||!toolbox||!search||!test||!data||!running||!speed||!inbound) return false;

    // Transfer existing widgets & layouts; the original server/stats tabs
    // remain the two children of the original splitter, untouched.
    toolbar->removeItem(modes); modes->setParent(nullptr);
    for(auto *widget:QList<QWidget*>{start,search,test,data}) toolbar->removeWidget(widget);
    outer->removeItem(toolbar); toolbar->setParent(nullptr);
    for(auto *widget:QList<QWidget*>{running,speed,inbound}) footer->removeWidget(widget);
    outer->removeItem(footer); footer->setParent(nullptr);
    outer->removeWidget(splitter);
    outer->setContentsMargins(0,0,0,0); outer->setSpacing(0);

    auto *body=new QHBoxLayout();body->setContentsMargins(0,0,0,0);body->setSpacing(0);
    outer->addLayout(body,1);
    auto *sidebar=frame("studioSidebar",central);
    auto *side=new QVBoxLayout(sidebar);side->setContentsMargins(11,22,9,16);side->setSpacing(4);
    auto *brand=new QHBoxLayout();brand->setContentsMargins(8,0,0,0);brand->setSpacing(7);
    auto *mark=label("studioMark","",sidebar);mark->setPixmap(Fluxy::logo(32));mark->setFixedSize(32,32);mark->setAlignment(Qt::AlignCenter);
    brand->addWidget(mark);
    auto *brandText=new QVBoxLayout(); brandText->setSpacing(0);
    brandText->addWidget(label("studioBrand","Fluxy",sidebar));
    brand->addLayout(brandText,1); side->addLayout(brand);
    auto *mini=new QPushButton("Mini",sidebar);mini->setObjectName("fluxMiniOpen");mini->setToolTip("Открыть Fluxy Mini");
    mini->setStyleSheet("padding:3px 6px;font-size:12px;");brand->addWidget(mini);
    side->addSpacing(25);
    auto addNav=[&](const QString &key,const QString &text){
        auto *b=new QPushButton(text,sidebar);b->setObjectName("studioNav");b->setProperty("studioPage",key);b->setProperty("studioNavActive",false);b->setMinimumHeight(40);
        b->setIcon(navigationIcon(key));b->setIconSize(QSize(24,20));
        b->setText(QStringLiteral("  ")+text);b->setAccessibleName(text);
        QObject::connect(b,&QPushButton::clicked,window,[window,key,b]{b->setFocus(Qt::OtherFocusReason);navigate(window,key);});
        side->addWidget(b);
    };
    addNav("home",QStringLiteral("Главная"));
    addNav("servers",QStringLiteral("Серверы"));
    addNav("apps",QStringLiteral("Приложения"));
#ifdef Q_OS_WIN
    addNav("stats",QStringLiteral("Мониторинг"));
#else
    addNav("routes",QStringLiteral("Маршруты"));
    addNav("logs",QStringLiteral("Журнал"));
#endif
    addNav("settings",QStringLiteral("Настройки"));
    side->addStretch(1);
    sidebar->setFixedWidth(194);body->addWidget(sidebar,0);

    auto *content=new QWidget(central);content->setObjectName("studioContent");
    auto *contentLayout=new QVBoxLayout(content);contentLayout->setContentsMargins(36,36,27,22);contentLayout->setSpacing(8);
    auto *stack=new QStackedWidget(content);stack->setObjectName("studioPages");
    contentLayout->addWidget(data);contentLayout->addWidget(stack,1); body->addWidget(content,1);
    auto syncReport=[data]{data->setVisible(!data->document()->toPlainText().trimmed().isEmpty());};
    QObject::connect(data->document(),&QTextDocument::contentsChanged,data,syncReport);
    syncReport();

    auto *dashboardPage=new QScrollArea(stack);dashboardPage->setObjectName("studioDashboard");dashboardPage->setFrameShape(QFrame::NoFrame);dashboardPage->setWidgetResizable(true);
    auto *dashboard=new QWidget(dashboardPage);dashboard->setObjectName("studioDashboardContent");dashboardPage->setWidget(dashboard);
    auto *dash=new QVBoxLayout(dashboard);dash->setContentsMargins(0,8,0,0);dash->setSpacing(0);
    auto *dashHeading=new QHBoxLayout();dashHeading->setSpacing(21);
    dashHeading->addWidget(label("studioPageTitle",QStringLiteral("Подключение"),dashboard));
    auto *badge=label("studioStatus",QStringLiteral("○ Не подключено"),dashboard);badge->setProperty("studioState","idle");
    badge->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);dashHeading->addWidget(badge);dashHeading->addStretch();
    dash->addLayout(dashHeading);dash->addSpacing(33);
    auto *connection=frame("studioConnectionCard",dashboard);
    auto *connectionLayout=new QHBoxLayout(connection);connectionLayout->setContentsMargins(0,0,0,0);connectionLayout->setSpacing(21);
    auto *identity=new QHBoxLayout();identity->setSpacing(21);
    identity->addWidget(new ServerTile(connection));
    auto *left=new QVBoxLayout();left->setSpacing(7);left->setContentsMargins(0,0,0,0);
    left->setAlignment(Qt::AlignVCenter);
    auto *selected=label("studioSelectedProfile",QStringLiteral("Сервер не выбран"),connection);selected->setTextFormat(Qt::PlainText);left->addWidget(selected);
    running->setObjectName("label_running");running->setTextFormat(Qt::PlainText);left->addWidget(running);
    auto *protocol=label("studioProtocol",QStringLiteral("Откройте раздел «Серверы»"),connection);left->addWidget(protocol);
    auto *choose=new QPushButton(QStringLiteral("Выбрать сервер"),connection);choose->setObjectName("studioLink");
    choose->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    QObject::connect(choose,&QPushButton::clicked,window,[window]{navigate(window,"servers");});
    for(auto *text:{selected,running,protocol}){
        text->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        text->setWordWrap(true);
    }
    identity->addLayout(left,1);
    connectionLayout->addLayout(identity,1);
    auto *buttonArea=new QVBoxLayout();buttonArea->setSpacing(5);buttonArea->setAlignment(Qt::AlignVCenter);
    auto *hiddenControl=new QWidget(connection);hiddenControl->hide();start->setParent(hiddenControl);
    auto *primary=new QPushButton(QStringLiteral("Подключить"),connection);primary->setObjectName("studioConnect");primary->setMinimumSize(184,42);
    primary->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    primary->setAccessibleName(QStringLiteral("Подключить или отключить профиль"));
    QObject::connect(primary,&QPushButton::clicked,window,[window,start]{
        auto *table=window->findChild<QTableView*>("proxyListTable");
        if(!window->property("fluxCanStop").toBool() && table && table->selectionModel() && table->selectionModel()->selectedRows().isEmpty()){
            navigate(window,"servers");return;
        }
        start->click();
    });
    buttonArea->addWidget(primary);buttonArea->addWidget(choose);connectionLayout->addLayout(buttonArea,0);
    dash->addWidget(connection);dash->addSpacing(33);
    auto *modeCard=frame("studioModeBar",dashboard);
    auto *dns=central->findChild<QCheckBox*>("system_dns");
    if(dns)modes->removeWidget(dns);
    modes->setDirection(QBoxLayout::LeftToRight);modes->setContentsMargins(3,2,3,2);modes->setSpacing(2);
    modeCard->setLayout(modes);
    auto *appButton=new QPushButton(QStringLiteral("Приложения"),modeCard);
    appButton->setObjectName("appProxyNav");
    QObject::connect(appButton,&QPushButton::clicked,window,[window,appButton]{
        appButton->setChecked(appButton->property("studioState")=="active");
        navigate(window,"apps");
    });
    modes->insertWidget(0,appButton,1);
    appButton->setCheckable(true);
    appButton->setToolTip(QStringLiteral("Открыть управление прокси приложений"));
    auto *hint=label("studioModeLabel",QStringLiteral("Выберите режим подключения"),dashboard);
    hint->setWordWrap(true);
    for(auto *source:modeCard->findChildren<QCheckBox*>()){
        // Keep the original clicked handlers, including their rollback on failure.
        auto *button=new QPushButton(source->objectName()=="checkBox_VPN"?QStringLiteral("TUN"):QStringLiteral("Системный прокси"),modeCard);
        button->setCheckable(true);button->setChecked(source->isChecked());
        button->setEnabled(source->isEnabled());
        delete modes->replaceWidget(source,button);
        source->hide();
        QObject::connect(button,&QPushButton::clicked,source,[source,button]{
            source->click();button->setChecked(source->isChecked());
        });
        QObject::connect(source,&QCheckBox::toggled,button,&QPushButton::setChecked);
        QObject::connect(source,&QCheckBox::toggled,hint,[window,appButton]{
            auto state=appButton->property("studioState").toString();
            setAppModeState(window,state=="active",state=="pending");
        });
    }
    for(int i=0;i<modes->count();++i){
        if(auto *b=qobject_cast<QPushButton*>(modes->itemAt(i)->widget()))QObject::connect(b,&QPushButton::toggled,b,[b](bool on){if(on)Fluxy::moveHighlight(b);});
        modes->setStretch(i,1);
        modes->itemAt(i)->widget()->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
    for(int index=modes->count()-1;index>0;--index){
        auto *separator=new QFrame(modeCard);
        separator->setFixedSize(1,28);separator->setStyleSheet("background: #30363c;");
        modes->insertWidget(index,separator,0,Qt::AlignCenter);
        auto *before=qobject_cast<QPushButton*>(modes->itemAt(index-1)->widget());
        auto *after=qobject_cast<QPushButton*>(modes->itemAt(index+1)->widget());
        auto refresh=[separator,before,after]{
            separator->setVisible(!before->isChecked() && !after->isChecked());
        };
        QObject::connect(before,&QPushButton::toggled,separator,refresh);
        QObject::connect(after,&QPushButton::toggled,separator,refresh);
        refresh();
    }
    dash->addWidget(modeCard);dash->addSpacing(9);dash->addWidget(hint);dash->addSpacing(37);
    auto *appsCard=frame("studioAppsCard",dashboard);auto *apps=new QVBoxLayout(appsCard);apps->setContentsMargins(0,0,29,0);apps->setSpacing(0);
    auto *appsText=new QHBoxLayout();appsText->setSpacing(5);
    appsText->addWidget(label("studioCardTitle",QStringLiteral("Приложения"),appsCard));
    appsText->addStretch(1);
    auto *appsGo=new QPushButton(QStringLiteral("Управлять"),appsCard);appsGo->setObjectName("studioLink");
    QObject::connect(appsGo,&QPushButton::clicked,window,[window]{navigate(window,"apps");});appsText->addWidget(appsGo);apps->addLayout(appsText);
    apps->addSpacing(13);
    for(int i=0;i<3;++i)apps->addWidget(new ApplicationRow(appsCard));
    auto *summary=label("studioAppSummary",QStringLiteral("Нет выбранных приложений"),appsCard);summary->setWordWrap(true);apps->addWidget(summary);apps->addStretch(1);
    auto *lower=new QHBoxLayout();lower->setSpacing(27);lower->addWidget(appsCard,51);
    auto *metricLine=frame("studioMetricLine",dashboard);metricLine->setLayout(footer);footer->setContentsMargins(0,0,0,0);footer->setSpacing(10);
    auto *trafficCard=frame("studioMetric",metricLine);auto *traffic=new QVBoxLayout(trafficCard);traffic->setContentsMargins(0,0,0,0);traffic->setSpacing(11);
    traffic->addWidget(label("studioCardTitle",QStringLiteral("Трафик"),trafficCard));
    auto *totals=new QHBoxLayout();totals->setSpacing(15);
    auto *received=new QVBoxLayout();received->setSpacing(4);
    received->addWidget(label("studioMetricCaption",QStringLiteral("Получено"),trafficCard));received->addWidget(label("studioTrafficDown",QStringLiteral("—"),trafficCard));
    auto *sent=new QVBoxLayout();sent->setSpacing(4);
    sent->addWidget(label("studioMetricCaption",QStringLiteral("Отправлено"),trafficCard));sent->addWidget(label("studioTrafficUp",QStringLiteral("—"),trafficCard));
    auto *divider=new QFrame(trafficCard);divider->setFixedWidth(1);divider->setStyleSheet("background: #30363c;");
    totals->addLayout(received,1);totals->addWidget(divider);totals->addLayout(sent,1);traffic->addLayout(totals);
    traffic->addWidget(new Sparkline(trafficCard),1);
    footer->addWidget(trafficCard,1);lower->addWidget(metricLine,49);dash->addLayout(lower);
    new ResponsiveDashboard(dashboardPage->viewport(),lower,modes,connectionLayout);

    dash->addStretch(1);
    stack->addWidget(dashboardPage);

    auto *workspace=new QWidget(stack);workspace->setObjectName("studioWorkspace");
    auto *work=new QVBoxLayout(workspace);work->setContentsMargins(0,0,0,0);work->setSpacing(12);
    auto *heading=new QHBoxLayout();
    heading->addWidget(label("studioWorkspaceTitle",QStringLiteral("Серверы"),workspace),1);
    auto *fluxActions=new QPushButton("Наборы",workspace);fluxActions->setObjectName("fluxActions");heading->addWidget(fluxActions);
    auto *fluxStats=new QPushButton("Статистика",workspace);fluxStats->setObjectName("fluxStats");heading->addWidget(fluxStats);
    auto *connectServer=new QPushButton(QStringLiteral("Подключить"),workspace);
    connectServer->setObjectName("studioServerConnect");
#ifndef Q_OS_WIN
    QObject::connect(connectServer,&QPushButton::clicked,start,&QToolButton::click);
#endif
    heading->addWidget(connectServer);
    auto *routeMenus=new QWidget(workspace);routeMenus->setObjectName("studioRouteMenus");
    auto *routeRow=new QHBoxLayout(routeMenus);routeRow->setContentsMargins(0,0,0,0);
    auto actionButton=[window](QWidget *parent,const QString &text,const char *name){
        auto *button=new QPushButton(text,parent);
        auto *action=window->findChild<QAction*>(name);
        if(!action){button->setEnabled(false);return button;}
        button->setEnabled(action->isEnabled());
        QObject::connect(action,&QAction::changed,button,[button,action]{button->setEnabled(action->isEnabled());});
        QObject::connect(button,&QPushButton::clicked,action,&QAction::trigger);
        return button;
    };
    routeRow->addWidget(actionButton(routeMenus,QStringLiteral("Профили"),"menu_routing_settings"));
    auto *rules=new QPushButton(QStringLiteral("Правила"),routeMenus);
    rules->setMenu(window->findChild<QMenu*>("menuRouting_Menu"));routeRow->addWidget(rules);
    heading->addWidget(routeMenus);work->addLayout(heading);
    auto *subtitle=label("studioWorkspaceSubtitle",QString(),workspace);
    subtitle->setWordWrap(true);work->addWidget(subtitle);

    auto *filters=frame("studioServerFilters",workspace);
    auto *filterLayout=new QVBoxLayout(filters);filterLayout->setContentsMargins(12,11,12,11);filterLayout->setSpacing(9);
    auto *actions=new QHBoxLayout();actions->setSpacing(7);
    auto *add=new QPushButton(QStringLiteral("Вставить ссылку"),filters);
    add->setObjectName("fluxPasteLink");
    auto popup=[window,filters](const QString &text,std::initializer_list<const char*> names){
        auto *button=new QPushButton(text,filters);
        auto *menu=new QMenu(button);
        for(auto name:names)if(auto *action=window->findChild<QAction*>(name))menu->addAction(action);
        button->setMenu(menu);return button;
    };
    add->setToolTip("Импортировать ссылку из буфера обмена");
    actions->addWidget(popup(QStringLiteral("Импорт"),{"menu_add_from_input","menu_add_from_clipboard","actionAdd_profile_from_File","menu_scan_qr"}));
    auto *subscriptions=popup(QStringLiteral("Подписки"),{"actionAdd_new_Group","menu_manage_groups"});
    subscriptions->menu()->setObjectName("studioSubscriptions");
    actions->addWidget(subscriptions);
    auto *changes=new QPushButton("Сводка",filters);changes->setObjectName("fluxChanges");changes->hide();actions->addWidget(changes);
    actions->addStretch();
    auto *moreServers=new QPushButton("•••",filters);
    moreServers->setToolTip("Импорт, подписки, проверка и сортировка");
    auto *menu=new QMenu(moreServers);moreServers->setMenu(menu);
    for(int i=0;i<2;++i){
        auto *b=qobject_cast<QPushButton*>(actions->itemAt(i)->widget());
        b->hide();b->menu()->setTitle(b->text());menu->addMenu(b->menu());
    }
    auto *summaryAction=menu->addAction("Сводка подписок",changes,&QPushButton::click);
    QObject::connect(menu,&QMenu::aboutToShow,menu,[summaryAction,changes]{summaryAction->setVisible(changes->isEnabled());});
    delete actions;
    auto *tools=new QHBoxLayout();tools->setObjectName("studioServerTools");tools->setSpacing(7);
    search->setPlaceholderText(QStringLiteral("Имя или адрес"));search->setClearButtonEnabled(true);
    search->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    tools->addWidget(search,1);tools->addWidget(add);
    auto *star=new QPushButton("☆",filters);star->setObjectName("fluxStar");star->setFixedWidth(42);star->setAccessibleName("Избранное");tools->addWidget(star);
    auto *sort=new QPushButton("мс ↑",filters);sort->setObjectName("fluxLatency");sort->setToolTip("Сначала серверы с меньшей задержкой");tools->addWidget(sort);
    tools->addWidget(actionButton(filters,"Проверить","actionUrl_Test_Selected"));
    test->hide();
    auto *profiles=new QPushButton(QStringLiteral("Ещё"),filters);
    profiles->setMenu(window->findChild<QMenu*>("menu_profiles"));tools->addWidget(profiles);
    for(int i=2;i<tools->count();++i){
        auto *b=qobject_cast<QPushButton*>(tools->itemAt(i)->widget());b->hide();
        if(b->menu()){menu->addMenu(b->menu());continue;}
        menu->addAction(b==star?"Избранное":b==sort?"По задержке":b->text(),b,&QPushButton::click);
    }
    menu->addAction("Выбор сервера",fluxActions,&QPushButton::click);
    tools->addWidget(moreServers);filterLayout->addLayout(tools);work->addWidget(filters);

    // Keep the original tabs and their signal handlers. The journal only exposes
    // its three views here. Apps and routes have dedicated sidebar entries.
    auto *views=frame("studioLogViews",workspace);
    auto *viewLayout=new QHBoxLayout(views);viewLayout->setContentsMargins(7,6,7,6);
    auto *stats=central->findChild<QTabWidget*>("stats_widget");
    if(auto *servers=central->findChild<QTabWidget*>("tabWidget")){
        servers->tabBar()->setDrawBase(false);
        servers->tabBar()->setElideMode(Qt::ElideRight);
        servers->setUsesScrollButtons(true);
    }
    if(stats){
        stats->setAutoFillBackground(false);
        stats->tabBar()->hide();
        auto addView=[stats,views,viewLayout](const char *id,const QString &text){
            auto *target=stats->findChild<QWidget*>(id);if(!target)return;
            auto *button=new QPushButton(text,views);button->setCheckable(true);
            auto sync=[stats,target,button]{button->setChecked(stats->currentWidget()==target);};
            QObject::connect(button,&QPushButton::clicked,stats,[stats,target,sync]{stats->setCurrentWidget(target);sync();});
            QObject::connect(stats,&QTabWidget::currentChanged,button,sync);
            sync();viewLayout->addWidget(button);
        };
        addView("Logs",QStringLiteral("События"));
        addView("connections_tab",QStringLiteral("Соединения"));
        addView("graph_tab",QStringLiteral("График"));
    }
    viewLayout->addStretch();work->addWidget(views);
    work->addWidget(splitter,1);
    splitter->setStyleSheet(QString());splitter->setHandleWidth(7);
    stack->addWidget(workspace);

    auto *settingsPage=new QScrollArea(stack);settingsPage->setObjectName("studioSettings");
    settingsPage->setWidgetResizable(true);settingsPage->setFrameShape(QFrame::NoFrame);
    auto *settings=new QWidget(settingsPage);settings->setObjectName("studioOptions");settingsPage->setWidget(settings);
    auto *settingsLayout=new QVBoxLayout(settings);settingsLayout->setContentsMargins(0,0,0,0);settingsLayout->setSpacing(13);
    auto *settingsHeading=new QHBoxLayout();
    settingsHeading->addWidget(label("studioPageTitle",QStringLiteral("Настройки"),settings),1);
    auto *more=new QPushButton(QStringLiteral("Все меню"),settings);
    auto *allMenus=new QMenu(more);for(auto *action:window->menuBar()->actions()) allMenus->addAction(action);more->setMenu(allMenus);
    settingsHeading->addWidget(more);settingsLayout->addLayout(settingsHeading);
    auto *advancedMode=new QCheckBox("Расширенный режим",settings);
    advancedMode->setObjectName("fluxAdvanced");
    advancedMode->setToolTip("Показать параметры ядра, TUN, портов и маршрутизации");
    settingsHeading->insertWidget(1,advancedMode);more->hide();
    auto *lookup=new QLineEdit;lookup->setObjectName("fluxLookup");lookup->setPlaceholderText("Найти настройку");lookup->setClearButtonEnabled(true);
    settingsLayout->addWidget(lookup);
    auto *quick=new QGridLayout();quick->setSpacing(12);settingsLayout->addLayout(quick);
    auto tile=[&](QString caption,QString hint,int icon,auto open,bool expert=false){
        auto *b=new QPushButton(caption,settings);b->setIcon(toolbarIcon(icon));b->setIconSize(QSize(26,26));
        b->setObjectName("studioOption");b->setProperty("fluxGlyph",icon);b->setMinimumHeight(74);
        b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Minimum);
        b->setProperty("expert",expert);b->setToolTip(hint);b->setAccessibleDescription(hint);
        b->setStyleSheet("QPushButton {text-align:left;padding:12px 14px;min-height:44px;max-height:62px;border-radius:13px;}");
        quick->addWidget(b,quick->count()/2,quick->count()%2);
        QObject::connect(b,&QPushButton::clicked,window,open);
    };
#ifdef Q_OS_WIN
    auto *startup=new QCheckBox(QStringLiteral("Запускать Fluxy при входе в Windows"),settings);
    auto *behaviour=frame("fluxOptionCard",settings);auto *launchLayout=new QVBoxLayout(behaviour);
    launchLayout->setContentsMargins(16,14,16,14);launchLayout->setSpacing(4);
    launchLayout->addWidget(label("studioSection",QStringLiteral("Запуск и окно"),behaviour));
    settingsLayout->addWidget(behaviour);
    startup->setObjectName("studioLogin");launchLayout->addWidget(startup);
    auto *automatic=new QCheckBox(QStringLiteral("Подключать приложения при входе в Windows"),settings);
    automatic->setObjectName("studioAutoApps");
    automatic->setToolTip(QStringLiteral("При включении выберите сервер. Windows может запросить права администратора."));
    launchLayout->addWidget(automatic);
    auto *loginServer=new QComboBox;loginServer->setObjectName("fluxLoginServer");
    loginServer->setToolTip("Сервер для приложений после входа в Windows");
    loginServer->setMinimumContentsLength(18);loginServer->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    launchLayout->addWidget(loginServer);loginServer->hide();
    auto *loginNote=label("studioHelp","Для автоподключения включите запуск при входе в Windows. При обычном открытии режимы выключены.",behaviour);
    loginNote->setWordWrap(true);launchLayout->addWidget(loginNote);
    auto *quiet=new QCheckBox("Запускать в трее без открытия окна",settings);quiet->setObjectName("fluxQuiet");launchLayout->addWidget(quiet);
    auto *minimize=new QCheckBox("При сворачивании убирать окно в трей",settings);minimize->setObjectName("fluxMinimize");launchLayout->addWidget(minimize);
    auto *diagnose=new QPushButton("Проверить подключение и подготовить отчёт",settings);diagnose->setObjectName("fluxDiagnose");
    diagnose->setToolTip("Проверить DNS, локальный SOCKS5 и текущий сервер. Отчёт остаётся на компьютере.");settingsLayout->addWidget(diagnose);
    settingsLayout->setSpacing(7);
#endif
    // Retain the native menu owners for existing shortcuts and customisation.
    auto *legacy=new QWidget(settings);legacy->setLayout(toolbar);legacy->hide();
    auto *settingsCard=frame("studioSettingsCard",settings);auto *advanced=new QVBoxLayout(settingsCard);
    advanced->setContentsMargins(14,12,14,12);advanced->setSpacing(6);
    auto *appearance=new QHBoxLayout();
    appearance->addWidget(label("studioSection",QStringLiteral("Интерфейс"),settingsCard));
    appearance->addStretch();
    appearance->addWidget(label("studioCharacterLabel",QStringLiteral("Персонаж"),settingsCard));
    auto *pet=new QComboBox(settingsCard);pet->setObjectName("fluxPet");
    pet->addItems(Fluxy::petLabels());pet->hide();
    auto *petsButton=new QPushButton("Питомцы",settingsCard);petsButton->setObjectName("fluxPets");appearance->addWidget(petsButton);
    advanced->addLayout(appearance);
    auto *extras=new QPushButton("Приложения, сеть и оформление",settingsCard);extras->setObjectName("fluxOptions");advanced->addWidget(extras);
    auto *extraTools=new QPushButton("Диагностика, обновления и копии",settingsCard);extraTools->setObjectName("fluxTools");advanced->addWidget(extraTools);
#ifdef Q_OS_WIN
    auto *security=new QPushButton(settingsCard);security->setObjectName("fluxSecurity");security->hide();
    auto *links=new QHBoxLayout;
    for(auto key:QStringList{"routes","logs"}){
        auto *link=new QPushButton(key=="routes"?"Маршруты":"Журнал",settingsCard);
        links->addWidget(link);
        QObject::connect(link,&QPushButton::clicked,window,[window,key]{navigate(window,key);});
    }
    advanced->addLayout(links);
#endif
    auto *accent=new QCheckBox(QStringLiteral("Акцент Windows"),settingsCard);
    accent->setObjectName("studioAccentToggle");accent->setToolTip(QStringLiteral("Использовать системный цвет Windows"));advanced->addWidget(accent);
    auto *classic=new QCheckBox(QStringLiteral("Показать классическую строку меню"),settingsCard);
    QObject::connect(classic,&QCheckBox::toggled,window,[window](bool on){window->menuBar()->setVisible(on);});advanced->addWidget(classic);
    window->menuBar()->hide();settingsLayout->addWidget(settingsCard);
    auto *network=frame("studioNetworkInfo",settings);
    auto *details=new QVBoxLayout(network);details->setContentsMargins(14,12,14,12);details->setSpacing(6);
    details->addWidget(label("studioSection",QStringLiteral("Состояние сети"),network));
    if(dns)details->addWidget(dns);
    for(auto *metric:{speed,inbound}){
        metric->setWordWrap(true);metric->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        details->addWidget(metric);
    }
    settingsLayout->addWidget(network);settingsLayout->addStretch();
    #ifdef Q_OS_WIN
    auto showCategory=[=](QWidget *card,QString title){
        for(auto *c:QList<QWidget*>{settingsCard,behaviour,network,diagnose})c->setVisible(c==card);
        for(int i=0;i<quick->count();++i)quick->itemAt(i)->widget()->hide();
        lookup->hide();advancedMode->hide();more->hide();
        settingsHeading->itemAt(0)->widget()->setProperty("text",title);
        settingsPage->verticalScrollBar()->setValue(0);Fluxy::fade(settings);
    };
    auto *back=new QPushButton("‹  Назад");back->hide();settingsHeading->addWidget(back);
    auto group=[=](QWidget *card,QString title){
        showCategory(card,title);back->show();
    };
    tile("Основные","Запуск, автоподключение, поведение окна и трей",2,[=]{group(behaviour,"Основные");});
    auto section=[=](int n){extras->setProperty("section",n);extras->click();};
    tile("Подключение","Сервер, резерв, восстановление и триггеры",3,[=]{section(3);});
    tile("Приложения","App TUN, WinDivert, UDP и сочетание клавиш",1,[=]{section(4);});
    tile("Мониторинг и защита","Статистика, исключения, безопасность и DNS",3,[=]{navigate(window,"stats");});
    tile("Внешний вид","Цвет, тема, эффекты и анимации",2,[=]{section(0);});
    tile("Интерфейс","Персонаж, питомцы, акцент Windows",4,[=]{group(settingsCard,"Интерфейс");});
    tile("Обслуживание","Обновления, диагностика и резервные копии",0,[=]{extraTools->click();});
    tile("О программе","Версия и сведения о Fluxy",4,[=]{window->findChild<QAction*>("menu_about")->trigger();});
    tile("Наборы программ","Сохранённые списки приложений",1,[=]{section(2);},true);
    tile("Состояние сети","System DNS, скорость, входящие подключения",3,[=]{group(network,"Состояние сети");},true);
    auto actionTile=[&](QString title,QString hint,const char *id){
        if(auto *action=window->findChild<QAction*>(id))tile(title,hint,0,[action]{action->trigger();},true);
    };
    actionTile("Системные параметры","Язык, ядро, порты, прокси и подписки","menu_basic_settings");
    actionTile("Общий TUN","MTU, IPv6 и адаптер","menu_vpn_settings");
    actionTile("Горячие клавиши","Сочетания клавиш","menu_hotkey_settings");
    tile("Маршрутизация","Правила и профили маршрутов",3,[=]{navigate(window,"routes");},true);
    tile("Журнал","События, логи и соединения",0,[=]{navigate(window,"logs");},true);
    auto *noMatch=new QLabel("Ничего не найдено. Попробуйте другое слово или включите расширенный режим.");
    noMatch->setWordWrap(true);settingsLayout->insertWidget(3,noMatch);
    auto reset=[=]{
        for(auto *c:QList<QWidget*>{settingsCard,behaviour,network,diagnose,back,extras,extraTools})c->hide();
        lookup->show();advancedMode->show();more->setVisible(advancedMode->isChecked());
        classic->setVisible(advancedMode->isChecked());
        for(int i=0;i<links->count();++i)links->itemAt(i)->widget()->setVisible(advancedMode->isChecked());
        settingsHeading->itemAt(0)->widget()->setProperty("text","Настройки");
        int pos=0;QList<QPushButton*> tiles;
        while(quick->count()){auto *item=quick->takeAt(0);tiles<<qobject_cast<QPushButton*>(item->widget());delete item;}
        for(auto *b:tiles){
            bool visible=(!b->property("expert").toBool()||advancedMode->isChecked())&&
                (b->text()+" "+b->toolTip()).contains(lookup->text().trimmed(),Qt::CaseInsensitive);
            b->setVisible(visible);quick->addWidget(b,pos/2,pos%2);if(visible)++pos;
        }
        noMatch->setVisible(!pos);
    };
    QObject::connect(advancedMode,&QCheckBox::toggled,settings,reset);
    QObject::connect(lookup,&QLineEdit::textChanged,settings,reset);
    QObject::connect(back,&QPushButton::clicked,settings,reset);
    QObject::connect(stack,&QStackedWidget::currentChanged,settings,[=]{if(stack->currentWidget()==settingsPage)reset();});
    reset();
    #else
    settingsLayout->addWidget(actionButton(settings,"Основные","menu_basic_settings"));
    #endif
    stack->addWidget(settingsPage);

    if(auto *table=central->findChild<QTableView*>("proxyListTable")){table->setAlternatingRowColors(true);table->setShowGrid(false);table->verticalHeader()->setDefaultSectionSize(34);}
    if(auto *connections=central->findChild<QTableView*>("connections")){connections->setAlternatingRowColors(true);connections->setShowGrid(false);connections->verticalHeader()->setDefaultSectionSize(30);}
    window->setMinimumSize(680,500);
    QSize defaultSize(1160,720);
    if(auto *screen=QGuiApplication::primaryScreen())defaultSize=defaultSize.boundedTo(screen->availableGeometry().size());
    window->resize(defaultSize);
    setProfileState(window,false);navigate(window,"home");
    StudioWindow::install(window,sidebar);
    return true;
}
}

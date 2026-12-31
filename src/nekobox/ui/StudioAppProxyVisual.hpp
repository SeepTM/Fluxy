#pragma once
#include <nekobox/ui/StudioDesign.hpp>
#include <QFileInfo>
#include <QComboBox>
#include <QDir>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>

namespace StudioDesign {
class AppRuleDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &opt,const QModelIndex& idx) const override {
        return QSize(qMax(260,opt.rect.width()),idx.data(Qt::UserRole+2).isValid()?idx.data(Qt::UserRole+2).toInt():52);
    }
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        QStyleOptionViewItem opt(option); initStyleOption(&opt,index);
        const auto path=index.data(Qt::UserRole).toString();
        const bool folder=index.data(Qt::UserRole+1).toBool();
        const bool dark=opt.palette.color(QPalette::Base).lightness()<128;
        const bool chosen=opt.state.testFlag(QStyle::State_Selected);
        const bool hovered=opt.state.testFlag(QStyle::State_MouseOver);
        const bool focused=opt.state.testFlag(QStyle::State_HasFocus);
        p->save();p->setClipRect(opt.rect);p->setOpacity(qMin(1.,opt.rect.height()/52.)); p->setRenderHint(QPainter::Antialiasing,true);
        const QRect r=opt.rect.adjusted(3,2,-3,-2);
        const QColor surface=dark?(chosen?opt.palette.color(QPalette::Highlight):hovered?QColor("#262c31"):QColor("#1b2024"))
                                  :(chosen?QColor("#c8ede9"):hovered?QColor("#ebf3f5"):QColor("#f4f7f9"));
        const QColor stroke=dark?(chosen||focused?qApp->palette().color(QPalette::Link):QColor("#30363c"))
                                :(chosen||focused?QColor("#3a8b83"):QColor("#d0dbe1"));
        p->setPen(QPen(stroke,1)); p->setBrush(surface); p->drawRoundedRect(r,7,7);

        const QRect icon(r.left()+9,r.center().y()-16,32,32);
        p->setPen(Qt::NoPen); p->setBrush(dark?(folder?QColor("#354a5e"):QColor("#27343a")):(folder?QColor("#d4e4f0"):QColor("#c5eee7")));
        p->drawRoundedRect(icon,7,7);
        QFont badgeFont=opt.font; badgeFont.setBold(true); badgeFont.setPointSizeF(qMax(8.0,badgeFont.pointSizeF()-1.0));
        p->setFont(badgeFont); p->setPen(dark?QColor("#b8e4e6"):QColor("#2b6870"));
        if(!opt.icon.isNull())opt.icon.paint(p,icon.adjusted(3,3,-3,-3));
        else p->drawText(icon,Qt::AlignCenter,folder?"DIR":"EXE");

        const int rightPadding=76;
        const QRect title(r.left()+52,r.top()+4,qMax(10,r.width()-52-rightPadding),23);
        QFont titleFont=opt.font; titleFont.setBold(true); p->setFont(titleFont);
        p->setPen(dark?QColor("#e4eef4"):QColor("#1d3440"));
        auto name=QFileInfo(path).fileName();
        if(name.isEmpty()) name=index.data(Qt::DisplayRole).toString();
        p->drawText(title,Qt::AlignVCenter|Qt::AlignLeft,p->fontMetrics().elidedText(name,Qt::ElideRight,title.width()));
        QFont subFont=opt.font; subFont.setPointSizeF(qMax(8.0,subFont.pointSizeF()-1.0)); p->setFont(subFont);
        p->setPen(dark?QColor("#9aafbe"):QColor("#58717f"));
        const QRect subtitle(title.left(),r.top()+25,title.width(),19);
        p->drawText(subtitle,Qt::AlignVCenter|Qt::AlignLeft,p->fontMetrics().elidedText(QDir::toNativeSeparators(path),Qt::ElideMiddle,subtitle.width()));
        const bool on=!index.data(Qt::UserRole+4).toBool();
        QRect track(r.right()-54,r.center().y()-11,42,22);
        p->setPen(Qt::NoPen);p->setBrush(on?(dark?QColor("#70ddbd"):QColor("#188877")):QColor("#697785"));
        p->drawRoundedRect(track,11,11);
        p->setBrush(on&&dark?QColor("#102c25"):QColor("#ffffff"));
        p->drawEllipse(QPoint(track.left()+(on?31:11),track.center().y()+1),8,8);
        p->restore();
    }
};
struct AppProxyPresentation {
    QComboBox *engine=nullptr;
    QLabel *sessionEngine=nullptr;
    QListWidget *list=nullptr;
    QPushButton *add=nullptr,*addFolder=nullptr,*remove=nullptr,*start=nullptr,*restart=nullptr,*stop=nullptr;
    QLabel *status=nullptr,*selectionStatus=nullptr;
};
inline AppProxyPresentation buildAppProxyPanel(QWidget *widget) {
    AppProxyPresentation v;
    auto *layout=new QVBoxLayout(widget);
    widget->setObjectName("studioAppsPanel");
    auto *library=new QPushButton("Библиотека и серверы приложений",widget);
    auto *tools=frame("fluxOptionCard",widget);layout->addWidget(tools);
    auto *toolLayout=new QVBoxLayout(tools);toolLayout->setContentsMargins(12,11,12,11);toolLayout->setSpacing(9);
    auto *quick=new QHBoxLayout;toolLayout->addLayout(quick);
    library->setObjectName("fluxLibrary");library->hide();
    auto *browser=new QPushButton("Добавить браузер",widget);browser->setObjectName("fluxBrowser");browser->hide();
    layout->setContentsMargins(0,0,0,0); layout->setSpacing(10);
    auto *edit=new QHBoxLayout(); edit->setSpacing(7);
    v.add=new QPushButton(QStringLiteral("+ Приложение"),widget);
    v.add->setAccessibleName(QStringLiteral("Добавить приложение"));
    v.add->setToolTip(QStringLiteral("Добавить приложение EXE"));
    v.addFolder=new QPushButton(QStringLiteral("+ Папка"),widget);
    v.addFolder->setAccessibleName(QStringLiteral("Добавить папку"));
    v.addFolder->setToolTip(QStringLiteral("Добавить папку со всеми вложенными EXE"));
    v.remove=new QPushButton(QStringLiteral("Удалить"),widget);
    auto *process=new QPushButton(QStringLiteral("+ Процесс"),widget);
    process->setObjectName("studioAddProcess");
    process->setToolTip(QStringLiteral("Выбрать работающее приложение по имени или PID"));
    delete edit;
    auto *find=new QLineEdit;find->setClearButtonEnabled(true);find->setPlaceholderText("Поиск по списку");quick->addWidget(find,1);
    auto *pick=new QPushButton("+  Добавить приложение");pick->setObjectName("fluxPick");quick->addWidget(pick);
    auto *menu=new QMenu(pick);pick->setMenu(menu);
    auto entry=[menu](QString title,QPushButton *b){
        b->hide();auto *a=menu->addAction(title,b,&QPushButton::click);
        QObject::connect(menu,&QMenu::aboutToShow,b,[a,b]{a->setEnabled(b->isEnabled());});
    };
    entry("Установленные приложения",library);entry("Запущенные процессы",process);
    menu->addSeparator();entry("Выбрать EXE",v.add);entry("Добавить папку",v.addFolder);
    pick->setToolTip("Выбрать установленную или запущенную программу, EXE или папку");
    v.remove->hide();quick->addWidget(v.remove);
    v.list=new QListWidget(widget);
    v.list->setObjectName("appProxyList");
    v.list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    v.list->setItemDelegate(new AppRuleDelegate(v.list));
    v.list->setMouseTracking(true);
    v.list->setMinimumHeight(90);
    v.list->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    auto *empty=label("studioHelp",QStringLiteral("Добавьте EXE или папку с приложениями"),v.list->viewport());
    empty->setWordWrap(true);
    empty->setAlignment(Qt::AlignCenter);
    empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *emptyLayout=new QVBoxLayout(v.list->viewport());emptyLayout->setSpacing(1);emptyLayout->setContentsMargins(2,2,2,2);
    auto *art=new QLabel;art->setObjectName("fluxEmptyArt");art->setAlignment(Qt::AlignCenter);art->setPixmap(Fluxy::logo(44));art->setAttribute(Qt::WA_TransparentForMouseEvents);
    emptyLayout->addStretch();emptyLayout->addWidget(art);emptyLayout->addWidget(empty);emptyLayout->addStretch();
    auto syncArt=[list=v.list,art]{art->setVisible(list->count()==0&&Fluxy::petOn());};
    QObject::connect(v.list->model(),&QAbstractItemModel::rowsInserted,art,syncArt);
    QObject::connect(v.list->model(),&QAbstractItemModel::rowsRemoved,art,syncArt);syncArt();
    auto syncEmpty=[list=v.list,empty]{empty->setVisible(list->count()==0);};
    QObject::connect(v.list->model(),&QAbstractItemModel::rowsInserted,empty,syncEmpty);
    QObject::connect(v.list->model(),&QAbstractItemModel::rowsRemoved,empty,syncEmpty);
    QObject::connect(v.list->model(),&QAbstractItemModel::modelReset,empty,syncEmpty);
    v.list->setAccessibleName(QStringLiteral("Приложения и папки для проксирования"));
    auto filter=[find,list=v.list]{
        for(int i=0;i<list->count();++i){
            auto *item=list->item(i);
            item->setHidden(!item->text().contains(find->text().trimmed(),Qt::CaseInsensitive));
        }
    };
    QObject::connect(find,&QLineEdit::textChanged,v.list,filter);
    QObject::connect(v.list->model(),&QAbstractItemModel::rowsInserted,v.list,filter);
    layout->addWidget(v.list,1);
    v.selectionStatus=label("appProxySummary",QString(),widget);
    v.selectionStatus->setWordWrap(true);
    layout->addWidget(v.selectionStatus);

    auto *actionFrame=frame("appProxyActions",widget);
    auto *actionLayout=new QVBoxLayout(actionFrame);
    actionLayout->setContentsMargins(12,10,12,10); actionLayout->setSpacing(9);
    v.status=label("appProxyState",QStringLiteral("Не подключено"),actionFrame);
    v.status->setWordWrap(true); v.status->setProperty("studioState","idle");
    actionLayout->addWidget(v.status);
    auto *buttons=new QHBoxLayout(); buttons->setSpacing(7);

    v.start=new QPushButton(QStringLiteral("Подключить"),actionFrame);
    v.start->setObjectName("appProxyPrimary");
    v.restart=new QPushButton(QStringLiteral("Перезапустить"),actionFrame);
    v.restart->setToolTip(QStringLiteral("Применить изменённый список без перезапуска профиля Fluxy"));
    v.stop=new QPushButton(QStringLiteral("Отключить"),actionFrame);
    v.stop->setObjectName("appProxyStop");
    v.restart->hide();v.stop->hide();
    buttons->addWidget(v.start); buttons->addWidget(v.restart); buttons->addWidget(v.stop);
    buttons->addStretch();
    auto *mode=new QHBoxLayout;
    auto *label=new QLabel(QStringLiteral("Режим перехвата"),actionFrame);
    v.engine=new QComboBox(actionFrame);
    v.engine->setObjectName("fluxAppEngine");
    v.engine->setAccessibleName(label->text());
    label->setBuddy(v.engine);
    v.engine->addItem("App-Only TUN","tun");
    v.engine->addItem("WinDivert","windivert");
    v.engine->setToolTip(QStringLiteral("App-Only TUN требует прав администратора. WinDivert работает без виртуального адаптера."));
    v.sessionEngine=new QLabel(actionFrame);
    v.sessionEngine->setWordWrap(true);
    v.sessionEngine->setObjectName("fluxHint");
    mode->addWidget(label);
    mode->addWidget(v.engine);
    mode->addWidget(v.sessionEngine,1);
    auto *networkOptions=new QPushButton(QStringLiteral("Сеть и UDP"),actionFrame);
    networkOptions->setObjectName("fluxNetworkOptions");
    networkOptions->setToolTip(QStringLiteral("Настроить App-Only TUN, голос и видео"));
    mode->addWidget(networkOptions);
    auto *details=new QPushButton("Параметры");details->setCheckable(true);buttons->addWidget(details);
    details->setToolTip("Режим перехвата и параметры UDP");
    auto *extra=new QWidget;extra->setLayout(mode);extra->hide();
    QObject::connect(details,&QPushButton::toggled,extra,&QWidget::setVisible);
    actionLayout->addWidget(extra);
    actionLayout->addLayout(buttons);
    layout->addWidget(actionFrame);
    return v;
}
inline void setAppProxyVisualState(QLabel *status,const QString &state) {
    if(status->property("studioState").toString()!=state){
        status->setProperty("studioState",state);
        status->style()->unpolish(status);
        status->style()->polish(status);
    }
}
}

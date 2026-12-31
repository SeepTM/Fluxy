#pragma once
#include <QDialog>
#include <QComboBox>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QDialogButtonBox>
#include <QKeySequenceEdit>
#include <QAbstractSpinBox>
#include <QPlainTextEdit>
namespace StudioDesign {
class ServerCard final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &idx)const override {
        auto field=[idx](int col){return idx.siblingAtColumn(col).data().toString().simplified();};
        const auto title=field(2), address=field(1), latency=field(3).section(' ',0,1);
        const bool dark=o.palette.base().color().lightness()<128;
        const bool chosen=o.state.testFlag(QStyle::State_Selected);
        const auto accent=dark?QColor("#73e2c4"):QColor("#197965");
        auto r=o.rect.adjusted(3,4,-4,-4);
        p->save();p->setClipRect(r);p->setRenderHint(QPainter::Antialiasing);
        p->setPen(chosen?accent:dark?QColor("#323d45"):QColor("#dce4ec"));
        p->setBrush(dark?(chosen?QColor("#1c3836"):o.state.testFlag(QStyle::State_MouseOver)?QColor("#262f37"):QColor("#1b222a"))
                         :(chosen?QColor("#def5ef"):QColor("#f5f8fa")));
        p->drawRoundedRect(r,12,12);
        const auto x=r.left()+16;
        auto font=o.font;font.setBold(true);p->setFont(font);
        auto width=qMax(1,r.width()-139);
        auto text=[&](QRect box,QString value,QColor color,int alignment){
            p->setPen(color);p->drawText(box,alignment|Qt::AlignVCenter,p->fontMetrics().elidedText(value,Qt::ElideRight,box.width()));
        };
        text({x,r.top()+7,width,24},title.isEmpty()?address:title,dark?QColor("#eef6fd"):QColor("#152937"),Qt::AlignLeft);
        p->setFont(o.font);
        const auto muted=dark?QColor("#a3b3c4"):QColor("#526477");
        text({x,r.top()+32,width,21},field(0)+"   ·   "+address,muted,Qt::AlignLeft);
        text({r.right()-112,r.top(),96,r.height()},latency.isEmpty()?"—":latency,latency.isEmpty()?muted:accent,Qt::AlignRight);
        p->restore();
    }
};
inline void serverCards(QTableView *table){
    auto *header=table->horizontalHeader();
    if(header->count()<4)return;
    QSignalBlocker guard(header);
    if(!dynamic_cast<ServerCard*>(table->itemDelegateForColumn(2)))
        table->setItemDelegateForColumn(2,new ServerCard(table));
    table->setMouseTracking(true);
    table->verticalHeader()->hide();header->hide();
    table->verticalHeader()->setDefaultSectionSize(70);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    for(int i=0;i<header->count();++i)table->setColumnHidden(i,i!=2);
    header->setSectionResizeMode(2,QHeaderView::Stretch);
}
// Own the current detail page for exactly one visit. A dirty legacy
// editor must pass its normal validation before it can leave the stack.
inline bool leaveDetail(QStackedWidget *stack){
    auto *old=stack->currentWidget();
    if(!old||old->objectName()!="fluxDetail")return true;
    if(auto *editor=old->findChild<QDialog*>("fluxEditor");editor&&editor->property("dirty").toBool()){
        editor->setResult(QDialog::Rejected);
        if(auto *ok=editor->findChild<QDialogButtonBox*>("buttonBox");ok&&ok->button(QDialogButtonBox::Ok))
            ok->button(QDialogButtonBox::Ok)->click();
        else editor->accept();
        if(editor->result()!=QDialog::Accepted)return false;
    }
    stack->removeWidget(old);old->deleteLater();return true;
}
inline QWidget *detail(QMainWindow *window,QString title,bool activity=false,bool scroll=true){
    auto *stack=window->findChild<QStackedWidget*>("studioPages");
    if(!stack||!leaveDetail(stack))return nullptr;
    auto *page=new QWidget;page->setObjectName("fluxDetail");
    auto *layout=new QVBoxLayout(page);layout->setContentsMargins(0,0,0,0);layout->setSpacing(14);
    auto *row=new QHBoxLayout;layout->addLayout(row);
    if(!activity){
        auto *back=new QPushButton("‹  Назад");row->addWidget(back);
        QObject::connect(back,&QPushButton::clicked,page,[window]{navigate(window,"settings");});
    }
    auto *name=new QLabel(title);name->setObjectName("studioPageTitle");row->addWidget(name,1);
    auto *body=new QWidget;
    if(scroll){
        auto *area=new QScrollArea;area->setFrameShape(QFrame::NoFrame);area->setWidgetResizable(true);
        area->setWidget(body);body->setAutoFillBackground(false);layout->addWidget(area,1);
    }else layout->addWidget(body,1);
    stack->addWidget(page);stack->setCurrentWidget(page);
    auto key=activity?"stats":"settings";window->setProperty("fluxPage",key);
    for(auto *b:window->findChildren<QPushButton*>("studioNav")){
        b->setProperty("studioNavActive",b->property("studioPage").toString()==key);
        b->style()->unpolish(b);b->style()->polish(b);
    }
    Fluxy::fade(stack);
    return body;
}
inline void embedEditor(QMainWindow *w,QDialog *editor,QString name,bool editable=true){
    auto *body=detail(w,name);
    if(!body){editor->deleteLater();return;}
    auto *v=new QVBoxLayout(body);v->setContentsMargins(0,0,0,0);
    editor->setParent(body,Qt::Widget);editor->setObjectName("fluxEditor");
    editor->setMinimumSize(0,0);editor->setMaximumSize(QWIDGETSIZE_MAX,QWIDGETSIZE_MAX);
    v->addWidget(editor);editor->show();
    for(auto *box:editor->findChildren<QDialogButtonBox*>()){
        for(auto role:{QDialogButtonBox::Ok,QDialogButtonBox::Cancel,QDialogButtonBox::Close})
            if(auto *b=box->button(role))b->hide();
    }
    if(!editable)return;
    auto dirty=[editor]{editor->setProperty("dirty",true);};
    for(auto *c:editor->findChildren<QAbstractButton*>())if(c->isCheckable())QObject::connect(c,&QAbstractButton::toggled,editor,dirty);
    for(auto *c:editor->findChildren<QLineEdit*>())QObject::connect(c,&QLineEdit::textChanged,editor,dirty);
    for(auto *c:editor->findChildren<QComboBox*>())QObject::connect(c,&QComboBox::currentIndexChanged,editor,dirty);
    for(auto *c:editor->findChildren<QPlainTextEdit*>())QObject::connect(c,&QPlainTextEdit::textChanged,editor,dirty);
    for(auto *c:editor->findChildren<QTextEdit*>())QObject::connect(c,&QTextEdit::textChanged,editor,dirty);
    for(auto *c:editor->findChildren<QKeySequenceEdit*>())QObject::connect(c,&QKeySequenceEdit::keySequenceChanged,editor,dirty);
    auto *note=new QLabel("Изменения сохраняются при выходе из раздела");note->setObjectName("studioHelp");v->insertWidget(0,note);
}
}

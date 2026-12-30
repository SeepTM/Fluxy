#pragma once
#include <QAbstractButton>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollArea>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace Fluxy {
inline QWidget *settingsNavigation(QTabWidget *tabs, QLabel *heading, int initial = 0) {
    auto *side = new QWidget;
    auto *layout = new QVBoxLayout(side);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(10);
    auto *search = new QLineEdit;
    search->setPlaceholderText("Поиск настроек");
    search->setClearButtonEnabled(true);
    auto *nav = new QListWidget;
    nav->setObjectName("fluxSettingsNav");
    nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *empty = new QLabel("Ничего не найдено");
    empty->setObjectName("fluxHint");
    empty->hide();
    layout->addWidget(search);
    layout->addWidget(empty);
    layout->addWidget(nav,1);
    tabs->tabBar()->hide();
    tabs->setDocumentMode(true);
    heading->setObjectName("studioSection");
    for (int i=0; i<tabs->count(); ++i) nav->addItem(tabs->tabText(i));
    side->setFixedWidth(qMax(196,nav->sizeHintForColumn(0)+26));
    QObject::connect(nav,&QListWidget::currentRowChanged,tabs,[tabs,heading](int i){
        if (i<0) return;
        tabs->setCurrentIndex(i);
        heading->setText(tabs->tabText(i));
    });
    QObject::connect(tabs,&QTabWidget::currentChanged,nav,[nav,search](int i){
        if (i<0) return;
        if (nav->item(i)->isHidden()) search->clear();
        nav->setCurrentRow(i);
    });
    QObject::connect(search,&QLineEdit::textChanged,tabs,[tabs,nav,empty](QString query){
        query=query.trimmed();
        int first=-1;
        for (int i=0; i<tabs->count(); ++i) {
            QStringList terms{tabs->tabText(i)};
            auto *page=tabs->widget(i);
            for (auto *label:page->findChildren<QLabel*>()) terms << label->text();
            for (auto *button:page->findChildren<QAbstractButton*>()) terms << button->text();
            for (auto *group:page->findChildren<QGroupBox*>()) terms << group->title();
            const bool match=terms.join(' ').contains(query,Qt::CaseInsensitive);
            nav->item(i)->setHidden(!match);
            if (match && first<0) first=i;
        }
        empty->setVisible(first<0);
        if (first>=0 && (!nav->currentItem() || nav->currentItem()->isHidden()))
            nav->setCurrentRow(first);
    });
    nav->setCurrentRow(qBound(0,initial,tabs->count()-1));
    return side;
}
}

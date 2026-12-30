#include <nekobox/ui/SettingsNavigation.hpp>
#include <QApplication>
#include <QCheckBox>

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    QWidget root;
    auto *layout=new QVBoxLayout(&root);
    auto *tabs=new QTabWidget;
    auto *title=new QLabel;
    tabs->addTab(new QCheckBox("Тёмная тема"),"Оформление");
    tabs->addTab(new QLabel("Discord и голос"),"Сеть");
    auto *side=Fluxy::settingsNavigation(tabs,title,1);
    layout->addWidget(side);
    layout->addWidget(title);
    layout->addWidget(tabs);
    auto *query=side->findChild<QLineEdit*>();
    auto *nav=side->findChild<QListWidget*>();
    if (!query || !nav || title->text()!="Сеть") return 1;
    query->setText("оформ");
    if (tabs->currentIndex()!=0 || !nav->item(1)->isHidden()) return 2;
    tabs->setCurrentIndex(1);
    if (!query->text().isEmpty() || nav->currentRow()!=1) return 3;
    query->setText("xyz");
    if (!nav->item(0)->isHidden() || !nav->item(1)->isHidden()) return 4;
    query->clear();
    if (nav->item(0)->isHidden() || nav->item(1)->isHidden()) return 5;
}

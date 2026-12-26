#include <QStyle>
#include <nekobox/ui/FluxyLight.hpp>
#include <QStyleFactory>
#include <nekobox/ui/StudioDesign.hpp>
#include <nekobox/ui/StudioAccent.hpp>
#include <nekobox/sys/Settings.h>
#include <QApplication>
#include <QFile>
#include <QPalette>

#include <nekobox/ui/setting/ThemeManager.hpp>
#include <nekobox/dataStore/Utils.hpp>

ThemeManager *themeManager = new ThemeManager;

QMap<QString, QString> & ThemeManager::getThemes(){
    static QMap<QString, QString> map;
    static bool initialized = false;
    if (!initialized){
        initialized = true;
    //    ReadFileText(":nekobox/qss/styles.list");
    }
    return map;
}


std::tuple<QString, bool> ThemeManager::getPath(const QString & theme){
    auto lowerTheme = theme.toLower();
    if (lowerTheme == "system"){ return std::make_tuple(qApp->style()->name(), false); } 
    else if ((lowerTheme == "studio" || lowerTheme == "showybox" || lowerTheme == "fluxy")){ return std::make_tuple(":nekobox/qss/Studio.qss", true); }
    else if (lowerTheme == "dark"){ return std::make_tuple(":nekobox/qss/MaterialDark.qss", true); } 
    else if (lowerTheme == "amoled"){ return std::make_tuple(":nekobox/qss/AMOLED.qss", true); } 
    else if (lowerTheme == "aqua") { return std::make_tuple(":nekobox/qss/Aqua.qss", true); } 
    else if (lowerTheme == "kawaii") { return std::make_tuple(":nekobox/qss/Kawaii.qss", true); } 
    else if (lowerTheme == "flatgray") { return std::make_tuple(":nekobox/qss/flatgray.css", true); } 
    else if (lowerTheme == "lightblue") { return std::make_tuple(":nekobox/qss/lightblue.css", true); } 
    else if (lowerTheme == "blacksoft") { return std::make_tuple(":nekobox/qss/blacksoft.css", true); } 
    else { return std::make_tuple(theme, false); }
}

int ThemeManager::getMode(const QString & theme){
    auto lowerTheme = theme.toLower();
    if (lowerTheme == "system"){ return 0; } 
    else if ((lowerTheme == "studio" || lowerTheme == "showybox" || lowerTheme == "fluxy")){ return 1; }
    else if (lowerTheme == "dark"){ return 1; } 
    else if (lowerTheme == "amoled"){ return 1; } 
    else if (lowerTheme == "aqua") { return 1; } 
    else if (lowerTheme == "kawaii") { return 2; } 
    else if (lowerTheme == "flatgray") { return 2; } 
    else if (lowerTheme == "lightblue") { return 2; } 
    else if (lowerTheme == "blacksoft") { return 1; } 
    else if (lowerTheme == "windowsvista") { return 2; } 
    else { return 0; }
}

void ThemeManager::ApplyTheme(const QString &theme, bool force) {
    if (!force){
        if (theme == current_theme){
            return;
        }
    }

    static const QPalette originalPalette=qApp->palette();
    const auto studio=[](const QString &name){return name.compare("Fluxy",Qt::CaseInsensitive)==0 || name.compare("Studio",Qt::CaseInsensitive)==0 || name.compare("ShowyBox",Qt::CaseInsensitive)==0;};
    const bool isStudio=studio(theme);
    auto accent=Configs::windowSettings && Configs::windowSettings->settings().value("showybox/windowsAccent",false).toBool()
        ? StudioAccent::systemAccent() : StudioAccent::defaultAccent();
    const bool light=isStudio&&Configs::windowSettings&&Configs::windowSettings->settings().value("flux/light",false).toBool();
    if(isStudio&&Configs::windowSettings&&!Configs::windowSettings->settings().value("showybox/windowsAccent",false).toBool()){
        QColor custom(Configs::windowSettings->settings().value("flux/accent").toString());if(custom.isValid())accent=custom;
    }
    for(auto *w:QApplication::topLevelWidgets())Fluxy::clearTransitions(w);
    qApp->setProperty("fluxAccent",isStudio?QVariant(accent):QVariant());
    if(studio(current_theme) && !isStudio) qApp->setPalette(originalPalette);
    if(isStudio){
        if(qApp->style()->name().compare("Fusion",Qt::CaseInsensitive)!=0) qApp->setStyle(QStyleFactory::create("Fusion"));
        qApp->setPalette(light?Fluxy::lightPalette(accent):StudioAccent::recolorPalette(StudioDesign::palette(),accent));
    }
    QString themePath;
    bool isFile;
    std::tie(themePath, isFile) = getPath(theme);

    if (!isFile) {
        qApp->setStyleSheet("");
        qApp->setStyle(themePath);
    } else {
        QFile f(themePath);
        if (f.open(QFile::ReadOnly | QFile::Text)){
            QTextStream ts(&f);
            QString qss = ts.readAll();
            f.close();

            // The feiyangqingyun themes (flatgray/lightblue/blacksoft) embed
            // widget images via ":/qss/...", but in this project those resources
            // are bundled under the "nekobox" resource prefix
            // (see res/qss/feiyangqingyun/qss.qrc). Rewrite the paths the same
            // way upstream nekoray does, so checkboxes, radio buttons, spinbox
            // arrows, tree branches and calendar buttons render correctly.
            auto lowerTheme = theme.toLower();
            if (lowerTheme == "flatgray" || lowerTheme == "lightblue" || lowerTheme == "blacksoft") {
                qss.replace(":/qss/", ":/nekobox/qss/");
            }

            if(isStudio) qss=StudioAccent::recolorStyleSheet(qss,accent);
            if(light)qss=Fluxy::lightSheet(qss,accent);
            qApp->setStyleSheet(qss);
        }
    }

    // Always overlay nekoray's base stylesheet on top of the active theme,
    // mirroring upstream nekoray (res/neko.css). This keeps QMessageBox text
    // selectable regardless of the selected theme.
    static const QString nekoCss = QStringLiteral(
        "\nQMessageBox {\n"
        "    messagebox-text-interaction-flags: 5;\n"
        "}\n");
    qApp->setStyleSheet(qApp->styleSheet() + nekoCss);

    current_theme = theme;

    emit themeChanged(theme);
}

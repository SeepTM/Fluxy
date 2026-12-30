#pragma once
#include "StudioAccent.hpp"
#include <QPalette>
#include <QRegularExpression>
namespace Fluxy {
inline QPalette lightPalette(QColor accent){
 QPalette p;
 for(auto role:{QPalette::Window,QPalette::Button,QPalette::AlternateBase})p.setColor(role,QColor("#edf2f5"));
 p.setColor(QPalette::Base,Qt::white);
 for(auto role:{QPalette::Text,QPalette::WindowText,QPalette::ButtonText})p.setColor(role,QColor("#162832"));
 p.setColor(QPalette::Highlight,accent.lighter(125));p.setColor(QPalette::HighlightedText,QColor("#13222a"));
 p.setColor(QPalette::Link,accent.darker(165));return p;
}
inline QString lightSheet(QString css,QColor accent){
 static QRegularExpression token("#[a-fA-F0-9]{6}\\b");
 auto matches=token.globalMatch(css);QString out;qsizetype offset=0;
 while(matches.hasNext()){
   auto m=matches.next();out+=css.mid(offset,m.capturedStart()-offset);offset=m.capturedEnd();
   QColor color(m.captured());
   if(color.saturation()<100){
      int l=color.lightness();out+=l<26?"#f1f5f7":l<38?"#ffffff":l<55?"#e6edf1":l<100?"#c6d3db":l<170?"#506372":"#192d37";
   }else out+=m.captured();
 }
 out+=css.mid(offset);
 out+=QStringLiteral(R"(
 QWidget {color:#192d37;}
 QFrame#studioSidebar,QFrame#studioConnectionCard,QFrame#studioSettingsCard,QFrame#studioNetworkInfo,QFrame#studioModeBar,QListWidget,QTableView,QTreeView,QLineEdit,QComboBox {background:#ffffff;color:#182b34;}
  QPushButton#studioNav[studioNavActive="true"],QPushButton#studioNav:hover,QPushButton#studioNav:pressed {background:%3;color:#182b34;}
  QPushButton#studioNav:focus {border-color:%4;}
 QFrame#studioModeBar QPushButton:checked,QPushButton#studioConnect,QPushButton#appProxyPrimary,QPushButton#studioServerConnect {background:%1;color:%2;}
  QCheckBox:checked,QLabel#studioMark,QLabel#studioTrafficDown,QLabel#studioStatus {color:%4;}
  QPushButton#studioLink,QFrame#studioConnectionCard QPushButton#studioLink {color:%4;}
  QPushButton#studioLink:hover {background:%3;}
 QHeaderView::section,QMenu,QTabWidget::pane {background:#edf3f7;color:#152631;}
 QLabel#studioBrand,QLabel#studioSection,QLabel#studioPageTitle,QLabel#studioWorkspaceTitle {color:#182d37;}
 QFrame#fluxOptionCard,QListWidget#fluxSettingsNav,QDialog QGroupBox,QFrame#studioServerFilters,QFrame#studioLogViews {background:white;border-color:#d5dfe5;}
 QListWidget#fluxSettingsNav::item:selected {background:%3;color:#182b34;}
 QListWidget#fluxSettingsNav::item:hover:!selected {background:#edf3f6;color:#182b34;}
 QTabWidget#fluxSettingsTabs::pane,QDialog#DialogBasicSettings QTabWidget#tabWidget::pane,QScrollArea#fluxSettingsPage,QScrollArea#fluxSettingsPage > QWidget > QWidget {background:#f4f7f9;border:none;}
 QLabel#fluxHint {color:#516876;}
 QPushButton#fluxApply {background:%1;color:%2;}
  )").arg(accent.name(),StudioAccent::accessibleForeground(accent).name(),
          StudioAccent::composite(accent,Qt::white,0.20).name(),
          StudioAccent::ensureContrast(accent,QColor("#edf2f5"),4.5).name());
 return out;
}
}

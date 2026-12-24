#pragma once
// Visual-only ShowyBox/Studio accent roles. No registry writes, process changes,
// hooks, or network dependencies. Always recolor the *original* QSS/palette.
#include <QColor>
#include <QHash>
#include <QPalette>
#include <QRegularExpression>
#include <QString>
#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace StudioAccent {
inline QColor defaultAccent() { return QColor("#65e5bd"); }
// Windows DWM colorization RGB (opaque UI paint); mint fallback on other OS/errors.
QColor systemAccent();

inline QColor opaque(QColor c) {
    if (!c.isValid()) c = defaultAccent();
    c = c.toRgb(); c.setAlpha(255); return c;
}
inline QColor composite(QColor foreground, QColor background, qreal weight) {
    const auto f=opaque(foreground), b=opaque(background);
    weight = qBound(qreal(0),weight,qreal(1));
    return QColor(qRound(f.red()*weight+b.red()*(1-weight)),
                  qRound(f.green()*weight+b.green()*(1-weight)),
                  qRound(f.blue()*weight+b.blue()*(1-weight)));
}
inline qreal luminance(const QColor& color) {
    const auto c=opaque(color);
    const auto linear=[](qreal v) { return v<=0.04045 ? v/12.92 : std::pow((v+0.055)/1.055,2.4); };
    return 0.2126*linear(c.redF())+0.7152*linear(c.greenF())+0.0722*linear(c.blueF());
}
inline qreal contrastRatio(const QColor& a,const QColor& b) {
    const qreal x=luminance(a), y=luminance(b);
    return (qMax(x,y)+0.05)/(qMin(x,y)+0.05);
}
inline QColor accessibleForeground(const QColor& bg) {
    // At least WCAG AA for ordinary text with one of true black/white.
    const QColor black(Qt::black), white(Qt::white);
    return contrastRatio(black,bg)>=contrastRatio(white,bg)?black:white;
}
inline QColor ensureContrast(QColor color, QColor against, qreal ratio=4.5) {
    color=opaque(color); against=opaque(against);
    if(contrastRatio(color,against)>=ratio) return color;
    const auto endpoint=accessibleForeground(against);
    if(contrastRatio(endpoint,against)<ratio) return endpoint;
    // Keep as much of the original hue/saturation as possible, and guarantee the
    // requested ratio using the *rounded* 8-bit RGB shown on-screen.
    qreal low=0, high=1;
    for(int i=0;i<16;++i){
        const auto middle=(low+high)*0.5;
        if(contrastRatio(composite(endpoint,color,middle),against)>=ratio) high=middle;
        else low=middle;
    }
    const auto result=composite(endpoint,color,high);
    return contrastRatio(result,against)>=ratio?result:endpoint;
}
struct Roles {
    QColor raw, fill, hover, pressed, onFill, text, border, selection, selectedText, tint;
    explicit Roles(QColor accent) {
        raw=opaque(accent);
        const QColor panel("#181c20");
        // Preserve the actual Windows accent unless it would vanish against the dark UI.
        fill=ensureContrast(raw,panel,3.0);
        const QColor dark("#10291f"), white(Qt::white);
        onFill=contrastRatio(dark,fill)>=4.5?dark:
               contrastRatio(white,fill)>=4.5?white:accessibleForeground(fill);
        // All button states have the SAME accessible text, even when the OS color is dark.
        hover=ensureContrast(composite(QColor(Qt::white),fill,0.18),onFill,4.5);
        pressed=ensureContrast(composite(panel,fill,0.17),onFill,4.5);
        QColor textSurface("#303940");
        for(const auto strength:{0.22,0.30,0.43}) {
            const auto touched=surface(strength);
            if(luminance(touched)>luminance(textSurface)) textSurface=touched;
        }
        text=ensureContrast(raw,textSurface,4.5);
        border=ensureContrast(composite(raw,panel,0.70),panel,3.0);
        selection=surface(0.30);
        selectedText=ensureContrast(QColor("#f0f7fa"),selection,4.5);
        tint=surface(0.22);
    }
    QColor surface(qreal strength) const {
        // Selected rows and muted accent cards stay dark with high-contrast text.
        return ensureContrast(composite(raw,QColor("#181c20"),strength),QColor("#eafbf8"),4.5);
    }
};

inline QString recolorStyleSheet(QString base,QColor accent) {
    accent=opaque(accent);
    if(accent==defaultAccent()) return base;
    const Roles r(accent);
    // Exact color tokens in declarations only. We avoid recoloring identifiers,
    // paths, semantic red/amber states, gray surfaces, and disabled controls.
    // The older Studio tokens remain mapped for custom/legacy styles.
    QHash<QString,QColor> colors;
    const auto put=[&](std::initializer_list<const char*> keys,QColor value) {
        for(auto key:keys) colors.insert(QString::fromLatin1(key),value);
    };
    put({"#10291f","#10232a","#0c302c","#122f2b"},r.onFill);
    put({"#51d6c6","#55d5be"},r.fill);
    put({"#8fedcd","#80eedb"},r.hover);
    put({"#49c9a4","#3bab99"},r.pressed);
    put({"#4a9d82","#69d6c3","#54bcaf","#65e4cc","#9cf7e7","#6de6cf",
         "#31695b","#387a6d","#325f64","#316069","#306a5e","#385362",
         "#2a4350","#30515d","#31574b","#c0fae4"},r.border);
    put({"#79e1d1","#80f0d7","#7edaca","#84e2d4","#8be5d8","#9af4e1",
         "#84e4cf","#a8d7dc"},r.text);
    put({"#203b33","#1b382e","#193d38","#185247","#1c3c40","#183c42",
         "#193c36","#192f39","#162c36","#223b33"},r.surface(0.22));
    put({"#244b56","#2b575c","#214750","#264b50","#28505a","#25414a","#293d4b"},r.selection);
    put({"#226e60","#28575a","#26575b","#386e72","#419a88"},r.surface(0.43));
    put({"#ecfcfb","#e0faf7","#eafbf8","#e4fdf8","#d3fbed"},r.selectedText);
    // Mint is both a text color and a button fill in ShowyBox. Resolve by the
    // property name, leaving neutral or semantic tokens in other contexts.
    static const QRegularExpression declaration(QStringLiteral("(?<=[{;])\\s*([-\\w]+)\\s*:\\s*([^;{}]*)"));
    static const QRegularExpression hexColor(QStringLiteral("#[0-9a-fA-F]{6}(?![0-9a-fA-F])"));
    QString result; result.reserve(base.size());
    qsizetype start=0;
    auto decls=declaration.globalMatch(base);
    while(decls.hasNext()){
        const auto decl=decls.next();
        const auto prop=decl.captured(1).toLower();
        const auto value=decl.captured(2);
        const auto position=decl.capturedStart(2);
        result+=base.mid(start,position-start);
        auto matches=hexColor.globalMatch(value);
        qsizetype offset=0;
        while(matches.hasNext()){
            const auto m=matches.next();
            result+=value.mid(offset,m.capturedStart()-offset);
            const auto token=m.captured().toLower();
            QColor mapped=colors.value(token);
            if(token==QStringLiteral("#65e5bd") || token==QStringLiteral("#51d6c6") ||
               token==QStringLiteral("#55d5be") ||
               token==QStringLiteral("#8fedcd") || token==QStringLiteral("#49c9a4")) {
                if(prop==QStringLiteral("color") || prop==QStringLiteral("selection-color")) mapped=r.text;
                else if(prop.startsWith(QStringLiteral("border"))) mapped=r.border;
                else if(prop==QStringLiteral("selection-background-color")) mapped=r.selection;
                else if(token==QStringLiteral("#8fedcd")) mapped=r.hover;
                else if(token==QStringLiteral("#49c9a4")) mapped=r.pressed;
                else mapped=r.fill;
            }
            result+=mapped.isValid()?mapped.name(QColor::HexRgb):m.captured();
            offset=m.capturedEnd();
        }
        result+=value.mid(offset);
        start=decl.capturedEnd(2);
    }
    result+=base.mid(start);
    return result;
}
inline QPalette recolorPalette(QPalette palette,QColor accent) {
    accent=opaque(accent);
    if(accent==defaultAccent()) return palette;
    const Roles r(accent);
    // Keep disabled colors as authored. Dialogs, text selections, and Qt-native
    // controls receive corresponding accessible roles even when QSS is absent.
    for(const auto group:{QPalette::Active,QPalette::Inactive}) {
        palette.setColor(group,QPalette::Highlight,r.selection);
        palette.setColor(group,QPalette::HighlightedText,r.selectedText);
        palette.setColor(group,QPalette::Link,r.text);
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
        palette.setColor(group,QPalette::Accent,r.fill);
#endif
    }
    return palette;
}
} // namespace StudioAccent
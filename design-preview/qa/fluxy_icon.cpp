#include <QApplication>
#include <QFile>
#include <QBuffer>
#include <nekobox/ui/FluxyArt.hpp>
int main(int argc,char**argv){
 QApplication a(argc,argv);
 QList<QByteArray> data;for(int n:{16,20,24,32,40,48,64,96,128,256}){
 QByteArray d;QBuffer b(&d);b.open(QIODevice::WriteOnly);Fluxy::logo(n).save(&b,"PNG");data<<d;}
 QFile f("res/fluxy.ico");if(!f.open(QIODevice::WriteOnly))return 1;
 QDataStream out(&f);out.setByteOrder(QDataStream::LittleEndian);out<<quint16(0)<<quint16(1)<<quint16(data.size());
 int offset=6+16*data.size(),i=0;
 for(int n:{16,20,24,32,40,48,64,96,128,256}){auto d=data[i++];out<<quint8(n)<<quint8(n)<<quint16(0)<<quint16(1)<<quint16(32)<<quint32(d.size())<<quint32(offset);offset+=d.size();}
 for(auto d:data)f.write(d);
 QPixmap samples(600,120);samples.fill(QColor("#151b21"));QPainter p(&samples);
 for(int j=0;j<5;++j)p.drawPixmap(j*120+8,8,Fluxy::logo(104,j-1));
 p.end();samples.save("../BuildShowyDashboard/fluxy-icons.png");
 return Fluxy::logo(256).save("res/public/fluxy.png")?0:1;
}

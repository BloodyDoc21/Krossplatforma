#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDebug>
#include <QEventLoop>
#include <QNetworkDatagram>
#include <QTimer>

int selfTest() {
    Chat a,b, occupied;
    if (!a.start(QStringLiteral("Алиса"),0,true) || !b.start(QStringLiteral("Борис"),0,true)) return 1;
    const auto loop = QHostAddress(QHostAddress::LocalHost);
    if (occupied.start(QStringLiteral("Порт занят"),a.boundPort(),true)) return 2;
    if (!a.send(QHostAddress(),b.boundPort(),QStringLiteral("x"),true).isEmpty()) return 3;
    if (!a.send(loop,b.boundPort(),QString(1400,QChar(u'я')),true).isEmpty()) return 4;
    QEventLoop wait;
    bool gotA=false,gotB=false,ackA=false,ackB=false,timeout=false,rejected=false;
    QObject::connect(&a,&Chat::incoming,&wait,[&](const QString &,const QString &text,const QHostAddress &,quint16 port){
        gotA = text == QStringLiteral("Привет, Алиса") && port == b.boundPort();
    });
    QObject::connect(&b,&Chat::incoming,&wait,[&](const QString &,const QString &text,const QHostAddress &,quint16 port){
        gotB = text == QStringLiteral("Привет, Борис") && port == a.boundPort();
    });
    QString idA,idB,miss;
    QObject::connect(&a,&Chat::acknowledged,&wait,[&](const QString &id){ if(id==idA) ackA=true; if(id==miss) rejected=true; });
    QObject::connect(&b,&Chat::acknowledged,&wait,[&](const QString &id){ ackB = id == idB; });
    QObject::connect(&a,&Chat::timedOut,&wait,[&](const QString &id){ timeout = id == miss; wait.quit(); });
    idA=a.send(loop,b.boundPort(),QStringLiteral("Привет, Борис"),true);
    idB=b.send(loop,a.boundPort(),QStringLiteral("Привет, Алиса"),true);
    QUdpSocket noAck;
    if (!noAck.bind(loop,0)) return 5;
    miss=a.send(loop,noAck.localPort(),QStringLiteral("Без приложения на другом конце"),true);
    QObject::connect(&noAck,&QUdpSocket::readyRead,&wait,[&]{ while(noAck.hasPendingDatagrams()) noAck.receiveDatagram(); });
    QTimer::singleShot(4600,&wait,&QEventLoop::quit);
    wait.exec();
    if (idA.isEmpty() || idB.isEmpty() || miss.isEmpty() || !gotA || !gotB || !ackA || !ackB || !timeout || rejected) return 6;
    qInfo().noquote() << "[PASS] IPv4 loopback: bidirectional Cyrillic messages, ACK in both directions, timeout, port conflict, invalid address, datagram size";
    return 0;
}
int main(int argc,char **argv){
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("UdpChat"));
    QCommandLineParser p; p.setApplicationDescription(QStringLiteral("Qt UDP chat")); p.addHelpOption();
    QCommandLineOption test(QStringLiteral("self-test"));
    QCommandLineOption local(QStringLiteral("loopback"));
    QCommandLineOption demo(QStringLiteral("demo-screen"),QStringLiteral("Save live loopback demo to a PNG."),QStringLiteral("path"));
    QCommandLineOption port(QStringLiteral("port"),QStringLiteral("Local UDP port."),QStringLiteral("port"));
    QCommandLineOption name(QStringLiteral("name"),QStringLiteral("Display name."),QStringLiteral("name"),QStringLiteral("Участник"));
    p.addOptions({test,local,demo,port,name}); p.process(app);
    if (p.isSet(test)) return selfTest();
    Window w(p.isSet(local)||p.isSet(demo)); w.show();
    if(p.isSet(port)){
        bool ok=false; const auto n=p.value(port).toUInt(&ok);
        if (!ok || n<1 || n>65535 || !w.listen(p.value(name),quint16(n))) return 2;
    }
    if(p.isSet(demo)) QTimer::singleShot(0,&w,[&]{w.demoCapture(p.value(demo));});
    return app.exec();
}

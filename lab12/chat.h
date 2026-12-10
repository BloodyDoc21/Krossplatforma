#pragma once
#include <QObject>
#include <QDateTime>
#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QTimer>
#include <QUdpSocket>

struct Peer {
    QString name;
    QHostAddress address;
    quint16 port{};
    qint64 seen{};
};

class Chat final : public QObject {
    Q_OBJECT
public:
    explicit Chat(QObject *parent = nullptr);
    bool start(const QString &name, quint16 port, bool loopback = false);
    bool discover();
    void stop();
    ~Chat() override;
    QString send(const QHostAddress &address, quint16 port, const QString &text, bool confirm);
    quint16 boundPort() const { return socket_.localPort(); }
    const QHash<QString, Peer> &peers() const { return peers_; }
    static constexpr int PacketLimit = 1200;
    static constexpr quint16 DiscoveryPort = 45453;
signals:
    void peersChanged();
    void incoming(const QString &name, const QString &text, const QHostAddress &address, quint16 port);
    void sent(const QHostAddress &address, quint16 port, const QString &text, const QString &id, bool confirm);
    void acknowledged(const QString &id);
    void timedOut(const QString &id);
    void status(const QString &text);
private:
    struct Pending { QHostAddress address; quint16 port; qint64 deadline; };
    static qint64 now();
    QJsonObject make(const QString &type) const;
    bool sendPacket(const QJsonObject &obj, const QHostAddress &address, quint16 port);
    void consume(QUdpSocket &socket, bool discoveryChannel);
    void process(const QJsonObject &m, const QHostAddress &ip, quint16 source, bool discoveryChannel);
    void remember(const QString &id, const QString &name, const QHostAddress &address, quint16 port);
    bool publish(const QString &type);
    void reap();
    QUdpSocket socket_, discovery_;
    QTimer timer_;
    QString id_, name_;
    bool localOnly_{false};
    QHash<QString, Peer> peers_;
    QHash<QString, Pending> pending_;
    QHash<QString, qint64> seen_;
    qint64 lastDiscovery_{};
};

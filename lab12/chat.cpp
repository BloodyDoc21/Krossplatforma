#include "chat.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QSet>
#include <QUuid>

namespace {
constexpr int AckMs = 3000;
constexpr int PeerMs = 90000;
constexpr int DiscoveryMs = 20000;
constexpr int SeenMs = 10000;
constexpr int LimitEntries = 256;
const auto appTag = QStringLiteral("qt-lab12-chat/1");
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool idOk(const QString &id) { return id.size() == 36 && !QUuid(id).isNull(); }
}

qint64 Chat::now() {
    static const auto clock = [] { QElapsedTimer t; t.start(); return t; }();
    return clock.elapsed();
}

Chat::Chat(QObject *parent) : QObject(parent), id_(newId()) {
    connect(&socket_, &QUdpSocket::readyRead, this, [this] { consume(socket_, false); });
    connect(&discovery_, &QUdpSocket::readyRead, this, [this] { consume(discovery_, true); });
    connect(&timer_, &QTimer::timeout, this, &Chat::reap);
    connect(&socket_, &QUdpSocket::errorOccurred, this, [this](auto) {
        emit status(tr("[UDP] %1").arg(socket_.errorString()));
    });
}

Chat::~Chat() { stop(); }

bool Chat::start(const QString &name, quint16 port, bool loopback) {
    stop();
    name_ = name.trimmed();
    if (name_.isEmpty() || name_.size() > 32 || port == DiscoveryPort) {
        emit status(tr("[BIND] Имя: 1–32 символа. %1 зарезервирован для обнаружения.").arg(DiscoveryPort));
        return false;
    }
    localOnly_ = loopback;
    const QHostAddress bindAddress(localOnly_ ? QHostAddress::LocalHost : QHostAddress::AnyIPv4);
    if (!socket_.bind(bindAddress, port, QAbstractSocket::DontShareAddress)) {
        emit status(tr("[BIND] Не удалось занять порт %1: %2").arg(port).arg(socket_.errorString()));
        return false;
    }
    if (!localOnly_ && !discovery_.bind(QHostAddress::AnyIPv4, DiscoveryPort,
            QAbstractSocket::ShareAddress | QAbstractSocket::ReuseAddressHint)) {
        emit status(tr("[DISCOVERY] Обнаружение недоступно: %1. Ручной адрес работает.")
                       .arg(discovery_.errorString()));
    }
    lastDiscovery_ = now();
    timer_.start(200);
    emit status(tr("[BIND] Порт %1. %2").arg(boundPort()).arg(localOnly_
        ? tr("Только локальный обмен.") : tr("IPv4; для обнаружения используется UDP %1.").arg(DiscoveryPort)));
    if (!localOnly_) publish(QStringLiteral("hello"));
    return true;
}

QJsonObject Chat::make(const QString &type) const {
    return {{QStringLiteral("app"), appTag}, {QStringLiteral("type"), type},
            {QStringLiteral("id"), id_}, {QStringLiteral("name"), name_},
            {QStringLiteral("port"), boundPort()}};
}

bool Chat::publish(const QString &type) {
    if (localOnly_ || discovery_.state() != QAbstractSocket::BoundState) return false;
    QSet<QHostAddress> addresses;
    for (const auto &iface : QNetworkInterface::allInterfaces()) {
        const auto f = iface.flags();
        if (!f.testFlag(QNetworkInterface::IsUp) || !f.testFlag(QNetworkInterface::IsRunning)
            || f.testFlag(QNetworkInterface::IsLoopBack) || !f.testFlag(QNetworkInterface::CanBroadcast)) continue;
        for (const auto &entry : iface.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && !entry.broadcast().isNull()) {
                addresses.insert(entry.broadcast());
                if (addresses.size() >= 4) break;
            }
        }
        if (addresses.size() >= 4) break;
    }
    if (addresses.isEmpty()) {
        if (type == QStringLiteral("hello"))
            emit status(tr("[DISCOVERY] Нет активного IPv4-интерфейса с broadcast."));
        return false;
    }
    int success = 0;
    for (const auto &address : addresses)
        if (sendPacket(make(type), address, DiscoveryPort)) ++success;
    if (type == QStringLiteral("hello"))
        emit status(tr("[DISCOVERY] Объявление: %1 локальных интерфейсов.").arg(success));
    return success != 0;
}

bool Chat::discover() {
    const auto t = now();
    if (t - lastDiscovery_ < 750) {
        emit status(tr("[DISCOVERY] Подождите перед повторным поиском."));
        return false;
    }
    lastDiscovery_ = t;
    return publish(QStringLiteral("hello"));
}

bool Chat::sendPacket(const QJsonObject &obj, const QHostAddress &address, quint16 port) {
    if (socket_.state() != QAbstractSocket::BoundState) return false;
    const auto payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (payload.size() > PacketLimit) {
        emit status(tr("[SIZE] Датаграмма %1 Б; лимит %2 Б. Уменьшите сообщение.").arg(payload.size()).arg(PacketLimit));
        return false;
    }
    if (socket_.writeDatagram(payload, address, port) != payload.size()) {
        emit status(tr("[SEND] %1").arg(socket_.errorString()));
        return false;
    }
    return true;
}

QString Chat::send(const QHostAddress &address, quint16 port, const QString &text, bool confirm) {
    if (socket_.state() != QAbstractSocket::BoundState) {
        emit status(tr("[SEND] Сначала откройте порт."));
        return {};
    }
    if (address.protocol() != QAbstractSocket::IPv4Protocol
        || address == QHostAddress::Broadcast || address.isMulticast() || address == QHostAddress::AnyIPv4
        || (localOnly_ && !address.isLoopback()) || !port || port == DiscoveryPort || text.trimmed().isEmpty()) {
        emit status(tr("[SEND] Нужны текст, корректный IPv4 и порт получателя."));
        return {};
    }
    if (confirm && pending_.size() >= LimitEntries) {
        emit status(tr("[SEND] Слишком много ожидающих сообщений."));
        return {};
    }
    auto m = make(QStringLiteral("chat"));
    const auto id = newId();
    m.insert(QStringLiteral("messageId"), id);
    m.insert(QStringLiteral("text"), text);
    m.insert(QStringLiteral("ack"), confirm);
    if (!sendPacket(m, address, port)) return {};
    if (confirm) pending_.insert(id, Pending{address, port, now() + AckMs});
    emit sent(address, port, text, id, confirm);
    return id;
}

void Chat::consume(QUdpSocket &socket, bool discoveryChannel) {
    const int limit = 32;
    int i = 0;
    while (i++ < limit && socket.hasPendingDatagrams()) {
        // receiveDatagram(maxSize) consumes one full UDP packet even when it must truncate it.
        const auto size = socket.pendingDatagramSize();
        const auto d = socket.receiveDatagram(PacketLimit);
        if (!d.isValid() || size < 2 || size > PacketLimit) continue;
        QJsonParseError err{};
        const auto doc = QJsonDocument::fromJson(d.data(), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject())
            process(doc.object(), d.senderAddress(), d.senderPort(), discoveryChannel);
    }
    if (socket.hasPendingDatagrams())
        QTimer::singleShot(0, this, [this, discoveryChannel]{
            consume(discoveryChannel ? discovery_ : socket_, discoveryChannel);
        });
}

void Chat::remember(const QString &id, const QString &name, const QHostAddress &ip, quint16 port) {
    const bool known = peers_.contains(id);
    if (!known && peers_.size() >= LimitEntries) return;
    const auto prev = peers_.value(id);
    peers_.insert(id, Peer{name, ip, port, now()});
    if (!known) emit status(tr("[PEER] Найден %1.").arg(name));
    if (!known || prev.address != ip || prev.port != port || prev.name != name) emit peersChanged();
}

void Chat::process(const QJsonObject &m, const QHostAddress &ip, quint16 source, bool discoveryChannel) {
    if (m.value(QStringLiteral("app")).toString() != appTag) return;
    const auto type = m.value(QStringLiteral("type")).toString();
    const auto id = m.value(QStringLiteral("id")).toString();
    const auto name = m.value(QStringLiteral("name")).toString().trimmed();
    const int port = m.value(QStringLiteral("port")).toInt(-1);
    // The advertised endpoint must be the actual datagram source. This avoids
    // sending discovery responses to an unrelated address or port.
    if (!idOk(id) || id == id_ || name.isEmpty() || name.size() > 32
        || port != source || !source || port == DiscoveryPort
        || (localOnly_ && !ip.isLoopback())) return;
    if (discoveryChannel) {
        if (type == QStringLiteral("bye")) {
            const auto p = peers_.value(id);
            if (p.address == ip && p.port == source && peers_.remove(id)) {
                emit status(tr("[PEER] %1 вышел.").arg(p.name));
                emit peersChanged();
            }
        } else if (type == QStringLiteral("hello")) {
            const auto old = peers_.value(id);
            const auto t = now();
            remember(id, name, ip, source);
            if (!old.port || (t - old.seen) >= 500)
                sendPacket(make(QStringLiteral("here")), ip, source);
        }
        return;
    }
    if (type == QStringLiteral("here")) {
        remember(id, name, ip, source);
        return;
    }
    const auto mid = m.value(QStringLiteral("messageId")).toString();
    if (!idOk(mid)) return;
    if (type == QStringLiteral("ack")) {
        const auto it = pending_.find(mid);
        if (it != pending_.end() && it->address == ip && it->port == source) {
            pending_.erase(it);
            emit acknowledged(mid);
        }
    } else if (type == QStringLiteral("chat")) {
        const auto text = m.value(QStringLiteral("text")).toString();
        if (text.trimmed().isEmpty()) return;
        const auto seenId = id + mid;
        if (!seen_.contains(seenId)) {
            if (seen_.size() >= LimitEntries) seen_.erase(seen_.begin());
            seen_.insert(seenId, now() + SeenMs);
            emit incoming(name, text, ip, source);
        }
        if (m.value(QStringLiteral("ack")).toBool()) {
            auto ack = make(QStringLiteral("ack"));
            ack.insert(QStringLiteral("messageId"), mid);
            sendPacket(ack, ip, source);
        }
    }
}

void Chat::reap() {
    const auto t = now();
    if (!localOnly_ && t - lastDiscovery_ >= DiscoveryMs) discover();
    bool changed = false;
    for (auto it = peers_.begin(); it != peers_.end();) {
        if (t - it->seen >= PeerMs) {
            it = peers_.erase(it);
            changed = true;
        } else ++it;
    }
    if (changed) emit peersChanged();
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->deadline <= t) {
            const auto id = it.key();
            it = pending_.erase(it);
            emit timedOut(id);
        } else ++it;
    }
    for (auto it = seen_.begin(); it != seen_.end();) {
        if (*it <= t) it = seen_.erase(it); else ++it;
    }
}

void Chat::stop() {
    timer_.stop();
    if (socket_.state() == QAbstractSocket::BoundState) publish(QStringLiteral("bye"));
    socket_.close();
    discovery_.close();
    const auto awaiting = pending_.keys();
    pending_.clear();
    for (const auto &id : awaiting) emit timedOut(id);
    seen_.clear();
    if (!peers_.isEmpty()) {
        peers_.clear();
        emit peersChanged();
    }
}

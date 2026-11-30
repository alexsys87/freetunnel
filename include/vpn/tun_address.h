// cppcheck-suppress-file missingIncludeSystem
#pragma once

// The tunnel interface's own addresses (vendor/trusttunnel/14-*.patch).
//
// The core gives its interface 172.16.219.2 and fd01::2 on every machine it
// runs on. A page that is allowed to see local addresses (WebRTC, once it has
// the camera or the microphone) recognises those two as this VPN core's. So
// each session takes a random private address instead: an IPv4 one in
// 10.0.0.0/8 and an IPv6 one in fd00::/8 (RFC 4193's random unique local
// addresses), which look like any other second network on a computer, a VM's
// or a container's. Random per session, not per installation: a fixed random
// address would be one that tells this computer apart from every other.
//
// An address inside a network the computer is already on would shadow part of
// it, so the networks of every interface that is up are left out; when no free
// address turns up, the core's own is used.

#include <QHostAddress>
#include <QList>
#include <QNetworkInterface>
#include <QPair>
#include <QRandomGenerator>
#include <QString>

#include <algorithm>

namespace freetunnel::tun_address {

using Subnet = QPair<QHostAddress, int>; // network address, prefix length

// The networks of every interface that is up, loopback included.
inline QList<Subnet> subnetsInUse()
{
    QList<Subnet> out;
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &iface : interfaces) {
        if (!iface.flags().testFlag(QNetworkInterface::IsUp))
            continue;
        const QList<QNetworkAddressEntry> entries = iface.addressEntries();
        for (const QNetworkAddressEntry &entry : entries) {
            if (entry.ip().isNull() || entry.prefixLength() < 0)
                continue;
            QHostAddress ip = entry.ip();
            ip.setScopeId(QString());
            out.append({ip, entry.prefixLength()});
        }
    }
    return out;
}

inline bool isInUse(const QHostAddress &candidate, const QList<Subnet> &inUse)
{
    return std::any_of(inUse.cbegin(), inUse.cend(), [&candidate](const Subnet &subnet) {
        return subnet.first.protocol() == candidate.protocol()
                && candidate.isInSubnet(subnet.first, subnet.second);
    });
}

// 10.x.y.z, with x from 16 up: home and office networks crowd the start of
// 10.0.0.0/8 (10.0.0.0/24, 10.0.1.0/24, 10.1.1.0/24, OpenVPN's 10.8.0.0/24),
// and z neither a network's first nor its last address in any /24. An empty
// string when nothing free turned up.
inline QString pickIpv4(const QList<Subnet> &inUse, QRandomGenerator &rng)
{
    for (int attempt = 0; attempt < 64; ++attempt) {
        const quint32 x = rng.bounded(16u, 255u);
        const quint32 y = rng.bounded(0u, 256u);
        const quint32 z = rng.bounded(2u, 254u);
        const QHostAddress candidate((10u << 24) | (x << 16) | (y << 8) | z);
        if (!isInUse(candidate, inUse))
            return candidate.toString();
    }
    return {};
}

// fdXX:XXXX:XXXX:XXXX:XXXX:XXXX:XXXX:XXXX: RFC 4193's random global ID, a
// random subnet and a random interface ID, never all-zero. An empty string when
// nothing free turned up.
inline QString pickIpv6(const QList<Subnet> &inUse, QRandomGenerator &rng)
{
    for (int attempt = 0; attempt < 64; ++attempt) {
        Q_IPV6ADDR bytes{};
        bytes[0] = 0xfd;
        for (int i = 1; i < 16; ++i)
            bytes[i] = static_cast<quint8>(rng.bounded(256u));
        if (bytes[15] == 0)
            bytes[15] = 1;
        const QHostAddress candidate(bytes);
        if (!isInUse(candidate, inUse))
            return candidate.toString();
    }
    return {};
}

} // namespace freetunnel::tun_address

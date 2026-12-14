// Vedi rete.h. Formati standard: RNDIS PACKET_MSG (44 byte di intestazione), Ethernet II,
// ARP (RFC 826), IPv4 (RFC 791, con ricomposizione dei frammenti), UDP (RFC 768, checksum 0).
#include "rete.h"
#include <string.h>

#define RNDIS_PACKET_MSG 1u
#define RNDIS_HDR 44

static void w16be(uint8_t *p, uint16_t v) { p[0] = v >> 8; p[1] = v; }
static void w32be(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void w32le(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint16_t r16be(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t r32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t r32le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

void iml_rete_init(iml_rete *r) {
    memset(r, 0, sizeof *r);
    const uint8_t mac[6] = { 0x02, 0x49, 0x4d, 0x4c, 0x4b, 0x01 };   // amministrato localmente
    memcpy(r->mio_mac, mac, 6);
    r->ip_id = 1;
}

/// Avvolge una trama Ethernet (già scritta da out+44) nell'intestazione RNDIS PACKET_MSG.
static int rndis(uint8_t *out, int eth) {
    memset(out, 0, RNDIS_HDR);
    w32le(out, RNDIS_PACKET_MSG);
    w32le(out + 4, RNDIS_HDR + eth);   // MessageLength
    w32le(out + 8, RNDIS_HDR - 8);     // DataOffset, contato dal campo stesso
    w32le(out + 12, eth);              // DataLength
    return RNDIS_HDR + eth;
}

static uint16_t somma(const uint8_t *p, int n) {
    uint32_t s = 0;
    for (int i = 0; i + 1 < n; i += 2) s += r16be(p + i);
    if (n & 1) s += p[n - 1] << 8;
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return (uint16_t)~s;
}

int iml_rete_udp(iml_rete *r, const uint8_t *dati, int n, uint8_t *out, int cap) {
    int eth = 14 + 20 + 8 + n;
    if (RNDIS_HDR + eth > cap || n > 1472) return 0;
    uint8_t *e = out + RNDIS_HDR;
    static const uint8_t tutti[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    memcpy(e, r->suo_noto ? r->suo_mac : tutti, 6);
    memcpy(e + 6, r->mio_mac, 6);
    w16be(e + 12, 0x0800);
    uint8_t *ip = e + 14;
    memset(ip, 0, 20);
    ip[0] = 0x45; w16be(ip + 2, 20 + 8 + n); w16be(ip + 4, r->ip_id++); ip[8] = 64; ip[9] = 17;
    w32be(ip + 12, IML_IP_NOSTRO); w32be(ip + 16, IML_IP_GOGGLES);
    w16be(ip + 10, somma(ip, 20));
    uint8_t *u = ip + 20;
    w16be(u, IML_PORTA_NOSTRA); w16be(u + 2, IML_PORTA_GOGGLES); w16be(u + 4, 8 + n); w16be(u + 6, 0);
    memcpy(u + 8, dati, n);
    return rndis(out, eth);
}

static int arp(iml_rete *r, uint8_t *out, int cap, int op, const uint8_t *suo_mac, uint32_t suo_ip) {
    int eth = 14 + 28;
    if (RNDIS_HDR + eth > cap) return 0;
    uint8_t *e = out + RNDIS_HDR;
    static const uint8_t tutti[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }, zero[6] = { 0 };
    memcpy(e, op == 1 ? tutti : suo_mac, 6);
    memcpy(e + 6, r->mio_mac, 6);
    w16be(e + 12, 0x0806);
    uint8_t *a = e + 14;
    w16be(a, 1); w16be(a + 2, 0x0800); a[4] = 6; a[5] = 4; w16be(a + 6, op);
    memcpy(a + 8, r->mio_mac, 6); w32be(a + 14, IML_IP_NOSTRO);
    memcpy(a + 18, op == 1 ? zero : suo_mac, 6); w32be(a + 24, suo_ip);
    return rndis(out, eth);
}

int iml_rete_arp_richiesta(iml_rete *r, uint8_t *out, int cap) { return arp(r, out, cap, 1, NULL, IML_IP_GOGGLES); }

static void ipv4(iml_rete *r, const uint8_t *ip, int n, void (*udp)(void *, const uint8_t *, int), void *ctx) {
    if (n < 20 || (ip[0] >> 4) != 4) { r->n_scarti++; return; }
    int ihl = (ip[0] & 15) * 4, tot = r16be(ip + 2);
    if (ihl < 20 || tot > n || tot < ihl || ip[9] != 17 || r32be(ip + 16) != IML_IP_NOSTRO) { r->n_scarti++; return; }
    uint16_t fl = r16be(ip + 6);
    int mf = (fl & 0x2000) != 0, off = (fl & 0x1fff) * 8;
    const uint8_t *p = ip + ihl; int len = tot - ihl;
    if (mf || off) {                      // frammento: ricompongo
        uint16_t id = r16be(ip + 4);
        if (id != r->fr_id || off == 0) { r->fr_id = id; r->fr_tot = -1; r->fr_ricevuti = 0; }
        if (off + len > (int)sizeof r->fr_buf) { r->n_scarti++; return; }
        memcpy(r->fr_buf + off, p, len);
        r->fr_ricevuti += len;
        if (!mf) r->fr_tot = off + len;
        if (r->fr_tot < 0 || r->fr_ricevuti < r->fr_tot) return;
        p = r->fr_buf; len = r->fr_tot; r->fr_tot = -1; r->fr_ricevuti = 0;
    }
    if (len < 8 || r16be(p) != IML_PORTA_GOGGLES) { r->n_scarti++; return; }
    int ul = r16be(p + 4);
    if (ul < 8 || ul > len) { r->n_scarti++; return; }
    r->n_udp++;
    udp(ctx, p + 8, ul - 8);
}

void iml_rete_analizza(iml_rete *r, const uint8_t *in, int n,
                       void (*udp)(void *, const uint8_t *, int),
                       void (*invia)(void *, const uint8_t *, int), void *ctx) {
    while (n >= 16) {
        uint32_t tipo = r32le(in), lung = r32le(in + 4), doff = r32le(in + 8), dlen = r32le(in + 12);
        if (lung < 16 || lung > (uint32_t)n) break;
        if (tipo == RNDIS_PACKET_MSG && 8 + doff + dlen <= lung && dlen >= 14) {
            const uint8_t *e = in + 8 + doff;
            r->n_eth++;
            uint16_t et = r16be(e + 12);
            if (et == 0x0800) ipv4(r, e + 14, (int)dlen - 14, udp, ctx);
            else if (et == 0x0806 && dlen >= 14 + 28) {
                const uint8_t *a = e + 14;
                uint16_t op = r16be(a + 6);
                r->n_arp++;
                if (r32be(a + 14) == IML_IP_GOGGLES) { memcpy(r->suo_mac, a + 8, 6); r->suo_noto = 1; }
                if (op == 1 && r32be(a + 24) == IML_IP_NOSTRO) {          // ci chiedono chi siamo
                    uint8_t m[RNDIS_HDR + 42];
                    int k = arp(r, m, sizeof m, 2, a + 8, r32be(a + 14));
                    if (k) invia(ctx, m, k);
                }
            }
        }
        in += lung; n -= lung;
    }
}

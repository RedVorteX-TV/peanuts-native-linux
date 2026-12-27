// Online rooms: a game's own local wireless play over the internet, between two devices directly (upstream's co-op module in peanuts-run, runtime/online;
// every link proves the room's key and is encrypted end to end). There is no server: the host's port is opened on its own router for as long as the game
// runs (UPnP, else NAT-PMP), and the code the host gives out holds its internet address and the room's key. A VPN such as Tailscale works in place of the
// router. Nothing here runs unless the player set a game to Host and Online; only the player's own router is asked
#include "core.hpp"
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <fcntl.h>
#include <ifaddrs.h>
#include <mutex>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace pn {
namespace {
typedef std::chrono::steady_clock clk;
int left_ms(clk::time_point end) { auto d = std::chrono::duration_cast<std::chrono::milliseconds>(end - clk::now()).count(); return d < 0 ? 0 : (int)d; }
std::string ip_text(uint32_t ip) { char b[32]; snprintf(b, sizeof b, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255); return b; }
bool ip_parse(const std::string &s, uint32_t &ip) { in_addr a; if (inet_pton(AF_INET, s.c_str(), &a) != 1) return false; ip = ntohl(a.s_addr); return true; }
bool ip_private(uint32_t ip) { return ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE; }
bool ip_shared(uint32_t ip) { return ip >> 22 == (100u << 2 | 1u); }   // 100.64.0.0/10: a provider's shared addresses, and Tailscale's own
bool ip_public(uint32_t ip) { return ip >> 24 != 0 && ip >> 24 != 127 && ip >> 28 < 14 && !ip_private(ip) && !ip_shared(ip); }
sockaddr_in addr_of(uint32_t ip, int port) { sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(ip); a.sin_port = htons((uint16_t)port); return a; }

// ---- HTTP to the router (plain, as UPnP is): the whole answer, at most 256 KiB, before the deadline ----
bool http(uint32_t ip, int port, const std::string &req, std::string &out, clk::time_point end, uint32_t *self = nullptr) {
    out.clear();
    int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0); if (s < 0) return false;
    sockaddr_in a = addr_of(ip, port); bool ok = false;
    pollfd p{s, POLLOUT, 0}; int err = 0; socklen_t el = sizeof err;
    if ((connect(s, (sockaddr *)&a, sizeof a) == 0 || (errno == EINPROGRESS && poll(&p, 1, left_ms(end)) == 1 && getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0))) {
        if (self) { sockaddr_in me{}; socklen_t ml = sizeof me; if (getsockname(s, (sockaddr *)&me, &ml) == 0) *self = ntohl(me.sin_addr.s_addr); }
        size_t at = 0; bool sent = true;
        while (at < req.size()) {
            ssize_t n = send(s, req.data() + at, req.size() - at, MSG_NOSIGNAL);
            if (n > 0) { at += (size_t)n; continue; }
            p.events = POLLOUT; if (n < 0 && errno == EAGAIN && poll(&p, 1, left_ms(end)) == 1) continue;
            sent = false; break;
        }
        while (sent && out.size() < (256u << 10)) {
            char b[4096]; ssize_t n = recv(s, b, sizeof b, 0);
            if (n > 0) { out.append(b, (size_t)n); ok = true; }
            else if (n == 0) break;
            else if (errno == EAGAIN) { p.events = POLLIN; if (poll(&p, 1, left_ms(end)) != 1) break; }
            else { ok = false; break; }
            size_t h = out.find("\r\n\r\n");   // a router that keeps the connection open: its Content-Length says where the answer ends
            if (h != std::string::npos) {
                std::string head = out.substr(0, h); for (auto &c : head) c = (char)tolower((unsigned char)c);
                size_t cl = head.find("content-length:");
                if (cl != std::string::npos && out.size() >= h + 4 + (size_t)strtoul(head.c_str() + cl + 15, nullptr, 10)) break;
            }
        }
    }
    close(s);
    return ok && out.rfind("HTTP/", 0) == 0;
}
int http_status(const std::string &r) { size_t s = r.find(' '); return s == std::string::npos ? 0 : atoi(r.c_str() + s + 1); }
bool url_split(const std::string &u, uint32_t &ip, int &port, std::string &path) {   // http://a.b.c.d[:port]/path
    if (u.rfind("http://", 0) != 0) return false;
    size_t s = u.find('/', 7); std::string hp = u.substr(7, s == std::string::npos ? std::string::npos : s - 7); path = s == std::string::npos ? "/" : u.substr(s);
    size_t c = hp.find(':'); port = c == std::string::npos ? 80 : atoi(hp.c_str() + c + 1);
    return port > 0 && port < 65536 && ip_parse(hp.substr(0, c), ip);
}
std::string xml_tag(const std::string &x, const std::string &tag, size_t from = 0, size_t to = std::string::npos) {   // the text of the first <tag> or <ns:tag>
    for (size_t p = from; (p = x.find(tag, p)) != std::string::npos && p < to; p += tag.size()) {
        if (p == 0 || (x[p - 1] != '<' && x[p - 1] != ':')) continue;
        size_t g = p + tag.size(); if (g >= x.size() || (x[g] != '>' && x[g] != ' ')) continue;
        g = x.find('>', g); if (g == std::string::npos) return "";
        size_t e = x.find('<', g + 1); return e == std::string::npos ? "" : trim(x.substr(g + 1, e - g - 1));
    }
    return "";
}

// ---- the router: UPnP's port service, or NAT-PMP ----
struct Router { int kind = 0; uint32_t ip = 0, self = 0; int port = 0; std::string path, type; };   // kind 1: UPnP, 2: NAT-PMP; self: this device as the router sees it
int soap(const Router &r, const std::string &action, const std::string &args, std::string &body, clk::time_point end) {   // 0 done, else UPnP's error (or -1)
    std::string x = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" +
                    action + " xmlns:u=\"" + r.type + "\">" + args + "</u:" + action + "></s:Body></s:Envelope>\r\n";
    std::string q = "POST " + r.path + " HTTP/1.1\r\nHost: " + ip_text(r.ip) + ":" + std::to_string(r.port) + "\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + r.type + "#" +
                    action + "\"\r\nConnection: close\r\nContent-Length: " + std::to_string(x.size()) + "\r\n\r\n" + x;
    if (!http(r.ip, r.port, q, body, end)) return -1;
    if (http_status(body) == 200) return 0;
    int e = atoi(xml_tag(body, "errorCode").c_str()); return e ? e : -1;
}
bool upnp_describe(const std::string &loc, uint32_t from, Router &r, clk::time_point end) {
    uint32_t ip; int port; std::string path, d;
    if (!url_split(loc, ip, port, path) || ip != from) return false;   // only what answered, never another machine it names
    if (!http(ip, port, "GET " + path + " HTTP/1.1\r\nHost: " + ip_text(ip) + ":" + std::to_string(port) + "\r\nConnection: close\r\n\r\n", d, end, &r.self) || http_status(d) != 200) return false;
    for (const char *svc : {"urn:schemas-upnp-org:service:WANIPConnection:", "urn:schemas-upnp-org:service:WANPPPConnection:"}) {
        size_t p = d.find(svc); if (p == std::string::npos) continue;
        size_t b = d.rfind("<service>", p), e = d.find("</service>", p); if (b == std::string::npos || e == std::string::npos) continue;
        std::string type = xml_tag(d, "serviceType", b, e), ctl = xml_tag(d, "controlURL", b, e); if (type.empty() || ctl.empty()) continue;
        if (ctl.rfind("http://", 0) == 0) { uint32_t cip; int cp; std::string cpath; if (!url_split(ctl, cip, cp, cpath) || cip != ip) continue; port = cp; ctl = cpath; }
        else if (ctl[0] != '/') ctl = "/" + ctl;
        if ((type + ctl).find_first_of("\r\n\"<>& ") != std::string::npos) continue;
        r.kind = 1; r.ip = ip; r.port = port; r.path = ctl; r.type = type; return true;
    }
    return false;
}
bool upnp_find(uint32_t lan, uint32_t gw, Router &r, clk::time_point end) {
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0); if (s < 0) return false;
    sockaddr_in me = addr_of(lan, 0); in_addr mi{htonl(lan)}; setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &mi, sizeof mi);
    if (bind(s, (sockaddr *)&me, sizeof me) != 0) { close(s); return false; }
    auto ask = [&] {
        for (const char *st : {"urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2", "urn:schemas-upnp-org:service:WANIPConnection:1"})
            for (uint32_t to : {0xEFFFFFFAu, gw}) {
                if (!to) continue;
                std::string q = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: ") + st + "\r\n\r\n";
                sockaddr_in a = addr_of(to, 1900); if (sendto(s, q.data(), q.size(), 0, (sockaddr *)&a, sizeof a) < 0) {}
            } };
    std::vector<std::string> seen; bool ok = false, again = false; auto t0 = clk::now(); ask();
    while (!ok && left_ms(end) > 0) {
        if (!again && clk::now() - t0 > std::chrono::milliseconds(800)) { again = true; ask(); }   // datagrams get lost on Wi-Fi: once more
        pollfd p{s, POLLIN, 0}; if (poll(&p, 1, std::min(left_ms(end), 200)) != 1) continue;
        char b[2048]; sockaddr_in f{}; socklen_t fl = sizeof f; ssize_t n = recvfrom(s, b, sizeof b, 0, (sockaddr *)&f, &fl); if (n <= 0) continue;
        std::string a(b, (size_t)n), low = a; for (auto &c : low) c = (char)tolower((unsigned char)c);
        size_t l = low.find("\nlocation:"); if (l == std::string::npos) continue;
        std::string loc = trim(a.substr(l + 10, a.find('\n', l + 10) - l - 10));
        if (std::find(seen.begin(), seen.end(), loc) != seen.end() || seen.size() >= 8) continue;
        seen.push_back(loc);
        ok = upnp_describe(loc, ntohl(f.sin_addr.s_addr), r, std::min(clk::now() + std::chrono::milliseconds(2500), end + std::chrono::milliseconds(1500)));
    }
    close(s); return ok;
}
bool pmp(uint32_t gw, const unsigned char *q, size_t qn, unsigned char *a, size_t an, int tries = 3) {   // one NAT-PMP question (RFC 6886)
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (s < 0) return false;
    sockaddr_in to = addr_of(gw, 5351); bool ok = false;
    if (connect(s, (sockaddr *)&to, sizeof to) == 0)
        for (int i = 0, w = 250; i < tries && !ok; i++, w *= 2) {
            if (send(s, q, qn, 0) < 0) break;
            auto end = clk::now() + std::chrono::milliseconds(w);
            while (!ok && left_ms(end) > 0) {
                pollfd p{s, POLLIN, 0}; if (poll(&p, 1, left_ms(end)) != 1) break;
                ssize_t n = recv(s, a, an, 0); if (n < 0) break;
                ok = n == (ssize_t)an && a[0] == 0 && a[1] == (q[1] | 128);
            }
        }
    close(s); return ok && a[2] == 0 && a[3] == 0;
}
bool pmp_map(uint32_t gw, bool udp, int port, uint32_t life, int &got) {
    unsigned char q[12] = {0, (unsigned char)(udp ? 1 : 2), 0, 0, (unsigned char)(port >> 8), (unsigned char)port, (unsigned char)(life ? port >> 8 : 0), (unsigned char)(life ? port : 0),
                           (unsigned char)(life >> 24), (unsigned char)(life >> 16), (unsigned char)(life >> 8), (unsigned char)life}, a[16];
    if (!pmp(gw, q, sizeof q, a, sizeof a)) return false;
    got = a[10] << 8 | a[11]; return true;
}
uint32_t gateway() {   // the default route's
    std::string t = read_file("/proc/net/route"); uint32_t best = 0; unsigned long metric = ~0ul;
    for (auto &l : split(t, '\n')) {
        char dev[32]; unsigned long dst, gw, fl, ref, use, met; if (sscanf(l.c_str(), "%31s %lx %lx %lx %lu %lu %lu", dev, &dst, &gw, &fl, &ref, &use, &met) != 7) continue;
        if (dst == 0 && gw && (fl & 2) && met < metric) { metric = met; best = ntohl((uint32_t)gw); }
    }
    return best;
}
int upnp_add(const Router &r, bool udp, int port, uint32_t life, clk::time_point end) {
    std::string b, p = std::to_string(port);
    return soap(r, "AddPortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + p + "</NewExternalPort><NewProtocol>" + (udp ? "UDP" : "TCP") + "</NewProtocol><NewInternalPort>" + p +
                "</NewInternalPort><NewInternalClient>" + ip_text(r.self) + "</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>Peanuts Native</NewPortMappingDescription>"
                "<NewLeaseDuration>" + std::to_string(life) + "</NewLeaseDuration>", b, end);
}
void unmap(const Router &r, bool udp, int port) {
    auto end = clk::now() + std::chrono::milliseconds(1200);
    if (r.kind == 1) { std::string b; soap(r, "DeletePortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(port) + "</NewExternalPort><NewProtocol>" + (udp ? "UDP" : "TCP") + "</NewProtocol>", b, end); }
    else if (r.kind == 2) { int got; pmp_map(r.ip, udp, port, 0, got); }
}
const uint32_t LEASE = 7200;   // seconds; asked again while the game runs. A launcher that was killed leaves the port open this long at most (nothing listens on it then)
// One port, TCP and UDP, the same number outside and inside (the module tells the other side its own number). 1 open, 0 taken by another device, -1 refused
int map_port(const Router &r, int port) {
    for (int udp = 0; udp < 2; udp++) {
        int bad = 0;
        if (r.kind == 1) {
            auto end = clk::now() + std::chrono::milliseconds(2500);
            int e = upnp_add(r, udp, port, LEASE, end);
            if (e == 725 || e == 402) e = upnp_add(r, udp, port, 0, end);   // a router that only opens ports until told otherwise
            bad = e == 0 ? 0 : e == 718 || e == 729 ? 1 : 2;
        } else { int got = 0; if (!pmp_map(r.ip, udp, port, LEASE, got)) bad = 2; else if (got != port) { unmap(r, udp, port); bad = 1; } }
        if (bad) { if (udp) unmap(r, false, port); return bad == 1 ? 0 : -1; }
    }
    return 1;
}

std::mutex g_mu;                 // one start, check or end at a time
Router g_router; int g_port = 0; // the port that is open now (0: none)
std::atomic<int> g_gen{0};       // counts starts and ends: the thread that renews the lease ends with its own

uint32_t vpn_ip() {   // this device's Tailscale (or alike) address, 0 without one
    ifaddrs *ifs = nullptr; uint32_t r = 0; if (getifaddrs(&ifs) != 0) return 0;
    for (ifaddrs *i = ifs; i && !r; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP)) { uint32_t ip = ntohl(((sockaddr_in *)i->ifa_addr)->sin_addr.s_addr); if (ip_shared(ip)) r = ip; }
    freeifaddrs(ifs); return r;
}
std::string grouped(const std::string &s) { std::string o; for (size_t i = 0; i < s.size(); i++) { if (i && i % 4 == 0) o += '-'; o += s[i]; } return o; }
void close_port() { if (g_port) { unmap(g_router, false, g_port); unmap(g_router, true, g_port); g_port = 0; } }

OnlineRoom open_room(const std::string &secret, const std::string &manual) {   // g_mu held
    OnlineRoom o; o.port = 47600;
    auto code = [&](uint32_t ip) { o.ok = true; o.code = grouped(local_room_code(ip, o.port) + secret); };
    if (!trim(manual).empty()) {   // the player opened the port themself
        std::string m = trim(manual); size_t c = m.find(':'); uint32_t ip = 0; int p = c == std::string::npos ? 47600 : atoi(m.c_str() + c + 1);
        if (!ip_parse(m.substr(0, c), ip) || !(ip_public(ip) || ip_shared(ip) || ip_private(ip)) || p < 1024 || p > 65535) { o.note = "The address you typed is not complete. It looks like 203.0.113.7."; return o; }
        o.port = p; code(ip); o.note = "Uses the address you typed. Your router must send port " + std::to_string(p) + " (TCP and UDP) to this device."; return o;
    }
    auto lans = local_lan_ipv4s(); uint32_t vpn = vpn_ip(), gw = gateway();
    std::string why; Router r; bool have = false, answered = false; uint32_t ext = 0;
    if (lans.empty()) why = "This device is not on a network.";
    else {
        have = upnp_find(lans[0], gw, r, clk::now() + std::chrono::milliseconds(2500));
        answered = have;   // a router behind a provider's shared address may answer and name no address
        if (have) { std::string b; if (soap(r, "GetExternalIPAddress", "", b, clk::now() + std::chrono::milliseconds(2500)) != 0 || !ip_parse(xml_tag(b, "NewExternalIPAddress"), ext)) have = false; }
        if (!have && gw) { unsigned char q[2] = {0, 0}, a[12]; if (pmp(gw, q, 2, a, sizeof a)) { r = Router(); r.kind = 2; r.ip = gw; ext = (uint32_t)a[8] << 24 | (uint32_t)a[9] << 16 | (uint32_t)a[10] << 8 | a[11]; have = true; } }
        if (!have && answered) why = "Your router has no internet address of its own, or did not tell it. Let a friend host, or use Tailscale on every device.";
        else if (!have) why = "Your router did not open a port: UPnP is off in its settings, or it has none. Turn UPnP on in the router's settings and check again.";
        else if (!ip_public(ext)) { have = false; why = ext == 0 ? "Your router has no internet address right now." :
            "Your router has no internet address of its own: your provider shares one between customers, or there is a second router in front. Others can't reach this device that way. Let a friend host, or use Tailscale on every device."; }
        else {
            int m = 0; for (int p = 47600; p < 47610 && m == 0; p++) { m = map_port(r, p); if (m == 1) { g_router = r; g_port = o.port = p; } }
            if (m != 1) { have = false; why = "Your router refused to open a port. Check UPnP in its settings."; }
        }
    }
    if (have) { code(ext); o.router = true; o.note = "Your router opened the port: friends anywhere can join with this code."; return o; }
    if (vpn) { o.port = 47600; code(vpn); o.note = "Your router did not open a port, so this code works for devices on your Tailscale (or similar) network."; return o; }
    o.note = why; return o;
}
}  // namespace

std::string online_secret(bool fresh) {   // the room's key: 16 symbols, 80 bits, kept until the player asks for a new one
    static const char B32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    std::string s = C.get("online_secret");
    if (!fresh && s.size() == 16 && s.find_first_not_of(B32) == std::string::npos) return s;
    unsigned char b[16]; int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC); bool got = fd >= 0 && read(fd, b, sizeof b) == (ssize_t)sizeof b; if (fd >= 0) close(fd);
    if (!got) return "";   // no key at all rather than one that can be guessed
    s.clear(); for (unsigned char c : b) s += B32[c & 31];
    C.set("online_secret", s); return s;
}
OnlineRoom online_check(const std::string &secret, const std::string &manual) {   // what a start would give; a port that was opened to find out is closed again
    std::lock_guard<std::mutex> l(g_mu); if (g_port) { OnlineRoom o; o.note = "A game is hosting right now."; return o; }
    OnlineRoom o = open_room(secret, manual); close_port(); return o;
}
OnlineRoom online_host_begin(const std::string &secret, const std::string &manual) {
    std::lock_guard<std::mutex> l(g_mu); close_port();
    OnlineRoom o = open_room(secret, manual); int gen = ++g_gen;
    if (g_port) std::thread([gen] {
        for (int s = 0; g_gen == gen; s++) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (s % 2400 != 2399) continue;
            std::lock_guard<std::mutex> l2(g_mu); if (g_gen == gen && g_port) map_port(g_router, g_port);
        } }).detach();
    return o;
}
void online_host_end() { if (!g_port) return; std::lock_guard<std::mutex> l(g_mu); ++g_gen; close_port(); }
}  // namespace pn

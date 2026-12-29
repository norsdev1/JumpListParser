#include "bytes.hpp"
#include <cstdio>

namespace jl {

static void put(std::string& s, uint32_t c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
}
std::string utf16(View v, size_t at, size_t chars) {
    std::string s;
    for (size_t i = 0; i < chars && v.has(at + i * 2, 2); i++) {
        uint32_t c = v.u16(at + i * 2);
        if (!c) break;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < chars) {
            uint32_t d = v.u16(at + i * 2 + 2);
            if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i++; }
        }
        put(s, c >= 0xD800 && c < 0xE000 ? 0xFFFD : c);
    }
    return s;
}
std::string utf16z(View v, size_t at) { return utf16(v, at, v.n / 2); }

static std::string latin1(const char* p, size_t n) { std::string s; for (size_t i = 0; i < n; i++) put(s, (uint8_t)p[i]); return s; }
std::string (*ansiDecoder)(const char*, size_t) = latin1;
std::string ansiz(View v, size_t at, size_t max) {
    size_t n = 0;
    while (n < max && v.has(at + n, 1) && v.p[at + n]) n++;
    return n ? ansiDecoder((const char*)v.p + at, n) : "";
}
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string hex(uint64_t v, int digits) { char t[24]; snprintf(t, sizeof t, "%0*llx", digits, (unsigned long long)v); return t; }
bool saneTime(uint64_t t) { return t >= 119600064000000000ULL && t < 157766016000000000ULL; }

Guid guidAt(View v, size_t at) { Guid g; if (v.has(at, 16)) memcpy(g.b, v.p + at, 16); return g; }
std::string Guid::text() const {
    char t[40];
    snprintf(t, sizeof t, "{%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X}", b[3], b[2], b[1], b[0], b[5], b[4], b[7], b[6],
             b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return t;
}
uint64_t Guid::time() const {
    if (!timed()) return 0;
    uint64_t v; memcpy(&v, b, 8);
    v &= 0x0FFFFFFFFFFFFFFFULL;
    const uint64_t GREGORIAN = 5748192000000000ULL;           // 1582-10-15 to 1601-01-01
    return v > GREGORIAN && saneTime(v - GREGORIAN) ? v - GREGORIAN : 0;
}
std::string Guid::mac() const {
    if (!timed()) return "";
    char t[20]; snprintf(t, sizeof t, "%02x:%02x:%02x:%02x:%02x:%02x", b[10], b[11], b[12], b[13], b[14], b[15]);
    return t;
}

}

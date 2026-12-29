#include "hive.hpp"

namespace jl {

static const size_t BASE = 4096;                                        // the header comes before the cells
static View cell(View f, uint32_t at) {                                 // a cell starts with its size, negative when it is in use
    if (at == 0xFFFFFFFF) return View();
    int64_t n = f.num<int32_t>(BASE + at);
    return n < -4 ? f.sub(BASE + at + 4, size_t(-n - 4)) : View();
}
static bool is(View c, const char* sig) { return c.n >= 4 && c.p[0] == sig[0] && c.p[1] == sig[1]; }
static std::string nameAt(View c, size_t at, size_t n, bool ascii) { return lower(ascii ? ansiz(c, at, n) : utf16(c, at, n / 2)); }

static uint32_t subkey(View f, uint32_t list, const std::string& name, int depth) {     // 0 if it is not there
    View l = cell(f, list);
    bool pairs = is(l, "lf") || is(l, "lh"), more = is(l, "ri");
    if ((!pairs && !more && !is(l, "li")) || depth > 3) return 0;
    for (size_t i = 0, step = pairs ? 8 : 4; i < l.u16(2) && l.has(4 + i * step, 4); i++) {
        uint32_t at = l.u32(4 + i * step);
        if (more) { if (uint32_t r = subkey(f, at, name, depth + 1)) return r; continue; }
        View k = cell(f, at);
        if (is(k, "nk") && nameAt(k, 76, k.u16(72), k.u16(2) & 0x20) == name) return at;
    }
    return 0;
}

bool isHive(View f) { return f.has(0, BASE) && f.u32(0) == 0x66676572 && is(cell(f, f.u32(36)), "nk"); }      // "regf"
bool hiveNumber(View f, const std::string& path, const std::string& name, uint32_t& out) {
    if (!isHive(f)) return false;
    uint32_t at = f.u32(36);
    for (size_t s = 0, e; s < path.size(); s = e + 1) {
        e = path.find('\\', s); if (e == std::string::npos) e = path.size();
        View k = cell(f, at);
        at = is(k, "nk") ? subkey(f, k.u32(28), lower(path.substr(s, e - s)), 0) : 0;
        if (!at) return false;
    }
    View k = cell(f, at), values = cell(f, k.u32(40));
    for (size_t i = 0; i < k.u32(36) && values.has(i * 4, 4); i++) {
        View v = cell(f, values.u32(i * 4));
        if (!is(v, "vk") || v.u32(12) != 4 || v.u32(4) != 0x80000004 || nameAt(v, 20, v.u16(2), v.u16(16) & 1) != lower(name)) continue;    // 4 = a number, kept in the record itself
        out = v.u32(8);
        return true;
    }
    return false;
}

}

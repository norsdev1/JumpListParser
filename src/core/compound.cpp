#include "compound.hpp"
#include <algorithm>

namespace jl {

static const uint32_t FREE = 0xFFFFFFFF, LAST = 0xFFFFFFFA;          // values from LAST on are markers, not sectors

// Follows a chain of sectors. A chain that loops or leaves the file is cut off there.
template <class Read> static bool follow(const std::vector<uint32_t>& table, uint32_t at, size_t max, Read read) {
    for (size_t steps = 0; at < LAST; steps++) {
        if (steps >= max || !read(at)) return false;
        if (at >= table.size()) return false;
        at = table[at];
    }
    return true;
}

bool Compound::open(View f, std::string& err) {
    streams.clear(); unused.clear();
    if (f.n < 512 || f.u64(0) != 0xE11AB1A1E011CFD0ULL) { err = f.n ? "Not a jump list file" : "The file is empty"; return false; }
    uint16_t shift = f.u16(30), miniShift = f.u16(32);
    if ((shift != 9 && shift != 12) || miniShift != 6) { err = "The file is damaged (sector size)"; return false; }
    const size_t sec = size_t(1) << shift, mini = 64, cutoff = f.u32(56), perSec = sec / 4;
    const size_t count = (f.n - 1) / sec;                            // sector 0 starts after the header sector; the last one can be shorter
    auto sector = [&](uint32_t i) { return f.sub((size_t(i) + 1) * sec, sec); };

    // where the allocation table is: 109 entries in the header, the rest in a chain of sectors
    std::vector<uint32_t> fatAt, fat, miniFat;
    for (int i = 0; i < 109; i++) if (f.u32(76 + i * 4) < LAST) fatAt.push_back(f.u32(76 + i * 4));
    uint32_t next = f.u32(68);
    for (size_t n = 0; next < LAST && n < count; n++) {
        View s = sector(next);
        if (s.n < sec) break;
        for (size_t i = 0; i + 1 < perSec; i++) if (s.u32(i * 4) < LAST) fatAt.push_back(s.u32(i * 4));
        next = s.u32(sec - 4);
    }
    if (fatAt.size() > count) fatAt.resize(count);
    for (uint32_t a : fatAt) { View s = sector(a); for (size_t i = 0; i < perSec; i++) fat.push_back(s.has(i * 4, 4) ? s.u32(i * 4) : FREE); }
    if (fat.size() > count) fat.resize(count);

    Bytes dir, miniStream;
    auto append = [&](Bytes& to) { return [&](uint32_t i) { View s = sector(i); to.insert(to.end(), s.p, s.p + s.n); return s.n > 0; }; };
    follow(fat, f.u32(48), count, append(dir));
    follow(fat, f.u32(60), count, [&](uint32_t i) { View s = sector(i); for (size_t k = 0; k < s.n / 4; k++) miniFat.push_back(s.u32(k * 4)); return s.n > 0; });
    View d(dir);
    if (d.n < 128 || d.u8(66) != 5) { err = "The file is damaged (no directory)"; return false; }
    follow(fat, d.u32(116), count, append(miniStream));

    for (size_t at = 128; at + 128 <= d.n; at += 128) {
        View e = d.sub(at, 128);
        if (e.u8(66) != 2) continue;                                 // 2 = stream
        Stream s;
        s.name = utf16(e, 0, std::min<size_t>(e.u16(64) / 2, 32));
        uint64_t size = shift == 9 ? e.u32(120) : e.u64(120);        // small sectors: the upper half can be garbage
        uint32_t start = e.u32(116);
        bool whole = true;
        if (size && size < cutoff) {
            whole = follow(miniFat, start, miniStream.size() / mini + 1, [&](uint32_t i) {
                View m = View(miniStream).sub(size_t(i) * mini, mini);
                s.data.insert(s.data.end(), m.p, m.p + m.n);
                return m.n == mini;
            });
        } else if (size) whole = follow(fat, start, count, append(s.data));
        s.cut = !whole || s.data.size() < size;
        if (s.data.size() > size) s.data.resize(size_t(size));
        streams.push_back(std::move(s));
    }

    auto runs = [&](const std::vector<uint32_t>& table, size_t total, auto get, size_t unit) {
        Bytes run;
        for (size_t i = 0; i <= total; i++) {
            View s = i < total && (i >= table.size() || table[i] == FREE) ? get(i) : View();
            if (s.n) run.insert(run.end(), s.p, s.p + s.n);
            if (s.n < unit && !run.empty()) { unused.push_back(std::move(run)); run.clear(); }
        }
    };
    runs(fat, count, [&](size_t i) { return sector(uint32_t(i)); }, sec);
    runs(miniFat, miniStream.size() / mini, [&](size_t i) { return View(miniStream).sub(i * mini, mini); }, mini);
    return true;
}

}

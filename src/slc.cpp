#include "slc.hpp"
#include <cstring>

namespace moz::slc {
    namespace {
        constexpr std::size_t MAX_EVENTS = 2000000;

        // little endian integer of 1 to 8 bytes
        bool get(std::istream& in, std::uint64_t& v, int bytes) {
            v = 0;
            return static_cast<bool>(in.read(reinterpret_cast<char*>(&v), bytes));
        }
        bool number(std::istream& in, double& v) {
            return static_cast<bool>(in.read(reinterpret_cast<char*>(&v), 8));
        }

        // one packed input of a version 3 section
        void input(Macro& out, std::uint64_t& frame, std::uint64_t state) {
            frame += state >> 4;
            int button = (state >> 2) & 3;
            bool second = state & 2;
            if (button == 0) {  // swift click: press and release on one frame
                out.events.push_back({ frame, 1, true, second });
                out.events.push_back({ frame, 1, false, second });
            } else out.events.push_back({ frame, button, static_cast<bool>(state & 1), second });
        }

        bool actions(std::istream& in, Macro& out) {
            std::uint64_t count = 0, frame = 0, done = 0;
            if (!get(in, count, 8) || count > MAX_EVENTS) return false;
            while (done < count) {
                std::uint64_t head = 0;
                if (!get(in, head, 2)) return false;
                int type = static_cast<int>(head >> 14);
                if (type == 2) {  // restart, death, tps, bugpoint
                    int special = (head >> 10) & 15;
                    std::uint64_t delta = 0, seed = 0;
                    if (!get(in, delta, 1 << ((head >> 8) & 3))) return false;
                    frame += delta;
                    if (special <= 2 && !get(in, seed, 8)) return false;
                    double tps = 0;
                    // a macro that changes TPS halfway cannot be replayed here
                    if (special == 3 && (!number(in, tps) || tps != out.tps)) return false;
                    done++;
                    continue;
                }
                if (type == 3) return false;
                int bytes = 1 << ((head >> 12) & 3);
                std::uint64_t length = 1ull << ((head >> 8) & 15);
                std::uint64_t repeats = type == 1 ? 1ull << ((head >> 3) & 31) : 1;
                std::vector<std::uint64_t> states(length);
                for (auto& s : states) if (!get(in, s, bytes)) return false;
                for (std::uint64_t r = 0; r < repeats; r++)
                    for (auto s : states) {
                        std::size_t before = out.events.size();
                        input(out, frame, s);
                        done += out.events.size() - before;
                        if (out.events.size() > MAX_EVENTS) return false;
                    }
            }
            return done == count;
        }

        bool version3(std::istream& in, Macro& out) {
            char rest[4];
            std::uint64_t metaSize = 0;
            if (!in.read(rest, 4) || std::memcmp(rest, "RPLY", 4) || !get(in, metaSize, 2) || metaSize != 64) return false;
            if (!number(in, out.tps)) return false;
            in.ignore(56);
            // atoms: id, size, data; only the action atom matters
            while (in.peek() != 0xCC) {
                std::uint64_t id = 0, size = 0;
                if (!get(in, id, 4) || !get(in, size, 8)) return false;
                size &= ~(0xFFull << 56);
                if (id == 1) return actions(in, out);
                if (size > (1ull << 30) || !in.ignore(static_cast<std::streamsize>(size))) return false;
            }
            return false;
        }

        bool version2(std::istream& in, Macro& out) {
            std::uint64_t meta = 0, length = 0, blobs = 0;
            if (!number(in, out.tps) || !get(in, meta, 8) || meta > 4096) return false;
            in.ignore(static_cast<std::streamsize>(meta));
            if (!get(in, length, 8) || !get(in, blobs, 8) || length > MAX_EVENTS || blobs > length) return false;
            struct Blob { std::uint64_t bytes, start, length; };
            std::vector<Blob> list(blobs);
            for (auto& b : list)
                if (!get(in, b.bytes, 8) || !get(in, b.start, 8) || !get(in, b.length, 8)
                    || b.bytes < 1 || b.bytes > 8 || b.length > length) return false;
            std::uint64_t frame = 0, done = 0;
            for (auto& b : list)
                for (std::uint64_t i = 0; i < b.length; i++) {
                    std::uint64_t state = 0;
                    if (++done > length || !get(in, state, static_cast<int>(b.bytes))) return false;
                    frame += state >> 5;
                    int button = (state >> 2) & 7;
                    if (button == 7) {
                        double tps = 0;
                        if (!number(in, tps) || tps != out.tps) return false;
                    } else if (button >= 1 && button <= 3)
                        out.events.push_back({ frame, button, static_cast<bool>(state & 1), static_cast<bool>(state & 2) });
                }
            return done == length;
        }
    }

    bool read(std::istream& in, Macro& out) {
        char magic[4];
        if (!in.read(magic, 4)) return false;
        bool ok = !std::memcmp(magic, "SLC3", 4) ? version3(in, out)
            : !std::memcmp(magic, "SILL", 4) && version2(in, out);
        return ok && out.tps > 0 && !out.events.empty();
    }
}

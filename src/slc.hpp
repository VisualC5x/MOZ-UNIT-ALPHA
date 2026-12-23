#pragma once
#include <cstdint>
#include <istream>
#include <vector>

// minimal reader for Silicate macros (.slc, version 2 and 3), player inputs only
namespace moz::slc {
    struct Event { std::uint64_t frame; int button; bool down; bool second; };
    struct Macro { double tps = 240.0; std::vector<Event> events; };
    bool read(std::istream& in, Macro& out);
}

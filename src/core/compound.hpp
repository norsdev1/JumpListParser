// Reader for compound files (OLE storage), the container of the automatic jump lists.
#pragma once
#include "bytes.hpp"

namespace jl {

struct Stream { std::string name; Bytes data; bool cut = false; };   // cut: part of it could not be read
struct Compound {
    std::vector<Stream> streams;
    std::vector<Bytes> unused;       // runs of free sectors: they can still hold deleted data
    bool open(View file, std::string& err);
};

}

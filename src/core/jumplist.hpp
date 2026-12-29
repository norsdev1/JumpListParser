// Jump lists: *.automaticDestinations-ms (files Windows recorded) and *.customDestinations-ms (lists an app made itself).
#pragma once
#include "shortcut.hpp"
#include <map>

namespace jl {

struct Entry {
    bool custom = false;
    uint32_t number = 0; int position = 0;      // entry id; place in the list, 1 = newest
    uint64_t opened = 0;                        // last time it was opened with the app (FILETIME), 0 if not recorded
    std::string path, recordedPath;             // best path; the path as the list has it, if that one differs
    std::string host, category;                 // PC name; group in a custom list
    Guid fileId, birthFileId, volumeId;
    bool hasShortcut = false; Shortcut link;
    std::string recovered;                      // not empty: deleted from the list, and how it was found
};
struct List {
    bool custom = false;
    uint64_t appId = 0;
    uint32_t version = 0, count = 0, lastNumber = 0;
    std::vector<Entry> entries;
    std::vector<std::string> notes;             // damaged parts
    std::string error;                          // not empty: the file could not be read
};
bool isJumpListName(const std::string& fileName, bool& custom, uint64_t& appId);
List readList(View file, bool custom);          // the caller fills in appId

// An app id is a hash of the app's model id or path.
uint64_t appIdOf(const std::string& modelIdOrPath);
class AppNames {
public:
    AppNames();                                 // starts with well known apps
    void add(const std::string& modelIdOrPath, const std::string& name = "");     // adds a path in all the forms Windows uses
    void set(uint64_t id, const std::string& name) { names.insert({ id, name }); }
    std::string find(uint64_t id) const { auto i = names.find(id); return i == names.end() ? "" : i->second; }
    std::vector<std::pair<std::string, std::string>> folders;                     // known folder id -> path on this PC
private:
    std::map<uint64_t, std::string> names;
};
std::string prettyName(const std::string& modelIdOrPath);

}

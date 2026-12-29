// Reader for shortcuts (LNK data). Every entry of a jump list is one.
#pragma once
#include "bytes.hpp"
#include <utility>

namespace jl {

struct Shortcut {
    uint32_t flags = 0, attributes = 0, size = 0, show = 1; uint16_t hotKey = 0;
    uint64_t created = 0, accessed = 0, modified = 0;       // of the target, when the shortcut was written (FILETIME)
    std::string description, relative, workDir, args, icon;
    bool hasVolume = false; uint32_t driveType = 0, serial = 0; std::string label;
    std::string local, share, shareDrive;                   // path on this PC; network path; its drive letter
    std::string shellPath; bool guessed = false;            // path put together from the shell items; guessed: not written the way Windows does it
    uint64_t fileRecord = 0; uint16_t fileSequence = 0;     // record of the target in the drive's file table (MFT)
    std::string environment;                                // path with %variables%
    std::string machine; Guid volumeId, fileId, birthFileId;   // link tracking data
    std::string appModelId, title, url;
    std::vector<std::pair<std::string, std::string>> properties;              // other stored values
    size_t length = 0;                                      // how many bytes the shortcut takes

    std::string path() const;                               // the best path there is
};
bool isShortcut(View v);                                    // starts with a shortcut header
bool readShortcut(View v, Shortcut& out);
const char* driveTypeName(uint32_t t);
std::string attributeText(uint32_t a);
std::string folderName(const std::string& guid);            // name of a shell folder id such as {20D04FE0-...}, empty if unknown
std::string namePath(const std::string& path);              // shell folder ids in a path replaced by their names

}

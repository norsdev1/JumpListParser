// Windows side: reading this PC's jump lists or copied files, names of the apps, checks of the files on disk.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#include "../core/jumplist.hpp"

std::wstring widen(const std::string& s);
std::string narrow(const std::wstring& s);

// acquire.cpp
struct Profile { std::wstring user, sid, home, recent; bool loaded = false; };   // loaded: the user's registry is open, so the user is logged on
std::vector<Profile> profiles();
bool readUserHive(const Profile& p, jl::Bytes& out);                 // the registry file of a user who is not logged on
struct ListFile {
    jl::List list;
    std::wstring file, user, app;             // app: its name, or the app id if nothing is known about it
    uint64_t created = 0, written = 0;
    bool readOnly = false;
};
struct Loaded { std::vector<ListFile> lists; std::vector<std::wstring> notes; std::wstring error; };
Loaded loadPC();
Loaded loadPath(const std::wstring& path);    // a jump list file, a folder with them, or a .zip
std::wstring shellFolderName(const std::wstring& id);   // {...} to its name, empty if this PC does not know it
std::wstring resourceText(const std::wstring& s);   // "@file,-id" to the text it stands for

// disk.cpp
enum class State { None, Checking, OnDisk, Modified, NotOnDisk, NoDrive, Network };   // None: not a file, or a list of another PC
struct FileCheck { State state = State::None; uint64_t lastModified = 0; };
bool isProgram(const std::wstring& path);
FileCheck checkFile(const std::wstring& path, const jl::Entry& recorded);

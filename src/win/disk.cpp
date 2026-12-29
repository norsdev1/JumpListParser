#include "win.hpp"

bool isProgram(const std::wstring& path) {
    static const wchar_t* ext[] = { L".exe", L".dll", L".sys", L".scr", L".com", L".msi", L".ocx", L".cpl", L".asi", L".bat", L".cmd", L".ps1", L".vbs", L".js", L".jar", L".py", L".ahk", L".lua", L".reg", L".hta" };
    size_t dot = path.find_last_of(L".\\/");
    if (dot == std::wstring::npos) return false;
    for (auto e : ext) if (_wcsicmp(path.c_str() + dot, e) == 0) return true;
    return false;
}
FileCheck checkFile(const std::wstring& given, const jl::Entry& rec) {
    FileCheck fc;
    std::wstring path = given;
    if (path.compare(0, 2, L"\\\\") == 0) { fc.state = State::Network; return fc; }     // never connect to another PC
    if (path.size() < 3 || path[1] != L':' || path[2] != L'\\') return fc;               // a web address or a shell folder
    const wchar_t root[] = { path[0], L':', L'\\', 0 };
    UINT type = GetDriveTypeW(root);
    if (type == DRIVE_REMOTE || (type == DRIVE_NO_ROOT_DIR && (rec.link.driveType == DRIVE_REMOTE || !rec.link.share.empty()))) { fc.state = State::Network; return fc; }
    if (path.size() >= MAX_PATH) path = L"\\\\?\\" + path;
    WIN32_FILE_ATTRIBUTE_DATA ad = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &ad)) {
        DWORD e = GetLastError(), serial = 0;
        if (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION) { fc.state = State::OnDisk; return fc; }
        bool there = GetVolumeInformationW(root, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0);
        wchar_t win[MAX_PATH] = L"C:"; GetWindowsDirectoryW(win, MAX_PATH);
        bool system = towupper(win[0]) == towupper(root[0]);                                // its serial changes with a reinstall
        // the letter of any other drive can belong to another one now
        fc.state = !there || (!system && rec.link.hasVolume && rec.link.serial && rec.link.serial != serial) ? State::NoDrive : State::NotOnDisk;
        return fc;
    }
    fc.state = State::OnDisk;
    fc.lastModified = uint64_t(ad.ftLastWriteTime.dwHighDateTime) << 32 | ad.ftLastWriteTime.dwLowDateTime;
    if ((ad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !isProgram(path)) return fc;
    if (rec.link.modified) {                                                               // FAT drives keep times in steps of 2 seconds
        uint64_t a = fc.lastModified, b = rec.link.modified, diff = a > b ? a - b : b - a;
        if (rec.link.size != ad.nFileSizeLow || diff > 20000000) fc.state = State::Modified;
    }
    return fc;
}

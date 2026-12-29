# JumpListParser

**English** · [Türkçe](README.tr.md)

JumpListParser shows the files, folders and tasks in the jump lists of Windows: what was opened, with which app and when, even if the file is deleted now. It is made for manual PC checks in FiveM and other games.

made by Nors

## Use
Run `build\JumpListParser.exe`. Windows asks for administrator rights, because it reads the lists of every user. It needs Windows 10 or 11, 64-bit, and nothing else. It only reads: it never opens, changes or deletes a file in the lists.

## What it shows
- **Last Opened**: the last time that app opened the file. Lists an app makes itself have no times.
- **Application**: the app the list belongs to. Windows only stores a number (App ID); the name is found by comparing it with the apps on the PC. If only the number is shown, nothing on the PC tells which app it was, for example because it was deleted.
- **Status**: On disk, Modified (a program that changed after it was opened), Not on disk, No drive (the drive is not connected now) or Network (not checked).
- **Path**: where the file was, with its arguments.
- **Details** (right-click an entry, then **Show details**): everything else in the entry, such as the size and dates when it was opened, the drive with its name and serial number, network path, name and network address of the PC, and the list file.

An orange name is an entry that was deleted from its list and recovered.

## Filters
Filters that are on combine: **Programs** + **Not on disk** shows deleted programs.

| Filter | Shows |
|---|---|
| Not on disk | Files deleted, moved, renamed or on a drive that is not connected |
| On disk | Files and folders still at their path |
| Programs | Programs and scripts (`.exe`, `.dll`, `.bat`, `.ps1`, `.lua`, `.ahk` ...) |
| USB drive | Files opened from a USB stick or memory card. Most USB hard disks count as fixed drives and are not included |
| Since logon | Files opened since the user's last logon |
| Recovered | Entries deleted from a list that could be recovered. They have no time. Windows also removes old entries by itself |
| Custom lists | Lists made by the apps: their tasks and own recent items |

The search box looks in all values of an entry.

## JumpList Bypass
The **JumpList Bypass** button looks for signs that the jump lists were deleted, emptied or kept from recording:

| Check | Looks at |
|---|---|
| Jump lists deleted | Deleted or renamed lists in the change journal. Several at once is a FAIL |
| Journal reset | Was the change journal deleted and made again, or made smaller? Made again since the PC started is a FAIL |
| Folder missing or made again | The folder of the lists, for every user |
| Recording turned off | The "recently opened items" setting and the policies that stop recording, for every user, also those who are not logged on |
| Lists emptied | Lists that had entries before and have none now |
| Files made read-only | Lists Windows cannot write to |
| Damaged lists | Empty or damaged files |
| Record history | Very few entries, or list files much newer than Windows |
| Recording stopped | No new entry in the last 7 days |

FAIL is a clear sign, WARN means "look closer". Cleaning and tweak programs also cause some of these, so none of them is proof by itself.

## Controls
- Click a column header to sort, drag the line between two headers to resize a column.
- Right-click an entry to show or copy its details, or to open its folder, its properties or the folder of the list. Double-click also opens the folder.
- Drop a jump list file, a folder or a `.zip` on the window to read copied lists. `JumpListParser.exe <path>` does the same. **Back to this PC** returns. Copied files are not compared with this PC's disk.
- Keys: F5 refresh · Ctrl+F search · Ctrl+C copy the selected entry · Enter details · arrows, PgUp, PgDn, Home, End move · Esc close.

If it ever stops unexpectedly, it writes `JumpListParser-error.txt` next to the exe.

## Build
It uses no third-party libraries, only Windows itself. With MinGW-w64, run `build.bat` (Windows) or `./build_mingw.sh` (Linux).

- `src/core`: the list files, shortcuts, recovery and App IDs. `tests/selftest.cpp` checks it.
- `src/win`: reading the PC, app names, files on disk, the bypass checks and the window.

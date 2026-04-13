# wloc

`wloc` is a Windows 11-native `locate` and `updatedb` style toolchain written in modern C++20.

It ships with two command-line tools:

- `wloc.exe` for fast path lookup against a local index
- `wupdatedb.exe` for building and refreshing that index

## Features

- Windows 11-focused implementation using standard C++ and Win32 APIs
- Compact binary database with memory-mapped reads
- Case-insensitive substring search by default
- Parallel filesystem scanning
- Smart incremental reuse of unchanged directory subtrees
- Safe built-in skips for problematic system entries such as `pagefile.sys`, `hiberfil.sys`, `$Recycle.Bin`, and `System Volume Information`
- Unicode path handling end to end

## Build

Requirements:

- Windows 11
- CMake 3.20+
- A C++20 compiler

Build commands:

```powershell
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Usage

Build or refresh the index:

```powershell
.\build\wupdatedb.exe --root "C:\Users\YourName\Documents" --verbose
```

Search the index:

```powershell
.\build\wloc.exe report
.\build\wloc.exe --count report
.\build\wloc.exe --limit 20 report
.\build\wloc.exe --path "C:\Users\YourName\Documents" report
```

Show help:

```powershell
.\build\wloc.exe --help
.\build\wupdatedb.exe --help
```

## Index Storage

By default, the project stores its database here:

```text
%LOCALAPPDATA%\wloc\index.db
```

The smart directory reuse state is stored alongside it:

```text
%LOCALAPPDATA%\wloc\index.db.state
```

## Status

The current implementation is production-minded but still early-stage. The indexer is safe and read-only against the filesystem, but the fastest future upgrade path is NTFS-specific change tracking such as the USN journal.

## License

MIT

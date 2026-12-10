# Building the academic source submission

The source archive is an independent CMake project. Run these commands in the extracted source root, the directory containing `CMakeLists.txt`.

## Development prerequisites

- Windows x64 and an MSYS2 **UCRT64** GCC toolchain. This release was built with GCC 16.2.0-7, CMake 4.5.1, and Ninja 1.13.2. Keep the matching UCRT64 binary directory on PATH during development.
- Git and access to the pinned FTXUI repository on the initial configure. CMake fetches commit `f921fad208912747c17d129a8ef75ec7624b6eec` and applies the source archive's Windows mouse patch. After FTXUI is fetched, it is cached in the build directory.
- SQLite development headers and libraries version **3.54.1** and libsodium development headers and libraries version **1.0.22**. CMake finds SQLite directly and checks libsodium through pkg-config.

The MSYS2 UCRT64 package names are `mingw-w64-ucrt-x86_64-gcc`, `mingw-w64-ucrt-x86_64-cmake`, `mingw-w64-ucrt-x86_64-ninja`, `mingw-w64-ucrt-x86_64-pkgconf`, `mingw-w64-ucrt-x86_64-sqlite`, and `mingw-w64-ucrt-x86_64-libsodium`. Install or select the matching versions in a UCRT64 development environment. Package metadata identifies the SQLite and libsodium versions from the portable release as `3.54.1-2` and `1.0.22-3`.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 5
ctest --test-dir build --output-on-failure
.\build\booktimer-console.exe --setup-provider
```

For both ZIPs and checksums, run `powershell -NoProfile -ExecutionPolicy Bypass -File .\packaging\Package-Console.ps1`. The package script checks the reviewed UCRT64 package revisions and the executable's exact PE import set. From the combined BookTimer repository, use the same command with `.\console\packaging\Package-Console.ps1`. The release outputs are under `build/c3/release-01/` within the Console Edition project. Pass a fresh `-ReleaseName` to make another set of archives.

## Why the project has several C++ files

`main.cpp` contains the entry point. Screens, animation, date calculation, and database operations each have their own source files. For example, `schedule.hpp` declares `preview()` and the `Preview` result type. `schedule.cpp` implements `preview()`. `student.cpp` includes the declarations and calls the function.

GCC compiles each `.cpp` translation unit separately. A declaration in a header tells a translation unit which names, types, and parameter lists it can use. The compiler produces object files. The linker resolves references between those objects and the required libraries, then writes a Windows executable with a program entry point.

C++20 provides the date, threading, filesystem, and data type facilities. FTXUI supplies terminal drawing and input, SQLite supplies storage, and libsodium supplies password hashing and random bytes. They are external libraries. The application renders into a terminal and reads terminal keyboard and mouse events. GCC and CMake are needed for this development build. The extracted portable package has the runtime files its executable needs.

The project uses its CMake build and multiple translation units. A single independent `.cpp` cannot reproduce the application.

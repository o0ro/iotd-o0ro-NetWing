#!/bin/sh
# Builds netwing.dll without the Windows SDK (clang + lld-link, import libs from .def files)
set -e
cd "$(dirname "$0")"
export PATH="/c/Program Files/LLVM/bin:$PATH"
mkdir -p out
printf 'LIBRARY kernel32.dll\nEXPORTS\nLoadLibraryA@4\nGetProcAddress@8\nGetSystemDirectoryA@8\nGetModuleFileNameA@12\nGetModuleHandleExA@12
GetModuleHandleA@4\nVirtualProtect@16
VirtualQuery@12
OpenThread@12
GetLocalTime@4
CreateDirectoryA@8
WritePrivateProfileStringA@16\nCreateFileA@28\nWriteFile@20\nFlushFileBuffers@4\nCloseHandle@4\nGetPrivateProfileIntA@16\nCreateThread@24\nSleep@4\nGetTickCount@0\nSuspendThread@4\nResumeThread@4\nGetThreadContext@8\nGetCurrentThread@0\nGetCurrentProcess@0\nDuplicateHandle@28\nInitializeCriticalSection@4\nEnterCriticalSection@4\nLeaveCriticalSection@4\nDisableThreadLibraryCalls@4\nGetCurrentThreadId@0\n' > out/kernel32.def
printf 'LIBRARY user32.dll\nEXPORTS\nwsprintfA\nGetAsyncKeyState@4\n' > out/user32.def
llvm-dlltool -m i386 -k -d out/kernel32.def -l out/kernel32.lib
llvm-dlltool -m i386 -k -d out/user32.def -l out/user32.lib
# The EXE imports MSVFW32.dll by ordinal 2 only -> export our forwarder as ordinal 2
printf 'LIBRARY netwing.dll
EXPORTS
nw_msvfw_ord2 @2 NONAME
' > out/netwing.def
clang --target=i686-pc-windows-msvc -O2 -ffreestanding -fno-stack-protector -mno-stack-arg-probe -fno-builtin \
      -Wall -Wno-unused-parameter -c netwing.c -o out/netwing.obj
lld-link -dll -entry:DllMain -nodefaultlib -subsystem:windows -machine:x86 -safeseh:no -dynamicbase -nxcompat \
      -def:out/netwing.def out/netwing.obj out/kernel32.lib out/user32.lib -out:out/netwing.dll
echo OK

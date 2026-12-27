// Hedef sürece LoadLibraryW ile DLL yükler.
//
//   inject <dll> [süreç]      süreç verilmezse hl.exe
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>

static DWORD find_pid(const wchar_t* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{ sizeof(pe) };
    DWORD pid = 0;
    if (Process32FirstW(snap, &pe)) do {
        if (_wcsicmp(pe.szExeFile, exe) == 0) { pid = pe.th32ProcessID; break; }
    } while (Process32NextW(snap, &pe));
    CloseHandle(snap);
    return pid;
}

static int fail(const char* what) {
    printf("%s failed: %lu\n", what, GetLastError());
    return 1;
}

// Yol baştan sona UTF-16: ASCII dışı klasör adları sistemin kod sayfasında
// karşılığı olmasa da bozulmaz.
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { printf("usage: inject <dll_path> [process.exe]\n"); return 1; }

    // Oyunun çalışma klasörü farklıdır, göreli yol orada bulunmaz.
    wchar_t dll[4096];
    const DWORD len = GetFullPathNameW(argv[1], ARRAYSIZE(dll), dll, nullptr);
    if (!len || len >= ARRAYSIZE(dll) ||
        GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES) {
        printf("dll not found\n");
        return 1;
    }

    const wchar_t* proc = (argc >= 3) ? argv[2] : L"hl.exe";
    const DWORD pid = find_pid(proc);
    if (!pid) { printf("%ls not running\n", proc); return 1; }
    printf("%ls pid = %lu\n", proc, pid);

    HANDLE p = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                           PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                           FALSE, pid);
    if (!p) return fail("OpenProcess");

    const SIZE_T n = (len + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p, nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) { const int r = fail("VirtualAllocEx"); CloseHandle(p); return r; }

    HANDLE t = nullptr;
    const char* step = "WriteProcessMemory";
    if (WriteProcessMemory(p, mem, dll, n, nullptr)) {
        step = "CreateRemoteThread";
        auto ll = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
        t = CreateRemoteThread(p, nullptr, 0, ll, mem, 0, nullptr);
    }
    if (!t) {
        const int r = fail(step);
        VirtualFreeEx(p, mem, 0, MEM_RELEASE);
        CloseHandle(p);
        return r;
    }

    DWORD hmod = 0;
    if (WaitForSingleObject(t, 10000) == WAIT_OBJECT_0) {
        GetExitCodeThread(t, &hmod);
        VirtualFreeEx(p, mem, 0, MEM_RELEASE);
        printf("LoadLibrary returned 0x%08lX\n", hmod);
    } else {
        // Bellek geri verilmez: oyundaki thread yolu hâlâ okuyor olabilir.
        printf("LoadLibrary timed out\n");
    }
    CloseHandle(t);
    CloseHandle(p);
    return hmod ? 0 : 1;
}

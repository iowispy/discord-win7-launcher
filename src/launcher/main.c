#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "resource.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comctl32.lib")

#ifndef BCM_SETSHIELD
#define BCM_SETSHIELD 0x160C
#endif

static const wchar_t *kDiscordFlags =
    L"--no-sandbox --in-process-gpu --disable-gpu-compositing --disable-features=SkiaGraphite";

static const BYTE kIidAudioClient2[16] = {
    0xCD, 0x78, 0x67, 0x72, 0x0A, 0xF6, 0xDA, 0x4E,
    0x82, 0xDE, 0xE4, 0x76, 0x10, 0xCD, 0x78, 0xAA
};
static const BYTE kIidAudioClient1[16] = {
    0x4C, 0xAD, 0xB9, 0x1C, 0xFA, 0xDB, 0x32, 0x4C,
    0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2
};
static const BYTE kSetClientPropsPrologue[17] = {
    0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x09, 0x48,
    0x8B, 0x01, 0x48, 0x8B, 0x80, 0x80, 0x00, 0x00, 0x00
};
static const BYTE kSetClientPropsPatch[5] = { 0x31, 0xC0, 0x31, 0xD2, 0xC3 };
static const BYTE kStreamFlagsPattern[8]  = { 0xC7, 0x44, 0x24, 0x30, 0x00, 0x00, 0x04, 0x88 };

typedef struct {
    BOOL discordFound;
    wchar_t appDir[MAX_PATH];
    wchar_t discordExe[MAX_PATH];
    wchar_t kex64Dir[MAX_PATH];
    BOOL vxkexInstalled;
    BOOL kxBasePatched;
    BOOL kxDxPatched;
    BOOL ifeoEnabled;
    BOOL pePatched;
    BOOL localModulesReady;
    BOOL buildInfoPatched;
    BOOL kxGdiPresent;
    BOOL voiceNodeFound;
    BOOL voiceGdiPatched;
    BOOL voiceWasapiPatched;
    BOOL allReady;
    BOOL needAdmin;
} PatchStatus;

static HINSTANCE g_hInst = NULL;
static HWND g_hWnd = NULL;
static HFONT g_hFontTitle = NULL;
static HFONT g_hFontBody = NULL;
static HFONT g_hFontMono = NULL;
static HICON g_hIconBig = NULL;
static HICON g_hIconSmall = NULL;
static PatchStatus g_status;

static BOOL FileExistsW(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static BOOL DirExistsW(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
}

static const BYTE *LoadResourceBytes(UINT resId, DWORD *outSize) {
    HRSRC hRes = FindResourceW(g_hInst, MAKEINTRESOURCEW(resId), RT_RCDATA);
    HGLOBAL hMem;
    if (!hRes) return NULL;
    *outSize = SizeofResource(g_hInst, hRes);
    hMem = LoadResource(g_hInst, hRes);
    if (!hMem) return NULL;
    return (const BYTE *)LockResource(hMem);
}

static BYTE *ReadAllFileBytes(const wchar_t *path, DWORD *outSize) {
    HANDLE hFile = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER li;
    BYTE *buf;
    DWORD readBytes = 0;
    if (hFile == INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(hFile, &li) || li.QuadPart <= 0 || li.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(hFile);
        return NULL;
    }
    buf = (BYTE *)malloc((size_t)li.QuadPart + 1);
    if (!buf) {
        CloseHandle(hFile);
        return NULL;
    }
    if (!ReadFile(hFile, buf, (DWORD)li.QuadPart, &readBytes, NULL) || readBytes != (DWORD)li.QuadPart) {
        free(buf);
        CloseHandle(hFile);
        return NULL;
    }
    buf[readBytes] = 0;
    *outSize = readBytes;
    CloseHandle(hFile);
    return buf;
}

static BOOL WriteAllFileBytes(const wchar_t *path, const BYTE *data, DWORD size) {
    HANDLE hFile = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written = 0;
    BOOL ok;
    if (hFile == INVALID_HANDLE_VALUE) return FALSE;
    ok = WriteFile(hFile, data, size, &written, NULL) && (written == size);
    CloseHandle(hFile);
    return ok;
}

static BOOL FileMatchesResource(const wchar_t *path, UINT resId) {
    DWORD resSize = 0, fileSize = 0;
    const BYTE *resData = LoadResourceBytes(resId, &resSize);
    BYTE *fileData;
    BOOL match;
    if (!resData || resSize == 0) return FALSE;
    fileData = ReadAllFileBytes(path, &fileSize);
    if (!fileData) return FALSE;
    match = (fileSize == resSize && memcmp(fileData, resData, resSize) == 0);
    free(fileData);
    return match;
}

static const BYTE *FindBytes(const BYTE *hay, DWORD hayLen, const BYTE *needle, DWORD needleLen) {
    DWORD i;
    if (!hay || !needle || needleLen == 0 || hayLen < needleLen) return NULL;
    for (i = 0; i <= hayLen - needleLen; i++) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, needleLen) == 0) {
            return hay + i;
        }
    }
    return NULL;
}

static int CompareAppVersionDir(const wchar_t *a, const wchar_t *b) {
    int a1 = 0, a2 = 0, a3 = 0, b1 = 0, b2 = 0, b3 = 0;
    swscanf(a, L"app-%d.%d.%d", &a1, &a2, &a3);
    swscanf(b, L"app-%d.%d.%d", &b1, &b2, &b3);
    if (a1 != b1) return a1 - b1;
    if (a2 != b2) return a2 - b2;
    if (a3 != b3) return a3 - b3;
    return _wcsicmp(a, b);
}

static BOOL FindDiscordAppDir(wchar_t *outDir, wchar_t *outExe) {
    wchar_t localApp[MAX_PATH] = {0};
    wchar_t pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hFind;
    wchar_t bestName[MAX_PATH] = {0};

    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH) == 0) return FALSE;
    _snwprintf(pattern, MAX_PATH, L"%s\\Discord\\app-*", localApp);
    hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            wchar_t testExe[MAX_PATH];
            _snwprintf(testExe, MAX_PATH, L"%s\\Discord\\%s\\Discord.exe", localApp, fd.cFileName);
            if (FileExistsW(testExe)) {
                if (bestName[0] == 0 || CompareAppVersionDir(fd.cFileName, bestName) > 0) {
                    wcsncpy(bestName, fd.cFileName, MAX_PATH - 1);
                }
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    if (bestName[0] == 0) return FALSE;
    _snwprintf(outDir, MAX_PATH, L"%s\\Discord\\%s", localApp, bestName);
    _snwprintf(outExe, MAX_PATH, L"%s\\Discord.exe", outDir);
    return TRUE;
}

static void GetVxKex64Dir(wchar_t *outDir) {
    wchar_t progFiles[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"ProgramW6432", progFiles, MAX_PATH) == 0) {
        GetEnvironmentVariableW(L"ProgramFiles", progFiles, MAX_PATH);
    }
    _snwprintf(outDir, MAX_PATH, L"%s\\VxKex\\Kex64", progFiles);
}

static BOOL CheckIfeoVxKexEnabled(const wchar_t *discordExe) {
    HKEY hExe = NULL;
    DWORD useFilter = 0, cb = sizeof(useFilter), idx = 0;
    BOOL found = FALSE;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\Discord.exe",
        0, KEY_READ | KEY_WOW64_64KEY, &hExe) != ERROR_SUCCESS) {
        return FALSE;
    }
    if (RegQueryValueExW(hExe, L"UseFilter", NULL, NULL, (BYTE *)&useFilter, &cb) == ERROR_SUCCESS && useFilter != 0) {
        while (TRUE) {
            wchar_t subName[64];
            DWORD subLen = 64;
            HKEY hSub = NULL;
            if (RegEnumKeyExW(hExe, idx++, subName, &subLen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (RegOpenKeyExW(hExe, subName, 0, KEY_READ | KEY_WOW64_64KEY, &hSub) == ERROR_SUCCESS) {
                wchar_t filterPath[MAX_PATH] = {0};
                DWORD fcb = sizeof(filterPath);
                if (RegQueryValueExW(hSub, L"FilterFullPath", NULL, NULL, (BYTE *)filterPath, &fcb) == ERROR_SUCCESS &&
                    _wcsicmp(filterPath, discordExe) == 0) {
                    DWORD gflag = 0, gcb = sizeof(gflag);
                    DWORD disChild = 0, dcb = sizeof(disChild);
                    wchar_t vdlls[256] = {0};
                    DWORD vcb = sizeof(vdlls);
                    RegQueryValueExW(hSub, L"GlobalFlag", NULL, NULL, (BYTE *)&gflag, &gcb);
                    RegQueryValueExW(hSub, L"KEX_DisableForChild", NULL, NULL, (BYTE *)&disChild, &dcb);
                    RegQueryValueExW(hSub, L"VerifierDlls", NULL, NULL, (BYTE *)vdlls, &vcb);
                    if ((gflag & 0x100) && disChild == 0 && (wcsstr(vdlls, L"kexdll") || wcsstr(vdlls, L"KexDll") || wcsstr(vdlls, L"KEXDLL"))) {
                        found = TRUE;
                    }
                    RegCloseKey(hSub);
                    break;
                }
                RegCloseKey(hSub);
            }
        }
    }
    RegCloseKey(hExe);
    return found;
}

static BOOL SetIfeoVxKexEnabled(const wchar_t *discordExe) {
    HKEY hExe = NULL, hSub = NULL;
    DWORD useFilter = 1, idx = 0, gflag = 0x100, vflags = 0x80000000, winVer = 4, zero = 0;
    wchar_t chosenSub[64] = {0};
    int maxNum = -1;
    const wchar_t *vdlls = L"kexdll.dll";

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\Discord.exe",
        0, NULL, 0, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, NULL, &hExe, NULL) != ERROR_SUCCESS) {
        return FALSE;
    }
    RegSetValueExW(hExe, L"UseFilter", 0, REG_DWORD, (const BYTE *)&useFilter, sizeof(useFilter));

    while (TRUE) {
        wchar_t subName[64];
        DWORD subLen = 64;
        if (RegEnumKeyExW(hExe, idx++, subName, &subLen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        {
            int n = _wtoi(subName);
            if (n > maxNum) maxNum = n;
        }
        if (RegOpenKeyExW(hExe, subName, 0, KEY_READ | KEY_WOW64_64KEY, &hSub) == ERROR_SUCCESS) {
            wchar_t filterPath[MAX_PATH] = {0};
            DWORD fcb = sizeof(filterPath);
            if (RegQueryValueExW(hSub, L"FilterFullPath", NULL, NULL, (BYTE *)filterPath, &fcb) == ERROR_SUCCESS &&
                _wcsicmp(filterPath, discordExe) == 0) {
                wcsncpy(chosenSub, subName, 63);
                RegCloseKey(hSub);
                break;
            }
            RegCloseKey(hSub);
        }
    }

    if (chosenSub[0] == 0) {
        _snwprintf(chosenSub, 64, L"%d", maxNum + 1);
    }

    if (RegCreateKeyExW(hExe, chosenSub, 0, NULL, 0, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, NULL, &hSub, NULL) != ERROR_SUCCESS) {
        RegCloseKey(hExe);
        return FALSE;
    }

    RegSetValueExW(hSub, L"FilterFullPath", 0, REG_SZ, (const BYTE *)discordExe, (DWORD)((wcslen(discordExe) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hSub, L"GlobalFlag", 0, REG_DWORD, (const BYTE *)&gflag, sizeof(gflag));
    RegSetValueExW(hSub, L"VerifierFlags", 0, REG_DWORD, (const BYTE *)&vflags, sizeof(vflags));
    RegSetValueExW(hSub, L"VerifierDlls", 0, REG_SZ, (const BYTE *)vdlls, (DWORD)((wcslen(vdlls) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hSub, L"KEX_WinVerSpoof", 0, REG_DWORD, (const BYTE *)&winVer, sizeof(winVer));
    RegSetValueExW(hSub, L"KEX_DisableForChild", 0, REG_DWORD, (const BYTE *)&zero, sizeof(zero));
    RegSetValueExW(hSub, L"KEX_DisableAppSpecific", 0, REG_DWORD, (const BYTE *)&zero, sizeof(zero));
    RegSetValueExW(hSub, L"KEX_StrongVersionSpoof", 0, REG_DWORD, (const BYTE *)&zero, sizeof(zero));

    RegCloseKey(hSub);
    RegCloseKey(hExe);
    return TRUE;
}

static BOOL CheckPeHeaderWin7(const wchar_t *exePath) {
    HANDLE hFile = CreateFileW(exePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    BYTE hdr[4096];
    DWORD readBytes = 0;
    DWORD peOff;
    WORD osMaj, subMaj;
    if (hFile == INVALID_HANDLE_VALUE) return FALSE;
    if (!ReadFile(hFile, hdr, sizeof(hdr), &readBytes, NULL) || readBytes < 512) {
        CloseHandle(hFile);
        return FALSE;
    }
    CloseHandle(hFile);
    peOff = *(DWORD *)(hdr + 0x3C);
    if (peOff + 24 + 0x34 >= readBytes) return FALSE;
    osMaj  = *(WORD *)(hdr + peOff + 24 + 0x28);
    subMaj = *(WORD *)(hdr + peOff + 24 + 0x30);
    return (osMaj <= 6 && subMaj <= 6);
}

static BOOL PatchPeHeaderWin7(const wchar_t *exePath) {
    HANDLE hFile;
    BYTE hdr[4096];
    DWORD readBytes = 0, written = 0, peOff;
    WORD osMaj, subMaj;
    const BYTE ver61[4] = { 6, 0, 1, 0 };
    wchar_t bakPath[MAX_PATH];

    if (CheckPeHeaderWin7(exePath)) return TRUE;

    _snwprintf(bakPath, MAX_PATH, L"%s.bak", exePath);
    if (!FileExistsW(bakPath)) CopyFileW(exePath, bakPath, TRUE);

    hFile = CreateFileW(exePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return FALSE;
    if (!ReadFile(hFile, hdr, sizeof(hdr), &readBytes, NULL) || readBytes < 512) {
        CloseHandle(hFile);
        return FALSE;
    }
    peOff = *(DWORD *)(hdr + 0x3C);
    if (peOff + 24 + 0x34 >= readBytes) {
        CloseHandle(hFile);
        return FALSE;
    }
    osMaj  = *(WORD *)(hdr + peOff + 24 + 0x28);
    subMaj = *(WORD *)(hdr + peOff + 24 + 0x30);
    if (osMaj > 6 || subMaj > 6) {
        SetFilePointer(hFile, peOff + 24 + 0x28, NULL, FILE_BEGIN);
        WriteFile(hFile, ver61, 4, &written, NULL);
        SetFilePointer(hFile, peOff + 24 + 0x30, NULL, FILE_BEGIN);
        WriteFile(hFile, ver61, 4, &written, NULL);
        FlushFileBuffers(hFile);
    }
    CloseHandle(hFile);
    return TRUE;
}

static void KillProcessesByName(const wchar_t *procName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe;
    if (snap == INVALID_HANDLE_VALUE) return;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, procName) == 0) {
                HANDLE hp = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (hp) {
                    TerminateProcess(hp, 0);
                    CloseHandle(hp);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

static BOOL CopyDirRecursive(const wchar_t *srcDir, const wchar_t *dstDir) {
    wchar_t pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hFind;
    CreateDirectoryW(dstDir, NULL);
    _snwprintf(pattern, MAX_PATH, L"%s\\*", srcDir);
    hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        {
            wchar_t srcSub[MAX_PATH], dstSub[MAX_PATH];
            _snwprintf(srcSub, MAX_PATH, L"%s\\%s", srcDir, fd.cFileName);
            _snwprintf(dstSub, MAX_PATH, L"%s\\%s", dstDir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                CopyDirRecursive(srcSub, dstSub);
            } else {
                CopyFileW(srcSub, dstSub, FALSE);
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return TRUE;
}

static BOOL PrepareLocalModules(const wchar_t *appDir) {
    wchar_t lmDir[MAX_PATH], marker[MAX_PATH], modRoot[MAX_PATH], pattern[MAX_PATH];
    WIN32_FIND_DATAW fdM;
    HANDLE hFindM;

    _snwprintf(lmDir, MAX_PATH, L"%s\\local_modules", appDir);
    _snwprintf(marker, MAX_PATH, L"%s\\.copied_real", lmDir);
    if (FileExistsW(marker)) return TRUE;

    _snwprintf(modRoot, MAX_PATH, L"%s\\modules", appDir);
    if (!DirExistsW(modRoot)) return FALSE;

    CreateDirectoryW(lmDir, NULL);
    _snwprintf(pattern, MAX_PATH, L"%s\\*", modRoot);
    hFindM = FindFirstFileW(pattern, &fdM);
    if (hFindM == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if ((fdM.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fdM.cFileName[0] != L'.') {
            wchar_t subPat[MAX_PATH];
            WIN32_FIND_DATAW fdS;
            HANDLE hFindS;
            _snwprintf(subPat, MAX_PATH, L"%s\\%s\\*", modRoot, fdM.cFileName);
            hFindS = FindFirstFileW(subPat, &fdS);
            if (hFindS != INVALID_HANDLE_VALUE) {
                do {
                    if ((fdS.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fdS.cFileName[0] != L'.') {
                        wchar_t srcMod[MAX_PATH], dstMod[MAX_PATH];
                        _snwprintf(srcMod, MAX_PATH, L"%s\\%s\\%s", modRoot, fdM.cFileName, fdS.cFileName);
                        _snwprintf(dstMod, MAX_PATH, L"%s\\%s", lmDir, fdS.cFileName);
                        CopyDirRecursive(srcMod, dstMod);
                    }
                } while (FindNextFileW(hFindS, &fdS));
                FindClose(hFindS);
            }
        }
    } while (FindNextFileW(hFindM, &fdM));
    FindClose(hFindM);

    WriteAllFileBytes(marker, (const BYTE *)"ok\r\n", 4);
    return TRUE;
}

static BOOL CheckBuildInfo(const wchar_t *appDir) {
    wchar_t path[MAX_PATH];
    DWORD sz = 0;
    BYTE *data;
    BOOL ok = FALSE;
    _snwprintf(path, MAX_PATH, L"%s\\resources\\build_info.json", appDir);
    data = ReadAllFileBytes(path, &sz);
    if (data) {
        if (strstr((const char *)data, "\"disableUpdater\"") && strstr((const char *)data, "\"localModulesRoot\"")) {
            ok = TRUE;
        }
        free(data);
    }
    return ok;
}

static BOOL PatchBuildInfo(const wchar_t *appDir) {
    wchar_t path[MAX_PATH], lmDir[MAX_PATH];
    char lmUtf8[MAX_PATH * 3], lmEsc[MAX_PATH * 6];
    DWORD sz = 0;
    BYTE *data;
    char *brace;
    char outBuf[4096];
    int i, j = 0;

    if (CheckBuildInfo(appDir)) return TRUE;

    _snwprintf(path, MAX_PATH, L"%s\\resources\\build_info.json", appDir);
    _snwprintf(lmDir, MAX_PATH, L"%s\\local_modules", appDir);
    WideCharToMultiByte(CP_UTF8, 0, lmDir, -1, lmUtf8, sizeof(lmUtf8), NULL, NULL);
    for (i = 0; lmUtf8[i] && j < (int)sizeof(lmEsc) - 2; i++) {
        if (lmUtf8[i] == '\\') { lmEsc[j++] = '\\'; lmEsc[j++] = '\\'; }
        else lmEsc[j++] = lmUtf8[i];
    }
    lmEsc[j] = 0;

    data = ReadAllFileBytes(path, &sz);
    if (!data) return FALSE;

    brace = strrchr((char *)data, '}');
    if (!brace) { free(data); return FALSE; }
    *brace = 0;

    strncpy(outBuf, (const char *)data, sizeof(outBuf) - 1);
    outBuf[sizeof(outBuf) - 1] = 0;
    if (!strstr(outBuf, "\"disableUpdater\"")) {
        strncat(outBuf, ", \"disableUpdater\": true", sizeof(outBuf) - strlen(outBuf) - 1);
    }
    if (!strstr(outBuf, "\"localModulesRoot\"")) {
        char extra[MAX_PATH * 6 + 64];
        _snprintf(extra, sizeof(extra), ", \"localModulesRoot\": \"%s\"", lmEsc);
        strncat(outBuf, extra, sizeof(outBuf) - strlen(outBuf) - 1);
    }
    strncat(outBuf, " }\r\n", sizeof(outBuf) - strlen(outBuf) - 1);
    free(data);

    return WriteAllFileBytes(path, (const BYTE *)outBuf, (DWORD)strlen(outBuf));
}

static BOOL PatchVoiceNode(const wchar_t *appDir) {
    wchar_t vdir[MAX_PATH], vnode[MAX_PATH], bakPath[MAX_PATH], gdi1[MAX_PATH], gdi2[MAX_PATH];
    DWORD resSz = 0, sz = 0;
    const BYTE *gdiBytes = LoadResourceBytes(IDR_KXGDI_DLL, &resSz);
    BYTE *data;
    const BYTE *hit;
    BOOL changed = FALSE;

    if (!gdiBytes) return FALSE;
    _snwprintf(vdir, MAX_PATH, L"%s\\local_modules\\discord_voice", appDir);
    _snwprintf(vnode, MAX_PATH, L"%s\\discord_voice.node", vdir);
    if (!FileExistsW(vnode)) return FALSE;

    _snwprintf(gdi1, MAX_PATH, L"%s\\kxgdi.dll", vdir);
    _snwprintf(gdi2, MAX_PATH, L"%s\\kxgdi.dll", appDir);
    WriteAllFileBytes(gdi1, gdiBytes, resSz);
    WriteAllFileBytes(gdi2, gdiBytes, resSz);

    _snwprintf(bakPath, MAX_PATH, L"%s.bak", vnode);
    if (!FileExistsW(bakPath)) CopyFileW(vnode, bakPath, TRUE);

    data = ReadAllFileBytes(vnode, &sz);
    if (!data) return FALSE;

    /* 1. GDI32.dll -> kxgdi.dll */
    hit = FindBytes(data, sz, (const BYTE *)"GDI32.dll", 9);
    if (hit) {
        memcpy(data + (hit - data), "kxgdi.dll", 9);
        changed = TRUE;
    }

    /* 2. IID_IAudioClient2 -> IID_IAudioClient */
    hit = FindBytes(data, sz, kIidAudioClient2, 16);
    if (hit) {
        memcpy(data + (hit - data), kIidAudioClient1, 16);
        changed = TRUE;
    }

    /* 3. SetClientProperties -> Ok(()) */
    hit = FindBytes(data, sz, kSetClientPropsPrologue, 17);
    if (hit) {
        memcpy(data + (hit - data), kSetClientPropsPatch, 5);
        changed = TRUE;
    }

    /* 4. Strip AUTOCONVERTPCM | SRC_DEFAULT_QUALITY (0x88040000 -> 0x00040000) */
    {
        DWORD pos = 0;
        while (pos + 8 <= sz) {
            const BYTE *f = FindBytes(data + pos, sz - pos, kStreamFlagsPattern, 8);
            if (!f) break;
            data[(f - data) + 7] = 0x00;
            pos = (DWORD)((f - data) + 8);
            changed = TRUE;
        }
    }

    if (changed) {
        if (!WriteAllFileBytes(vnode, data, sz)) {
            free(data);
            return FALSE;
        }
    }
    free(data);
    return TRUE;
}

static void InspectStatus(PatchStatus *st) {
    wchar_t kxBasePath[MAX_PATH], kxDxPath[MAX_PATH], lmMarker[MAX_PATH], gdiPath[MAX_PATH], vnodePath[MAX_PATH];
    ZeroMemory(st, sizeof(*st));

    GetVxKex64Dir(st->kex64Dir);
    _snwprintf(kxBasePath, MAX_PATH, L"%s\\KxBase.dll", st->kex64Dir);
    _snwprintf(kxDxPath, MAX_PATH, L"%s\\KxDx.dll", st->kex64Dir);

    st->vxkexInstalled = FileExistsW(kxBasePath);
    if (st->vxkexInstalled) {
        st->kxBasePatched = FileMatchesResource(kxBasePath, IDR_KXBASE_DLL);
        st->kxDxPatched   = FileMatchesResource(kxDxPath, IDR_KXDX_DLL);
    }

    st->discordFound = FindDiscordAppDir(st->appDir, st->discordExe);
    if (st->discordFound) {
        st->ifeoEnabled = CheckIfeoVxKexEnabled(st->discordExe);
        st->pePatched   = CheckPeHeaderWin7(st->discordExe);

        _snwprintf(lmMarker, MAX_PATH, L"%s\\local_modules\\.copied_real", st->appDir);
        _snwprintf(vnodePath, MAX_PATH, L"%s\\local_modules\\discord_voice\\discord_voice.node", st->appDir);
        st->localModulesReady = FileExistsW(lmMarker) || FileExistsW(vnodePath);
        st->buildInfoPatched  = CheckBuildInfo(st->appDir);

        _snwprintf(gdiPath, MAX_PATH, L"%s\\local_modules\\discord_voice\\kxgdi.dll", st->appDir);
        st->kxGdiPresent = FileMatchesResource(gdiPath, IDR_KXGDI_DLL);

        st->voiceNodeFound = FileExistsW(vnodePath);
        if (st->voiceNodeFound) {
            DWORD sz = 0;
            BYTE *data = ReadAllFileBytes(vnodePath, &sz);
            if (data) {
                st->voiceGdiPatched    = (FindBytes(data, sz, (const BYTE *)"GDI32.dll", 9) == NULL);
                st->voiceWasapiPatched = (FindBytes(data, sz, kIidAudioClient2, 16) == NULL &&
                                          FindBytes(data, sz, kSetClientPropsPrologue, 17) == NULL &&
                                          FindBytes(data, sz, kStreamFlagsPattern, 8) == NULL);
                free(data);
            }
        }
    }

    st->needAdmin = (!st->kxBasePatched || !st->kxDxPatched || !st->ifeoEnabled);
    st->allReady = (st->discordFound && st->vxkexInstalled && st->kxBasePatched &&
                    st->kxDxPatched && st->ifeoEnabled && st->pePatched &&
                    st->localModulesReady && st->buildInfoPatched &&
                    st->kxGdiPresent && st->voiceNodeFound &&
                    st->voiceGdiPatched && st->voiceWasapiPatched);
}

static BOOL InstallSystemPatchesElevated(const wchar_t *discordExe) {
    wchar_t kex64[MAX_PATH], dstBase[MAX_PATH], dstDx[MAX_PATH], bakBase[MAX_PATH], bakDx[MAX_PATH];
    DWORD szBase = 0, szDx = 0;
    const BYTE *resBase = LoadResourceBytes(IDR_KXBASE_DLL, &szBase);
    const BYTE *resDx   = LoadResourceBytes(IDR_KXDX_DLL, &szDx);

    if (!resBase || !resDx) return FALSE;
    KillProcessesByName(L"Discord.exe");
    KillProcessesByName(L"Update.exe");
    Sleep(250);

    GetVxKex64Dir(kex64);
    _snwprintf(dstBase, MAX_PATH, L"%s\\KxBase.dll", kex64);
    _snwprintf(dstDx, MAX_PATH, L"%s\\KxDx.dll", kex64);
    _snwprintf(bakBase, MAX_PATH, L"%s.orig", dstBase);
    _snwprintf(bakDx, MAX_PATH, L"%s.orig", dstDx);

    if (!FileExistsW(dstBase)) return FALSE;
    if (!FileExistsW(bakBase)) CopyFileW(dstBase, bakBase, TRUE);
    if (FileExistsW(dstDx) && !FileExistsW(bakDx)) CopyFileW(dstDx, bakDx, TRUE);

    if (!WriteAllFileBytes(dstBase, resBase, szBase)) return FALSE;
    if (!WriteAllFileBytes(dstDx, resDx, szDx)) return FALSE;

    if (discordExe && discordExe[0]) {
        if (!SetIfeoVxKexEnabled(discordExe)) return FALSE;
    }
    return TRUE;
}

static BOOL LaunchDiscordNow(const wchar_t *appDir, const wchar_t *discordExe, BOOL killFirst) {
    wchar_t cmdLine[1024];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;

    if (killFirst) {
        KillProcessesByName(L"Discord.exe");
        Sleep(300);
    }

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    _snwprintf(cmdLine, 1024, L"\"%s\" %s", discordExe, kDiscordFlags);

    if (!CreateProcessW(discordExe, cmdLine, NULL, NULL, FALSE, 0, NULL, appDir, &si, &pi)) {
        return FALSE;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return TRUE;
}

static BOOL CreateSingleShortcut(const wchar_t *lnkPath, const wchar_t *targetExe, const wchar_t *workDir) {
    IShellLinkW *psl = NULL;
    IPersistFile *ppf = NULL;
    HRESULT hr;
    BOOL ok = FALSE;

    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&psl);
    if (SUCCEEDED(hr) && psl) {
        psl->lpVtbl->SetPath(psl, targetExe);
        psl->lpVtbl->SetWorkingDirectory(psl, workDir);
        psl->lpVtbl->SetDescription(psl, L"Discord (Windows 7)");
        psl->lpVtbl->SetIconLocation(psl, targetExe, 0);
        hr = psl->lpVtbl->QueryInterface(psl, &IID_IPersistFile, (void **)&ppf);
        if (SUCCEEDED(hr) && ppf) {
            hr = ppf->lpVtbl->Save(ppf, lnkPath, TRUE);
            ok = SUCCEEDED(hr);
            ppf->lpVtbl->Release(ppf);
        }
        psl->lpVtbl->Release(psl);
    }
    return ok;
}

static BOOL CreateLauncherShortcuts(wchar_t *outMsg, size_t outCch) {
    wchar_t selfPath[MAX_PATH] = {0}, selfDir[MAX_PATH] = {0};
    wchar_t deskDir[MAX_PATH] = {0}, progDir[MAX_PATH] = {0};
    wchar_t deskLnk[MAX_PATH], progLnk[MAX_PATH];
    wchar_t *slash;
    BOOL okDesk = FALSE, okProg = FALSE;

    GetModuleFileNameW(NULL, selfPath, MAX_PATH);
    wcsncpy(selfDir, selfPath, MAX_PATH - 1);
    slash = wcsrchr(selfDir, L'\\');
    if (slash) *slash = 0;

    CoInitialize(NULL);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, deskDir))) {
        _snwprintf(deskLnk, MAX_PATH, L"%s\\Discord.lnk", deskDir);
        okDesk = CreateSingleShortcut(deskLnk, selfPath, selfDir);
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, 0, progDir))) {
        _snwprintf(progLnk, MAX_PATH, L"%s\\Discord.lnk", progDir);
        okProg = CreateSingleShortcut(progLnk, selfPath, selfDir);
    }
    CoUninitialize();

    if (okDesk || okProg) {
        _snwprintf(outMsg, outCch,
            L"Done! Discord shortcut has been created on Desktop and in Start Menu.\r\n\r\n"
            L"Tip: Unpin any old Discord icon from Taskbar and pin the new shortcut instead.");
        return TRUE;
    }
    _snwprintf(outMsg, outCch, L"Failed to create shortcut.");
    return FALSE;
}

static void RefreshUi(HWND hwnd) {
    wchar_t buf[2048];
    const wchar_t *verName = NULL;
    InspectStatus(&g_status);

    if (g_status.discordFound) {
        verName = wcsrchr(g_status.appDir, L'\\');
        verName = verName ? (verName + 1) : g_status.appDir;
    }

    _snwprintf(buf, 2048,
        L"  %s  Discord installation: %s\r\n"
        L"  %s  VxKex-NEXT installed\r\n"
        L"  %s  KxBase.dll patch (Chromium 152 / Electron 44)\r\n"
        L"  %s  KxDx.dll patch (Direct3D11 DXGI)\r\n"
        L"  %s  VxKex enabled for Discord.exe (Win10 + child)\r\n"
        L"  %s  Discord.exe PE subsystem header (6.1 Win7)\r\n"
        L"  %s  Local modules + build_info.json (no updater)\r\n"
        L"  %s  Voice patch: kxgdi.dll + WASAPI 1.0 audio\r\n"
        L"\r\n"
        L"  Status: %s",
        g_status.discordFound ? L"[OK]" : L"[--]",
        g_status.discordFound ? verName : L"not found in %LOCALAPPDATA%\\Discord",
        g_status.vxkexInstalled ? L"[OK]" : L"[--]",
        g_status.kxBasePatched ? L"[OK]" : L"[--]",
        g_status.kxDxPatched ? L"[OK]" : L"[--]",
        g_status.ifeoEnabled ? L"[OK]" : L"[--]",
        g_status.pePatched ? L"[OK]" : L"[--]",
        (g_status.localModulesReady && g_status.buildInfoPatched) ? L"[OK]" : L"[--]",
        (g_status.kxGdiPresent && g_status.voiceGdiPatched && g_status.voiceWasapiPatched) ? L"[OK]" : L"[--]",
        g_status.allReady ? L"All set - ready to launch Discord!" : L"Patches required (click Install / Repair below).");

    SetWindowTextW(GetDlgItem(hwnd, IDC_STATUS_EDIT), buf);
    EnableWindow(GetDlgItem(hwnd, IDC_BTN_LAUNCH), g_status.discordFound);
    EnableWindow(GetDlgItem(hwnd, IDC_BTN_RESTART), g_status.discordFound);
    SendMessageW(GetDlgItem(hwnd, IDC_BTN_PATCH), BCM_SETSHIELD, 0, (LPARAM)g_status.needAdmin);
}

static void RunAllPatchesFromUi(HWND hwnd) {
    InspectStatus(&g_status);
    if (!g_status.vxkexInstalled) {
        MessageBoxW(hwnd,
            L"VxKex-NEXT was not found in C:\\Program Files\\VxKex\\Kex64.\r\n"
            L"Please install VxKex-NEXT (1.2.4.2487+) first, then click again.",
            L"Discord Win7", MB_OK | MB_ICONWARNING);
        return;
    }
    if (!g_status.discordFound) {
        MessageBoxW(hwnd,
            L"Discord was not found in %LOCALAPPDATA%\\Discord\\app-*.\r\n"
            L"Please install Discord 1.0.9275 and try again.",
            L"Discord Win7", MB_OK | MB_ICONWARNING);
        return;
    }

    KillProcessesByName(L"Discord.exe");
    KillProcessesByName(L"Update.exe");
    Sleep(250);

    if (g_status.needAdmin) {
        wchar_t selfPath[MAX_PATH] = {0};
        wchar_t params[MAX_PATH + 64];
        SHELLEXECUTEINFOW sei;
        DWORD exitCode = 1;

        GetModuleFileNameW(NULL, selfPath, MAX_PATH);
        _snwprintf(params, MAX_PATH + 64, L"--install-system \"%s\"", g_status.discordExe);

        ZeroMemory(&sei, sizeof(sei));
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = hwnd;
        sei.lpVerb = L"runas";
        sei.lpFile = selfPath;
        sei.lpParameters = params;
        sei.nShow = SW_HIDE;

        if (!ShellExecuteExW(&sei) || !sei.hProcess) {
            MessageBoxW(hwnd, L"Administrator elevation was cancelled or failed.", L"Discord Win7", MB_OK | MB_ICONWARNING);
            RefreshUi(hwnd);
            return;
        }
        WaitForSingleObject(sei.hProcess, 30000);
        GetExitCodeProcess(sei.hProcess, &exitCode);
        CloseHandle(sei.hProcess);
        if (exitCode != 0) {
            MessageBoxW(hwnd, L"Failed to update KxBase.dll / KxDx.dll or VxKex registry.\r\nClose all apps using VxKex and try again.", L"Discord Win7", MB_OK | MB_ICONERROR);
            RefreshUi(hwnd);
            return;
        }
    }

    PatchPeHeaderWin7(g_status.discordExe);
    PrepareLocalModules(g_status.appDir);
    PatchBuildInfo(g_status.appDir);
    PatchVoiceNode(g_status.appDir);

    RefreshUi(hwnd);
    if (g_status.allReady) {
        MessageBoxW(hwnd, L"All patches applied successfully! You can now launch Discord.", L"Discord Win7", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(hwnd, L"Some patches could not be applied (make sure modules\\discord_voice exists).", L"Discord Win7", MB_OK | MB_ICONWARNING);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        HWND hTitle, hSub, hIcon, hEdit, hBtnLaunch, hBtnPatch, hBtnRestart, hBtnShort, hHint;

        g_hFontTitle = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_hFontBody = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_hFontMono = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            FIXED_PITCH | FF_MODERN, L"Consolas");

        hIcon = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | WS_VISIBLE | SS_ICON | SS_REALSIZECONTROL,
            18, 14, 56, 56, hwnd, (HMENU)IDC_ICON_STATIC, g_hInst, NULL);
        SendMessageW(hIcon, STM_SETIMAGE, IMAGE_ICON, (LPARAM)g_hIconBig);

        hTitle = CreateWindowExW(0, L"STATIC", L"Discord for Windows 7",
            WS_CHILD | WS_VISIBLE, 86, 16, 390, 26, hwnd, (HMENU)IDC_TITLE_LABEL, g_hInst, NULL);
        SendMessageW(hTitle, WM_SETFONT, (WPARAM)g_hFontTitle, TRUE);

        hSub = CreateWindowExW(0, L"STATIC", L"Smart Launcher && Patcher (VxKex-NEXT + WASAPI 1.0)",
            WS_CHILD | WS_VISIBLE, 86, 44, 390, 20, hwnd, (HMENU)IDC_SUBTITLE_LABEL, g_hInst, NULL);
        SendMessageW(hSub, WM_SETFONT, (WPARAM)g_hFontBody, TRUE);

        hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
            18, 82, 468, 198, hwnd, (HMENU)IDC_STATUS_EDIT, g_hInst, NULL);
        SendMessageW(hEdit, WM_SETFONT, (WPARAM)g_hFontMono, TRUE);

        hBtnLaunch = CreateWindowExW(0, L"BUTTON", L"Launch Discord",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            18, 294, 226, 36, hwnd, (HMENU)IDC_BTN_LAUNCH, g_hInst, NULL);
        SendMessageW(hBtnLaunch, WM_SETFONT, (WPARAM)g_hFontBody, TRUE);

        hBtnPatch = CreateWindowExW(0, L"BUTTON", L" Install / Repair Patches",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            260, 294, 226, 36, hwnd, (HMENU)IDC_BTN_PATCH, g_hInst, NULL);
        SendMessageW(hBtnPatch, WM_SETFONT, (WPARAM)g_hFontBody, TRUE);

        hBtnRestart = CreateWindowExW(0, L"BUTTON", L"Restart Discord",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            18, 340, 226, 32, hwnd, (HMENU)IDC_BTN_RESTART, g_hInst, NULL);
        SendMessageW(hBtnRestart, WM_SETFONT, (WPARAM)g_hFontBody, TRUE);

        hBtnShort = CreateWindowExW(0, L"BUTTON", L"Create Desktop Shortcut",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            260, 340, 226, 32, hwnd, (HMENU)IDC_BTN_SHORTCUT, g_hInst, NULL);
        SendMessageW(hBtnShort, WM_SETFONT, (WPARAM)g_hFontBody, TRUE);

        hHint = CreateWindowExW(0, L"STATIC",
            L"Tip: Normal click silently launches Discord right away. Hold Shift while launching to open this menu.",
            WS_CHILD | WS_VISIBLE, 18, 384, 468, 34, hwnd, (HMENU)IDC_HINT_LABEL, g_hInst, NULL);
        SendMessageW(hHint, WM_SETFONT, (WPARAM)g_hFontBody, TRUE);

        RefreshUi(hwnd);
        return 0;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        HWND hCtl = (HWND)lParam;
        if (GetDlgCtrlID(hCtl) == IDC_STATUS_EDIT) {
            SetBkColor(hdc, RGB(255, 255, 255));
            SetTextColor(hdc, RGB(30, 34, 42));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }
        SetBkMode(hdc, TRANSPARENT);
        if (GetDlgCtrlID(hCtl) == IDC_SUBTITLE_LABEL || GetDlgCtrlID(hCtl) == IDC_HINT_LABEL) {
            SetTextColor(hdc, RGB(90, 96, 108));
        } else {
            SetTextColor(hdc, RGB(24, 28, 36));
        }
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BTN_LAUNCH:
            if (g_status.discordFound) {
                if (LaunchDiscordNow(g_status.appDir, g_status.discordExe, FALSE)) {
                    DestroyWindow(hwnd);
                } else {
                    MessageBoxW(hwnd, L"Failed to launch Discord.exe.", L"Discord Win7", MB_OK | MB_ICONERROR);
                }
            }
            return 0;
        case IDC_BTN_PATCH:
            RunAllPatchesFromUi(hwnd);
            return 0;
        case IDC_BTN_RESTART:
            if (g_status.discordFound) {
                if (LaunchDiscordNow(g_status.appDir, g_status.discordExe, TRUE)) {
                    DestroyWindow(hwnd);
                } else {
                    MessageBoxW(hwnd, L"Failed to restart Discord.exe.", L"Discord Win7", MB_OK | MB_ICONERROR);
                }
            }
            return 0;
        case IDC_BTN_SHORTCUT: {
            wchar_t msgBuf[512];
            BOOL ok = CreateLauncherShortcuts(msgBuf, 512);
            MessageBoxW(hwnd, msgBuf, L"Discord Win7", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
            return 0;
        }
        }
        break;

    case WM_DESTROY:
        if (g_hFontTitle) DeleteObject(g_hFontTitle);
        if (g_hFontBody) DeleteObject(g_hFontBody);
        if (g_hFontMono) DeleteObject(g_hFontMono);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrev, LPWSTR lpCmdLine, int nCmdShow) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    BOOL forceMenu = FALSE;
    INITCOMMONCONTROLSEX icc;
    WNDCLASSEXW wc;
    RECT rc = { 0, 0, 504, 426 };
    int winW, winH, x, y;
    MSG msg;

    (void)hPrev;
    (void)lpCmdLine;
    g_hInst = hInstance;

    /* Internal elevated mode: --install-system "<discord_exe>" */
    if (argv && argc >= 2 && _wcsicmp(argv[1], L"--install-system") == 0) {
        const wchar_t *exeArg = (argc >= 3) ? argv[2] : L"";
        BOOL ok = InstallSystemPatchesElevated(exeArg);
        LocalFree(argv);
        return ok ? 0 : 1;
    }

    if (argv) {
        int i;
        for (i = 1; i < argc; i++) {
            if (_wcsicmp(argv[i], L"--menu") == 0 || _wcsicmp(argv[i], L"--setup") == 0 || _wcsicmp(argv[i], L"--patch") == 0) {
                forceMenu = TRUE;
            }
        }
        LocalFree(argv);
    }

    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) {
        forceMenu = TRUE;
    }

    InspectStatus(&g_status);

    /* Fast silent launch if everything is patched and user didn't ask for menu */
    if (!forceMenu && g_status.allReady) {
        if (LaunchDiscordNow(g_status.appDir, g_status.discordExe, FALSE)) {
            return 0;
        }
    }

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    g_hIconBig = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 64, 64, LR_DEFAULTCOLOR);
    g_hIconSmall = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    wc.hIconSm = g_hIconSmall;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"DiscordWin7LauncherWnd";
    RegisterClassExW(&wc);

    AdjustWindowRectEx(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    winW = rc.right - rc.left;
    winH = rc.bottom - rc.top;
    x = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    y = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    g_hWnd = CreateWindowExW(0, wc.lpszClassName, L"Discord Win7 Launcher",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        x, y, winW, winH, NULL, NULL, hInstance, NULL);

    ShowWindow(g_hWnd, nCmdShow);
    UpdateWindow(g_hWnd);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_hWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}

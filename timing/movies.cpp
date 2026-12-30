// Based on MatrixSFDFrameRateFix 1.0, Copyright (c) 2026 SpipeR. See LICENSE.txt.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <string>
#include <unordered_set>
#include <vector>

// ------------------------------------------------------------
// Konfiguration
// ------------------------------------------------------------

static float gameplayFps = 60.0f;
constexpr float VANILLA_GAMEPLAY_FPS = 30.0f;
// Louie uses 30 frames/sec for subtitles, events and the end of each SFD.
// The Sofdec player clock needs 60 service calls/sec, independent of Louie.
constexpr float MOVIE_FPS = 30.0f;

constexpr int TOGGLE_KEY = VK_F10;

constexpr wchar_t LOG_FILE_NAME[] =
L"MatrixSFDFrameRateFix.log";

// ------------------------------------------------------------
// Globale Variablen
// ------------------------------------------------------------

static HMODULE g_thisModule = nullptr;

static std::wstring g_logPath;

static float* g_frameRatioAddress = nullptr;
static float* g_frameRateAddress = nullptr;
static float* g_timeStepAddress = nullptr;

// PC 1.0 uses discrete one, two and three tick intervals. The original
// widescreen fix only replaces the first duration, leaving 30 Hz thresholds.
static float g_twoTicks, g_threeTicks, g_simulationRate;
static BYTE* g_catchUp = nullptr;
static volatile float* g_liveRatio = nullptr;
static volatile float* g_liveRate = nullptr;
static volatile float* g_measuredRate = nullptr;
static volatile DWORD* g_frames = nullptr;
using ServiceVideo = int(__cdecl*)();
static ServiceVideo g_serviceVideo = nullptr;
static volatile LONG g_servicingMovie = 0;
static BYTE* g_drawCall = nullptr;
static float g_screenAspect = 16.0f/9.0f;
static bool g_loggedRect = false;

static int __cdecl ServiceMovieClock()
{
    if (g_servicingMovie) g_serviceVideo();
    return g_serviceVideo();
}

static BYTE* g_timerInstructionAddress = nullptr;

static BYTE g_originalTimerBytes[6] = {};

static constexpr BYTE g_nopTimerBytes[6] =
{
    0x90, 0x90, 0x90,
    0x90, 0x90, 0x90
};

// ------------------------------------------------------------
// Windows-Funktionstypen
// ------------------------------------------------------------

using CreateFileA_t = HANDLE(WINAPI*)(
    LPCSTR,
    DWORD,
    DWORD,
    LPSECURITY_ATTRIBUTES,
    DWORD,
    DWORD,
    HANDLE
    );

using CreateFileW_t = HANDLE(WINAPI*)(
    LPCWSTR,
    DWORD,
    DWORD,
    LPSECURITY_ATTRIBUTES,
    DWORD,
    DWORD,
    HANDLE
    );

using CloseHandle_t =
BOOL(WINAPI*)(HANDLE);

static CreateFileA_t g_originalCreateFileA = nullptr;
static CreateFileW_t g_originalCreateFileW = nullptr;
static CloseHandle_t g_originalCloseHandle = nullptr;

// ------------------------------------------------------------
// Laufzeitstatus
// ------------------------------------------------------------

static CRITICAL_SECTION g_handleLock;
static std::unordered_set<HANDLE> g_movieHandles;

// Der aktuell gesetzte FPS-Wert.
static volatile LONG g_currentFrameRate = 0;

// 1 = Gameplay-Fix aktiv
// 0 = Vanilla-30-FPS-Modus aktiv
static volatile LONG g_fixEnabled = 1;

// Verhindert eine zweite Umschaltung im selben Spielprozess.
static volatile LONG g_vanillaModeLocked = 0;

// ------------------------------------------------------------
// Logging
// ------------------------------------------------------------

static void Log(const char* text)
{
    OutputDebugStringA("[MatrixSFDFrameRateFix] ");
    OutputDebugStringA(text);
    OutputDebugStringA("\n");

    if (g_logPath.empty())
        return;

    FILE* file = nullptr;

    if (_wfopen_s(
        &file,
        g_logPath.c_str(),
        L"a, ccs=UTF-8") != 0 ||
        file == nullptr)
    {
        return;
    }

    SYSTEMTIME time = {};
    GetLocalTime(&time);

    fwprintf(
        file,
        L"[%02u:%02u:%02u.%03u] %hs\n",
        time.wHour,
        time.wMinute,
        time.wSecond,
        time.wMilliseconds,
        text);

    fclose(file);
}

// ------------------------------------------------------------
// Pfadhilfen
// ------------------------------------------------------------

static std::wstring GetModulePath(HMODULE module)
{
    wchar_t path[MAX_PATH] = {};

    const DWORD length =
        GetModuleFileNameW(
            module,
            path,
            MAX_PATH);

    if (length == 0 ||
        length >= MAX_PATH)
    {
        return L"";
    }

    return std::wstring(path, length);
}

static std::wstring GetModuleDirectory(HMODULE module)
{
    std::wstring path =
        GetModulePath(module);

    if (path.empty())
        return L"";

    const std::wstring::size_type slash =
        path.find_last_of(L"\\/");

    if (slash == std::wstring::npos)
        return L"";

    path.resize(slash + 1);

    return path;
}

static void InitializeLogPath()
{
    const std::wstring asiDirectory =
        GetModuleDirectory(g_thisModule);

    const std::wstring gameDirectory =
        GetModuleDirectory(
            GetModuleHandleW(nullptr));

    if (!asiDirectory.empty())
    {
        g_logPath =
            asiDirectory + LOG_FILE_NAME;
    }
    else if (!gameDirectory.empty())
    {
        g_logPath =
            gameDirectory + LOG_FILE_NAME;
    }
}

// ------------------------------------------------------------
// Speicher schreiben
// ------------------------------------------------------------

static bool WriteMemory(
    void* address,
    const void* data,
    SIZE_T size)
{
    if (address == nullptr ||
        data == nullptr ||
        size == 0)
    {
        return false;
    }

    DWORD oldProtection = 0;

    if (!VirtualProtect(
        address,
        size,
        PAGE_EXECUTE_READWRITE,
        &oldProtection))
    {
        return false;
    }

    std::memcpy(
        address,
        data,
        size);

    FlushInstructionCache(
        GetCurrentProcess(),
        address,
        size);

    DWORD unused = 0;

    VirtualProtect(
        address,
        size,
        oldProtection,
        &unused);

    return true;
}

static bool WriteFloat(
    float* address,
    float value)
{
    return WriteMemory(
        address,
        &value,
        sizeof(value));
}

// ------------------------------------------------------------
// Frameratewerte
// ------------------------------------------------------------

static bool SetClockIntervals(float fps)
{
    // Keep the 60 FPS compatibility profile's original pacing.
    if (!g_catchUp || gameplayFps <= 60.0f) return true;
    BYTE* step = reinterpret_cast<BYTE*>(g_timeStepAddress) - 4;
    g_twoTicks = 2.0f / fps;
    g_threeTicks = 3.0f / fps;
    g_simulationRate = fps;
    float* second = &g_twoTicks;
    float* third = &g_threeTicks;
    float* target = &g_simulationRate;
    // The game accumulates any remainder into the next frame. Advance
    // multiple simulation ticks only when the corresponding time passed.
    return WriteMemory(step - 11, &second, sizeof(second))
        && WriteMemory(step + 16, &third, sizeof(third))
        && WriteFloat(reinterpret_cast<float*>(step + 31), g_twoTicks)
        && WriteMemory(step + 39, &third, sizeof(third))
        && WriteMemory(g_catchUp + 2, &target, sizeof(target));
}

static void SetFrameRate(float fps)
{
    if (g_frameRatioAddress == nullptr ||
        g_frameRateAddress == nullptr ||
        g_timeStepAddress == nullptr)
    {
        Log(
            "Fehler: Framerate-Adressen "
            "sind nicht initialisiert.");

        return;
    }

    const LONG requestedFrameRate =
        static_cast<LONG>(fps);

    if (InterlockedExchange(
        &g_currentFrameRate,
        requestedFrameRate) ==
        requestedFrameRate)
    {
        return;
    }

    const float ratio =
        60.0f / fps;

    const float timeStep =
        ratio * 0.016666668f;

    const bool ratioWritten =
        WriteFloat(
            g_frameRatioAddress,
            ratio);

    const bool fpsWritten =
        WriteFloat(
            g_frameRateAddress,
            fps);

    const bool timeStepWritten =
        WriteFloat(
            g_timeStepAddress,
            timeStep);

    if (!SetClockIntervals(fps) ||
        !ratioWritten ||
        !fpsWritten ||
        !timeStepWritten)
    {
        Log(
            "Fehler: Frameratewerte konnten "
            "nicht vollstaendig geschrieben werden.");

        return;
    }

    // The initialisers have already run when a movie opens or closes.
    if (g_liveRatio && g_liveRate && *g_liveRate > 0) {
        *g_liveRatio = ratio;
        *g_liveRate = fps;
    }

    char message[80];
    std::snprintf(message, sizeof(message), "Engine target %ld Hz",requestedFrameRate);
    Log(message);
}

// ------------------------------------------------------------
// Timer-Patch
// ------------------------------------------------------------

static bool EnableTimerPatch()
{
    if (g_timerInstructionAddress == nullptr)
        return false;

    const bool result =
        WriteMemory(
            g_timerInstructionAddress,
            g_nopTimerBytes,
            sizeof(g_nopTimerBytes));

    if (result)
    {
        Log(
            "Timer-Anweisung durch "
            "sechs NOPs ersetzt.");
    }
    else
    {
        Log(
            "Fehler beim Aktivieren "
            "des Timer-Patches.");
    }

    return result;
}

static bool DisableTimerPatch()
{
    if (g_timerInstructionAddress == nullptr)
        return false;

    const bool result =
        WriteMemory(
            g_timerInstructionAddress,
            g_originalTimerBytes,
            sizeof(g_originalTimerBytes));

    if (result)
    {
        Log(
            "Originale Timer-Anweisung "
            "wiederhergestellt.");
    }
    else
    {
        Log(
            "Fehler beim Wiederherstellen "
            "der Timer-Anweisung.");
    }

    return result;
}

// ------------------------------------------------------------
// Statusfunktionen
// ------------------------------------------------------------

static bool IsFixEnabled()
{
    return
        InterlockedCompareExchange(
            &g_fixEnabled,
            0,
            0) != 0;
}

static bool IsMovieCurrentlyOpen()
{
    bool movieOpen = false;

    EnterCriticalSection(&g_handleLock);

    movieOpen =
        !g_movieHandles.empty();

    LeaveCriticalSection(&g_handleLock);

    return movieOpen;
}

// ------------------------------------------------------------
// Betriebsmodi
// ------------------------------------------------------------

static void EnableFullFrameRateFix()
{
    InterlockedExchange(
        &g_fixEnabled,
        1);

    EnableTimerPatch();

    if (IsMovieCurrentlyOpen())
    {
        SetFrameRate(MOVIE_FPS);
    }
    else
    {
        SetFrameRate(gameplayFps);
    }

    Log(
        "Vollstaendiger Gameplay-Fix "
        "aktiviert.");
}

static void EnableVanillaMode()
{
    InterlockedExchange(
        &g_fixEnabled,
        0);

    DisableTimerPatch();

    SetFrameRate(
        VANILLA_GAMEPLAY_FPS);

    InterlockedExchange(
        &g_vanillaModeLocked,
        1);

    Log(
        "Vollstaendiger Vanilla-30-FPS-Modus "
        "aktiviert.");

    Log(
        "Rueckschaltung zum Gameplay-Ziel ist bis "
        "zum Spielneustart gesperrt.");
}

static void ToggleToVanillaMode()
{
    const bool alreadyLocked =
        InterlockedCompareExchange(
            &g_vanillaModeLocked,
            0,
            0) != 0;

    if (alreadyLocked)
    {
        // Sehr tiefer kurzer Ton:
        // Rückschaltung wurde absichtlich blockiert.
        Beep(250, 100);

        Log(
            "F10 ignoriert: Vanilla-Modus bleibt "
            "bis zum Spielneustart aktiv.");

        return;
    }

    if (!IsFixEnabled())
    {
        Beep(250, 100);

        Log(
            "F10 ignoriert: Der Fix ist bereits "
            "deaktiviert.");

        return;
    }

    EnableVanillaMode();

    // Ein tiefer Ton:
    // Vanilla 30 FPS wurde aktiviert.
    Beep(500, 140);
}

// ------------------------------------------------------------
// SFD-Erkennung
// ------------------------------------------------------------

static bool IsSFDMoviePath(const char* path)
{
    if (path == nullptr ||
        *path == '\0')
    {
        return false;
    }

    std::string lower(path);

    std::transform(
        lower.begin(),
        lower.end(),
        lower.begin(),
        [](unsigned char character)
        {
            return static_cast<char>(
                std::tolower(character));
        });

    const bool isSFD =
        lower.size() >= 4 &&
        lower.compare(
            lower.size() - 4,
            4,
            ".sfd") == 0;

    if (!isSFD)
        return false;

    return
        lower.find("\\movies\\") !=
        std::string::npos ||

        lower.find("/movies/") !=
        std::string::npos ||

        lower.rfind("movies\\", 0) == 0 ||

        lower.rfind("movies/", 0) == 0;
}

static bool IsSFDMoviePath(const wchar_t* path)
{
    if (path == nullptr ||
        *path == L'\0')
    {
        return false;
    }

    std::wstring lower(path);

    std::transform(
        lower.begin(),
        lower.end(),
        lower.begin(),
        [](wchar_t character)
        {
            return static_cast<wchar_t>(
                std::towlower(character));
        });

    const bool isSFD =
        lower.size() >= 4 &&
        lower.compare(
            lower.size() - 4,
            4,
            L".sfd") == 0;

    if (!isSFD)
        return false;

    return
        lower.find(L"\\movies\\") !=
        std::wstring::npos ||

        lower.find(L"/movies/") !=
        std::wstring::npos ||

        lower.rfind(L"movies\\", 0) == 0 ||

        lower.rfind(L"movies/", 0) == 0;
}

// ------------------------------------------------------------
// SFD-Handle-Verwaltung
// ------------------------------------------------------------

// Only the B-series story movies use the cinema rectangle. Keep the existing
// widescreen fix in the chain for text, menu animation, HUD and all other draws.
struct Point { float x,y; };
using Draw = void(__cdecl*)(Point*, Point*, Point*, Point*, DWORD,DWORD,DWORD,DWORD,
                            const BYTE*,DWORD,DWORD,DWORD);
static Draw g_drawHud = nullptr, g_drawOriginal = nullptr;

static void __cdecl DrawStory(Point* a, Point* b, Point* uv0, Point* uv1,
        DWORD c0,DWORD c1,DWORD c2,DWORD c3,const BYTE* mat,DWORD f,DWORD g,DWORD h)
{
    const BYTE* name = mat ? mat+4 : nullptr;
    if (g_servicingMovie && name && (name[0]=='B' || name[0]=='b')
            && name[1]>='0' && name[1]<='9' && (name[2]=='_' || name[3]=='_')
            && b->x-a->x > .8f && b->y-a->y > .45f) {
        // The original in-level frame is 4:3 wide by 9/16 of the screen
        // height. Scale both axes equally and keep the complete image.
        constexpr float cinema = 64.0f/27.0f;
        const float width = std::min(1.0f,cinema/g_screenAspect);
        const float height = std::min(1.0f,g_screenAspect/cinema);
        Point start{(1-width)/2,(1-height)/2}, end{(1+width)/2,(1+height)/2};
        if (!g_loggedRect) {
            char msg[144];
            std::snprintf(msg,sizeof(msg),"Cinema %.3f x %.3f -> %.3f x %.3f",
                    b->x-a->x,b->y-a->y,width,height);
            Log(msg);
            g_loggedRect = true;
        }
        g_drawOriginal(&start,&end,uv0,uv1,c0,c1,c2,c3,mat,f,g,h);
        return;
    }
    g_drawHud(a,b,uv0,uv1,c0,c1,c2,c3,mat,f,g,h);
}

static void InstallCinema()
{
    if (!g_drawCall || g_drawHud) return;
    DWORD delta;
    std::memcpy(&delta,g_drawCall+1,sizeof(delta));
    DWORD next = reinterpret_cast<DWORD>(g_drawCall+5);
    g_drawHud = reinterpret_cast<Draw>(next+delta);
    DWORD replacement = reinterpret_cast<DWORD>(&DrawStory)-next;
    if (!WriteMemory(g_drawCall+1,&replacement,sizeof(replacement))) g_drawHud = nullptr;
}

// Use a single private byte for a FileObserver on Android. No per-frame I/O.
static void MovieControls(bool on)
{
    std::wstring state=GetModuleDirectory(g_thisModule)+L"neo-movie.state";
    FILE* file = nullptr;
    if (_wfopen_s(&file,state.c_str(),L"wb")==0 && file) {
        std::fputc(on?'1':'0',file);
        std::fclose(file);
    }
}

template<typename C> static bool StoryVideo(const C* path)
{
    const C* name=path;
    for (const C* p=path; *p; ++p)
        if (*p=='/' || *p=='\\') name=p+1;
    return (name[0]=='B' || name[0]=='b') && name[1]>='0' && name[1]<='9';
}

static void RegisterMovieHandle(HANDLE handle, bool story)
{
    if (handle == nullptr ||
        handle == INVALID_HANDLE_VALUE)
    {
        return;
    }

    bool firstMovie = false;

    EnterCriticalSection(&g_handleLock);

    const auto result =
        g_movieHandles.insert(handle);

    if (result.second &&
        g_movieHandles.size() == 1)
    {
        firstMovie = true;
    }

    LeaveCriticalSection(&g_handleLock);

    if (firstMovie)
    {
        Log("SFD open");
        InstallCinema();
        g_loggedRect = false;
        if (story) MovieControls(true);
        InterlockedExchange(&g_servicingMovie, 1);

        if (IsFixEnabled())
        {
            SetFrameRate(MOVIE_FPS);
        }
    }
}

static void UnregisterMovieHandle(HANDLE handle)
{
    bool lastMovieClosed = false;

    EnterCriticalSection(&g_handleLock);

    const auto iterator =
        g_movieHandles.find(handle);

    if (iterator != g_movieHandles.end())
    {
        g_movieHandles.erase(iterator);

        if (g_movieHandles.empty())
        {
            lastMovieClosed = true;
        }
    }

    LeaveCriticalSection(&g_handleLock);

    if (lastMovieClosed)
    {
        InterlockedExchange(&g_servicingMovie, 0);
        MovieControls(false);
        Log("SFD close");

        if (IsFixEnabled())
        {
            SetFrameRate(
                gameplayFps);
        }
    }
}

// ------------------------------------------------------------
// API-Hooks
// ------------------------------------------------------------

static HANDLE WINAPI HookCreateFileA(
    LPCSTR fileName,
    DWORD desiredAccess,
    DWORD shareMode,
    LPSECURITY_ATTRIBUTES securityAttributes,
    DWORD creationDisposition,
    DWORD flagsAndAttributes,
    HANDLE templateFile)
{
    const HANDLE handle =
        g_originalCreateFileA(
            fileName,
            desiredAccess,
            shareMode,
            securityAttributes,
            creationDisposition,
            flagsAndAttributes,
            templateFile);

    if (handle != INVALID_HANDLE_VALUE &&
        IsSFDMoviePath(fileName))
    {
        RegisterMovieHandle(handle,StoryVideo(fileName));
    }

    return handle;
}

static HANDLE WINAPI HookCreateFileW(
    LPCWSTR fileName,
    DWORD desiredAccess,
    DWORD shareMode,
    LPSECURITY_ATTRIBUTES securityAttributes,
    DWORD creationDisposition,
    DWORD flagsAndAttributes,
    HANDLE templateFile)
{
    const HANDLE handle =
        g_originalCreateFileW(
            fileName,
            desiredAccess,
            shareMode,
            securityAttributes,
            creationDisposition,
            flagsAndAttributes,
            templateFile);

    if (handle != INVALID_HANDLE_VALUE &&
        IsSFDMoviePath(fileName))
    {
        RegisterMovieHandle(handle,StoryVideo(fileName));
    }

    return handle;
}

static BOOL WINAPI HookCloseHandle(HANDLE handle)
{
    const BOOL result =
        g_originalCloseHandle(handle);

    if (result)
    {
        UnregisterMovieHandle(handle);
    }

    return result;
}

// ------------------------------------------------------------
// Pattern-Scanner
// ------------------------------------------------------------

static BYTE* FindPattern(
    BYTE* imageBase,
    SIZE_T imageSize,
    const int* pattern,
    SIZE_T patternLength)
{
    if (imageBase == nullptr ||
        pattern == nullptr ||
        patternLength == 0 ||
        imageSize < patternLength)
    {
        return nullptr;
    }

    for (SIZE_T offset = 0;
        offset <= imageSize - patternLength;
        ++offset)
    {
        bool match = true;

        for (SIZE_T index = 0;
            index < patternLength;
            ++index)
        {
            if (pattern[index] >= 0 &&
                imageBase[offset + index] !=
                static_cast<BYTE>(
                    pattern[index]))
            {
                match = false;
                break;
            }
        }

        if (match)
        {
            return imageBase + offset;
        }
    }

    return nullptr;
}

// Only redirect the regular playback tick, never the priming or release path.
// Verify the call site and the callback dispatcher of the supported PC build.
static bool InstallMovieClock(BYTE* base, SIZE_T size)
{
    static const int loop[] = {
        0x83,0xEC,0x1C,0x56,0x8B,0xF1,0x8B,0x46,0x08,0x85,0xC0,
        0x0F,0x84,0x2E,0x03,0,0,0x53,0x55,0x57,
        0xE8,0x27,0x2B,0x0E,0,0x8B,0x46,0x08,0x85,0xC0
    };
    BYTE* match = FindPattern(base,size,loop,_countof(loop));
    if (!match || size_t(base+size-match)<0xe3afb) return false;
    static const int draw[] = {0x8D,0x44,0x24,0x54,0xD9,0x5C,0x24,0x60,0x50,
        0xE8,-1,-1,-1,-1,0x83,0xC4,0x30,0x5F,0x5E,0x5B,0x8B,0xE5,0x5D,0xC3};
    BYTE* site = FindPattern(base,size,draw,_countof(draw));
    if (site && site-base>=0x415f8) {
        BYTE* orig = site+14-0x415f8;
        static const BYTE prologue[] = {0x83,0xec,0x28,0x56,0x8b,0x35,0xdc,0xef,0xa2,0};
        if (std::memcmp(orig,prologue,sizeof(prologue))==0) {
            g_drawCall = site+9;
            g_drawOriginal = reinterpret_cast<Draw>(orig);
        }
    }
    BYTE* next = match+25;
    BYTE* service = next+0xe2b27;
    static const BYTE jump[] = {0xE9,0xAB,0x0F,0,0};
    static const BYTE dispatch[] = {0x6A,0x05,0xE8,0x69,0xFF,0xFF,0xFF,0x83,0xC4,4,0xC3};
    if (std::memcmp(service,jump,sizeof(jump)) ||
        std::memcmp(service+0xfb0,dispatch,sizeof(dispatch))) return false;
    g_serviceVideo = reinterpret_cast<ServiceVideo>(service);
    static_assert(sizeof(void*) == 4);
    DWORD offset = reinterpret_cast<DWORD>(&ServiceMovieClock)-reinterpret_cast<DWORD>(next);
    return WriteMemory(next-4,&offset,sizeof(offset));
}

static SIZE_T GetModuleImageSize(HMODULE module)
{
    if (module == nullptr)
        return 0;

    const auto dosHeader =
        reinterpret_cast<PIMAGE_DOS_HEADER>(
            module);

    if (dosHeader->e_magic !=
        IMAGE_DOS_SIGNATURE)
    {
        return 0;
    }

    const auto ntHeader =
        reinterpret_cast<PIMAGE_NT_HEADERS>(
            reinterpret_cast<BYTE*>(module) +
            dosHeader->e_lfanew);

    if (ntHeader->Signature !=
        IMAGE_NT_SIGNATURE)
    {
        return 0;
    }

    return
        ntHeader->OptionalHeader.SizeOfImage;
}

// ------------------------------------------------------------
// EXE-Datei lesen
// ------------------------------------------------------------

static bool ReadEntireFile(
    const std::wstring& path,
    std::vector<BYTE>& fileData)
{
    HANDLE file =
        CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ |
            FILE_SHARE_WRITE |
            FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);

    if (file == INVALID_HANDLE_VALUE)
        return false;

    LARGE_INTEGER fileSize = {};

    if (!GetFileSizeEx(
        file,
        &fileSize) ||
        fileSize.QuadPart <= 0 ||
        fileSize.QuadPart >
        static_cast<LONGLONG>(
            0x7FFFFFFF))
    {
        CloseHandle(file);
        return false;
    }

    fileData.resize(
        static_cast<SIZE_T>(
            fileSize.QuadPart));

    DWORD bytesRead = 0;

    const BOOL result =
        ReadFile(
            file,
            fileData.data(),
            static_cast<DWORD>(
                fileData.size()),
            &bytesRead,
            nullptr);

    CloseHandle(file);

    return
        result != FALSE &&
        bytesRead ==
        fileData.size();
}

// ------------------------------------------------------------
// RVA in Datei-Offset umrechnen
// ------------------------------------------------------------

static bool RvaToFileOffset(
    const std::vector<BYTE>& fileData,
    DWORD rva,
    DWORD& fileOffset)
{
    if (fileData.size() <
        sizeof(IMAGE_DOS_HEADER))
    {
        return false;
    }

    const auto dosHeader =
        reinterpret_cast<
        const IMAGE_DOS_HEADER*>(
            fileData.data());

    if (dosHeader->e_magic !=
        IMAGE_DOS_SIGNATURE)
    {
        return false;
    }

    if (dosHeader->e_lfanew < 0 ||
        static_cast<SIZE_T>(
            dosHeader->e_lfanew) +
        sizeof(IMAGE_NT_HEADERS) >
        fileData.size())
    {
        return false;
    }

    const auto ntHeader =
        reinterpret_cast<
        const IMAGE_NT_HEADERS*>(
            fileData.data() +
            dosHeader->e_lfanew);

    if (ntHeader->Signature !=
        IMAGE_NT_SIGNATURE)
    {
        return false;
    }

    if (rva <
        ntHeader->OptionalHeader.SizeOfHeaders)
    {
        fileOffset = rva;

        return
            fileOffset <
            fileData.size();
    }

    const IMAGE_SECTION_HEADER* section =
        IMAGE_FIRST_SECTION(ntHeader);

    for (WORD index = 0;
        index <
        ntHeader->FileHeader
        .NumberOfSections;
        ++index)
    {
        const DWORD sectionStart =
            section[index].VirtualAddress;

        const DWORD sectionSize =
            (std::max)(
                section[index]
                .Misc.VirtualSize,
                section[index]
                .SizeOfRawData);

        const DWORD sectionEnd =
            sectionStart +
            sectionSize;

        if (rva >= sectionStart &&
            rva < sectionEnd)
        {
            fileOffset =
                section[index]
                .PointerToRawData +
                (rva - sectionStart);

            return
                fileOffset <
                fileData.size();
        }
    }

    return false;
}

// ------------------------------------------------------------
// Originale Timer-Bytes laden
// ------------------------------------------------------------

static bool LoadOriginalTimerBytesFromDisk(
    HMODULE matrixModule)
{
    if (matrixModule == nullptr ||
        g_timerInstructionAddress == nullptr)
    {
        return false;
    }

    const std::wstring exePath =
        GetModulePath(matrixModule);

    if (exePath.empty())
    {
        Log(
            "Fehler: Matrix3.exe-Pfad "
            "konnte nicht ermittelt werden.");

        return false;
    }

    std::vector<BYTE> fileData;

    if (!ReadEntireFile(
        exePath,
        fileData))
    {
        Log(
            "Fehler: Matrix3.exe konnte "
            "nicht gelesen werden.");

        return false;
    }

    BYTE* moduleBase =
        reinterpret_cast<BYTE*>(
            matrixModule);

    const DWORD timerRva =
        static_cast<DWORD>(
            g_timerInstructionAddress -
            moduleBase);

    DWORD fileOffset = 0;

    if (!RvaToFileOffset(
        fileData,
        timerRva,
        fileOffset))
    {
        Log(
            "Fehler: Timer-RVA konnte "
            "nicht umgerechnet werden.");

        return false;
    }

    if (static_cast<SIZE_T>(
        fileOffset) +
        sizeof(g_originalTimerBytes) >
        fileData.size())
    {
        Log(
            "Fehler: Timer-Bytes liegen "
            "ausserhalb der EXE.");

        return false;
    }

    std::memcpy(
        g_originalTimerBytes,
        fileData.data() +
        fileOffset,
        sizeof(g_originalTimerBytes));

    // Erwartete Instruktion:
    // D9 15 XX XX XX XX
    if (g_originalTimerBytes[0] != 0xD9 ||
        g_originalTimerBytes[1] != 0x15)
    {
        Log(
            "Fehler: Unerwartete originale "
            "Timer-Bytes.");

        return false;
    }

    Log(
        "Originale Timer-Bytes aus "
        "Matrix3.exe geladen.");

    return true;
}

// ------------------------------------------------------------
// Spieladressen suchen
// ------------------------------------------------------------

static bool FindFrameRateAddresses(
    HMODULE matrixModule)
{
    BYTE* imageBase =
        reinterpret_cast<BYTE*>(
            matrixModule);

    const SIZE_T imageSize =
        GetModuleImageSize(
            matrixModule);

    if (imageSize == 0)
        return false;

    static const int ratioPattern[] =
    {
        0xC7, 0x05,
        -1, -1, -1, -1,
        -1, -1, -1, -1,
        0xC7, 0x05,
        -1, -1, -1, -1,
        0x00, 0x00, 0x70, 0x42,
        0xC7, 0x05,
        -1, -1, -1, -1,
        -1, -1, -1, -1,
        0xC7, 0x05,
        -1, -1, -1, -1,
        -1, -1, -1, -1,
        0xC3, 0x90
    };

    static const int timeStepPattern[] =
    {
        0xC7, 0x44, 0x24, 0x14,
        -1, -1, -1, -1,
        0xEB, 0x48, 0xD9, 0x44, 0x24, 0x14, 0xD8, 0x1D,
        -1, -1, -1, -1, 0xDF, 0xE0, 0xF6, 0xC4, 0x05, 0x7A, 0x0A,
        0xC7, 0x44, 0x24, 0x14, 0x89, 0x88, 0x88, 0x3D, 0xEB, 0x2D,
        0xD9, 0x05, -1, -1, -1, -1, 0xD9, 0x44, 0x24, 0x14
    };

    static const int originalTimerPattern[] =
    {
        0xD9, 0x15,
        -1, -1, -1, -1,
        0xD9, 0xC0,
        0xD9, 0x98,
        0xB0, 0x02
    };

    static const int patchedTimerPattern[] =
    {
        0x90, 0x90, 0x90,
        0x90, 0x90, 0x90,
        0xD9, 0xC0,
        0xD9, 0x98,
        0xB0, 0x02
    };

    BYTE* ratioMatch =
        FindPattern(
            imageBase,
            imageSize,
            ratioPattern,
            sizeof(ratioPattern) /
            sizeof(ratioPattern[0]));

    // Ratio, base frequency, video frequency and target form a single
    // initialiser. Looking for the final store alone matches unrelated data.
    BYTE* fpsMatch = ratioMatch ? ratioMatch + 30 : nullptr;

    BYTE* timeStepMatch =
        FindPattern(
            imageBase,
            imageSize,
            timeStepPattern,
            sizeof(timeStepPattern) /
            sizeof(timeStepPattern[0]));

    BYTE* originalTimerMatch =
        FindPattern(
            imageBase,
            imageSize,
            originalTimerPattern,
            sizeof(originalTimerPattern) /
            sizeof(originalTimerPattern[0]));

    BYTE* patchedTimerMatch =
        FindPattern(
            imageBase,
            imageSize,
            patchedTimerPattern,
            sizeof(patchedTimerPattern) /
            sizeof(patchedTimerPattern[0]));

    if (ratioMatch == nullptr ||
        fpsMatch == nullptr ||
        timeStepMatch == nullptr)
    {
        return false;
    }

    if (originalTimerMatch == nullptr &&
        patchedTimerMatch == nullptr)
    {
        return false;
    }

    static const int catchUpPattern[] = {
        0xD9,0x05,-1,-1,-1,-1,0xD8,0x25,-1,-1,-1,-1,0xDA,0x31,
        0xD8,0x1D,-1,-1,-1,-1,0xDF,0xE0,0xF6,0xC4,0x41,0x75,0x1D
    };
    g_catchUp = FindPattern(imageBase, imageSize, catchUpPattern, _countof(catchUpPattern));
    if (!g_catchUp || timeStepMatch < imageBase + 13 ||
        timeStepMatch > imageBase + imageSize - 88 ||
        timeStepMatch[-13] != 0xD8 || timeStepMatch[-12] != 0x1D ||
        timeStepMatch[82] != 0x83 || timeStepMatch[83] != 0x3D ||
        std::memcmp(g_catchUp + 2, fpsMatch + 2, 4) != 0)
        return false;

    auto address = [imageBase,imageSize](BYTE* operand) -> BYTE* {
        BYTE* ptr;
        std::memcpy(&ptr, operand, sizeof(ptr));
        return ptr >= imageBase && ptr <= imageBase + imageSize - 4 ? ptr : nullptr;
    };
    g_liveRatio = reinterpret_cast<float*>(address(ratioMatch + 2));
    g_liveRate = reinterpret_cast<float*>(address(fpsMatch + 2));
    g_measuredRate = reinterpret_cast<float*>(address(g_catchUp + 16));
    g_frames = reinterpret_cast<DWORD*>(address(timeStepMatch + 84));
    if (!g_liveRatio || !g_liveRate || !g_measuredRate || !g_frames) return false;

    g_frameRatioAddress =
        reinterpret_cast<float*>(
            ratioMatch + 6);

    g_frameRateAddress =
        reinterpret_cast<float*>(
            fpsMatch + 6);

    g_timeStepAddress =
        reinterpret_cast<float*>(
            timeStepMatch + 4);

    if (patchedTimerMatch != nullptr)
    {
        g_timerInstructionAddress =
            patchedTimerMatch;

        if (!LoadOriginalTimerBytesFromDisk(
            matrixModule))
        {
            return false;
        }

        Log(
            "Gepatchte Timer-Anweisung "
            "gefunden.");
    }
    else
    {
        g_timerInstructionAddress =
            originalTimerMatch;

        std::memcpy(
            g_originalTimerBytes,
            originalTimerMatch,
            sizeof(g_originalTimerBytes));

        Log(
            "Ungepatchte Timer-Anweisung "
            "gefunden.");
    }

    return true;
}

static bool FindFrameRateAddressesWithRetry(
    HMODULE matrixModule)
{
    for (int attempt = 1;
        attempt <= 100;
        ++attempt)
    {
        if (FindFrameRateAddresses(
            matrixModule))
        {
            Log(
                "Alle Framerate- und "
                "Timer-Adressen gefunden.");

            return true;
        }

        Sleep(100);
    }

    Log(
        "Fehler: Benoetigte Patterns wurden "
        "auch nach zehn Sekunden nicht gefunden.");

    return false;
}

// ------------------------------------------------------------
// IAT-Hook
// ------------------------------------------------------------

static bool HookImportedFunction(
    HMODULE module,
    const char* functionName,
    void* replacement,
    void** original)
{
    if (module == nullptr ||
        functionName == nullptr ||
        replacement == nullptr ||
        original == nullptr)
    {
        return false;
    }

    BYTE* imageBase =
        reinterpret_cast<BYTE*>(
            module);

    auto dosHeader =
        reinterpret_cast<
        PIMAGE_DOS_HEADER>(
            imageBase);

    if (dosHeader->e_magic !=
        IMAGE_DOS_SIGNATURE)
    {
        return false;
    }

    auto ntHeader =
        reinterpret_cast<
        PIMAGE_NT_HEADERS>(
            imageBase +
            dosHeader->e_lfanew);

    if (ntHeader->Signature !=
        IMAGE_NT_SIGNATURE)
    {
        return false;
    }

    const auto& importDirectory =
        ntHeader->OptionalHeader
        .DataDirectory[
            IMAGE_DIRECTORY_ENTRY_IMPORT];

    if (importDirectory.VirtualAddress == 0)
        return false;

    auto descriptor =
        reinterpret_cast<
        PIMAGE_IMPORT_DESCRIPTOR>(
            imageBase +
            importDirectory
            .VirtualAddress);

    for (;
        descriptor->Name != 0;
        ++descriptor)
    {
        if (descriptor
            ->OriginalFirstThunk == 0)
        {
            continue;
        }

        auto originalThunk =
            reinterpret_cast<
            PIMAGE_THUNK_DATA>(
                imageBase +
                descriptor
                ->OriginalFirstThunk);

        auto firstThunk =
            reinterpret_cast<
            PIMAGE_THUNK_DATA>(
                imageBase +
                descriptor
                ->FirstThunk);

        for (;
            originalThunk
            ->u1.AddressOfData != 0;
            ++originalThunk,
            ++firstThunk)
        {
            if (IMAGE_SNAP_BY_ORDINAL(
                originalThunk
                ->u1.Ordinal))
            {
                continue;
            }

            auto importByName =
                reinterpret_cast<
                PIMAGE_IMPORT_BY_NAME>(
                    imageBase +
                    originalThunk
                    ->u1.AddressOfData);

            const char* importedName =
                reinterpret_cast<
                const char*>(
                    importByName->Name);

            if (lstrcmpiA(
                importedName,
                functionName) != 0)
            {
                continue;
            }

            DWORD oldProtection = 0;

            if (!VirtualProtect(
                &firstThunk
                ->u1.Function,
                sizeof(
                    firstThunk
                    ->u1.Function),
                PAGE_EXECUTE_READWRITE,
                &oldProtection))
            {
                return false;
            }

            *original =
                reinterpret_cast<void*>(
                    firstThunk
                    ->u1.Function);

            firstThunk->u1.Function =
                reinterpret_cast<ULONG_PTR>(
                    replacement);

            DWORD unused = 0;

            VirtualProtect(
                &firstThunk
                ->u1.Function,
                sizeof(
                    firstThunk
                    ->u1.Function),
                oldProtection,
                &unused);

            FlushInstructionCache(
                GetCurrentProcess(),
                &firstThunk
                ->u1.Function,
                sizeof(
                    firstThunk
                    ->u1.Function));

            return true;
        }
    }

    return false;
}

// ------------------------------------------------------------
// Initialisierung
// ------------------------------------------------------------

static DWORD WINAPI InitializationThread(
    LPVOID)
{
    InitializeCriticalSection(
        &g_handleLock);

    InitializeLogPath();

    // Read the same target as WidescreenFix, including after any SFD movie.
    const std::wstring ini = GetModuleDirectory(g_thisModule)
        + L"TheMatrixPathOfNeo.WidescreenFix.ini";
    UINT target = GetPrivateProfileIntW(L"MAIN", L"FrameRate", 60, ini.c_str());
    UINT width = GetPrivateProfileIntW(L"MAIN", L"ResX", 0, ini.c_str());
    UINT height = GetPrivateProfileIntW(L"MAIN", L"ResY", 0, ini.c_str());
    if (width && height) g_screenAspect = float(width)/height;
    if (target == 30 || target == 60 || target == 90 || target == 120 ||
        target == 144 || target == 180 || target == 185)
        gameplayFps = static_cast<float>(target);


    Log("Initialisierung gestartet.");

    HMODULE matrixModule =
        GetModuleHandleW(nullptr);

    if (matrixModule == nullptr)
    {
        Log(
            "Fehler: Matrix3.exe-Modul "
            "wurde nicht gefunden.");

        return 0;
    }

    if (!FindFrameRateAddressesWithRetry(
        matrixModule))
    {
        Log("Initialisierung abgebrochen.");
        return 0;
    }

    const bool createAInstalled =
        HookImportedFunction(
            matrixModule,
            "CreateFileA",
            reinterpret_cast<void*>(
                &HookCreateFileA),
            reinterpret_cast<void**>(
                &g_originalCreateFileA));

    const bool createWInstalled =
        HookImportedFunction(
            matrixModule,
            "CreateFileW",
            reinterpret_cast<void*>(
                &HookCreateFileW),
            reinterpret_cast<void**>(
                &g_originalCreateFileW));

    const bool closeInstalled =
        HookImportedFunction(
            matrixModule,
            "CloseHandle",
            reinterpret_cast<void*>(
                &HookCloseHandle),
            reinterpret_cast<void**>(
                &g_originalCloseHandle));

    if (createAInstalled)
    {
        Log(
            "CreateFileA-Hook installiert.");
    }
    else
    {
        Log(
            "Warnung: CreateFileA-Hook "
            "wurde nicht gefunden.");
    }

    if (createWInstalled)
    {
        Log(
            "CreateFileW-Hook installiert.");
    }
    else
    {
        Log(
            "Hinweis: CreateFileW-Hook "
            "wurde nicht gefunden.");
    }

    if (closeInstalled)
    {
        Log(
            "CloseHandle-Hook installiert.");
    }
    else
    {
        Log(
            "Fehler: CloseHandle-Hook "
            "wurde nicht gefunden.");
    }

    if (!createAInstalled &&
        !createWInstalled)
    {
        Log(
            "Initialisierung abgebrochen: "
            "Kein Datei-Hook vorhanden.");

        return 0;
    }

    if (!closeInstalled)
    {
        Log(
            "Initialisierung abgebrochen: "
            "CloseHandle-Hook fehlt.");

        return 0;
    }

    if (InstallMovieClock(reinterpret_cast<BYTE*>(matrixModule),GetModuleImageSize(matrixModule)))
        Log("SFD clock 60 Hz, timeline 30 Hz");
    else
        Log("Unsupported SFD clock, retaining original player");

    // Jede Spielsitzung startet immer mit dem Gameplay-Fix.
    EnableFullFrameRateFix();

    Log("Initialisierung erfolgreich.");

    Log(
        "F10 schaltet einmalig auf "
        "Vanilla 30 FPS.");

    Log(
        "Eine Rueckschaltung zum Gameplay-Ziel ist "
        "erst nach einem Spielneustart moeglich.");

    bool keyWasDown = false;
    DWORD lastMs = GetTickCount(), lastFrame = *g_frames;
    int samples = 0;

    while (true)
    {
        DWORD now = GetTickCount();
        if (samples < 36 && now - lastMs >= 5000) {
            DWORD frame = *g_frames;
            char msg[144];
            std::snprintf(msg, sizeof(msg),
                "Engine %.1f FPS, step %.1f Hz, ratio %.2f, mode %.0f",
                (frame - lastFrame) * 1000.0 / (now - lastMs),
                *g_measuredRate, *g_liveRatio, *g_liveRate);
            // Scene transitions reset the counter to zero.
            if (frame >= lastFrame && frame - lastFrame < (now-lastMs)) Log(msg);
            lastMs = now;
            lastFrame = frame;
            ++samples;
        }
        const bool keyIsDown =
            (GetAsyncKeyState(
                TOGGLE_KEY) &
                0x8000) != 0;

        if (keyIsDown &&
            !keyWasDown)
        {
            Log("F10 erkannt.");

            ToggleToVanillaMode();
        }

        keyWasDown =
            keyIsDown;

        Sleep(25);
    }
}

// ------------------------------------------------------------
// DLL-Einstiegspunkt
// ------------------------------------------------------------

BOOL APIENTRY DllMain(
    HMODULE module,
    DWORD reason,
    LPVOID)
{
    if (reason ==
        DLL_PROCESS_ATTACH)
    {
        g_thisModule = module;

        DisableThreadLibraryCalls(
            module);

        HANDLE thread =
            CreateThread(
                nullptr,
                0,
                InitializationThread,
                nullptr,
                0,
                nullptr);

        if (thread != nullptr)
        {
            CloseHandle(thread);
        }
    }

    return TRUE;
}

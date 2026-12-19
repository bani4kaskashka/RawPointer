// Raw Pointer: the Windows cursor in Cyberpunk 2077 menus.
//
// In menus the game draws its own cursor at game frame rate, but its position already
// follows the (hidden) Windows cursor. So the Windows cursor can simply stand in for it:
//  - the script side tells us when the game's menu cursor is shown and what it is over;
//  - SetCursor hook: the game's "no cursor" becomes the Windows arrow / hand;
//  - ClipCursor hook: the Windows cursor stays inside the game window meanwhile.
// In-world screens (computers) pin the cursor every frame and map it onto the screen in
// 3D; those are left to the game. Only the exe's import table is patched: no engine
// addresses or byte patterns, so game patches should not break it.

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/ScriptGameInstance.hpp>
#include <Windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace
{
constexpr const char* kVersion = "1.0.0";

// ---------------------------------------------------------------- log (state changes only)
FILE* gLog = nullptr;
SRWLOCK gLogLock = SRWLOCK_INIT;
long gLogBytes = 0;

void Log(const char* fmt, ...)
{
    if (!gLog || gLogBytes > 1024 * 1024)
        return;
    AcquireSRWLockExclusive(&gLogLock);
    SYSTEMTIME t;
    GetLocalTime(&t);
    gLogBytes += std::fprintf(gLog, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list a;
    va_start(a, fmt);
    gLogBytes += std::vfprintf(gLog, fmt, a);
    va_end(a);
    std::fputc('\n', gLog);
    std::fflush(gLog);
    ReleaseSRWLockExclusive(&gLogLock);
}

// ---------------------------------------------------------------- state
enum Shape
{
    Arrow,
    Hand,
    Move,
    No
};

// What each game cursor controller last told us (menus, popups and in-world screens
// each have their own; sometimes two are up at once).
struct Owner
{
    int shape;
    long seq; // when its state last changed
};
SRWLOCK gOwnersLock = SRWLOCK_INIT;
std::unordered_map<void*, Owner> gOwners;
long gSeq = 0;

std::atomic<bool> gActive{false}; // a game menu cursor is up
std::atomic<int> gShape{Arrow};
std::atomic<HWND> gWnd{nullptr};
std::atomic<ULONGLONG> gActiveSince{0}, gLastPin{0};
std::atomic<bool> gWorld{false}; // an in-world screen: the game keeps its own cursor

decltype(&ClipCursor) gOrigClip = nullptr;
decltype(&SetCursor) gOrigSetCursor = nullptr;

// The game window if it is in front (the Windows cursor only matters then).
HWND FrontGameWindow()
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (!fg || !GetWindowThreadProcessId(fg, &pid) || pid != GetCurrentProcessId())
        return nullptr;
    gWnd = fg;
    return fg;
}

// Ask the game's window to run its WM_SETCURSOR code on its own thread; our SetCursor
// hook then swaps its "no cursor" for ours (or lets it hide the cursor again).
void RefreshCursor()
{
    if (HWND h = gWnd.load())
        PostMessageW(h, WM_SETCURSOR, reinterpret_cast<WPARAM>(h), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

bool InCharge()
{
    // An in-world screen ends when the game stops pinning (or its cursor hides).
    if (gWorld.load() && GetTickCount64() - gLastPin.load() > 1000 && gWorld.exchange(false))
        RefreshCursor();
    return gActive.load() && !gWorld.load();
}

// Keep the Windows cursor inside the game window. Compared with the live clip, so it comes
// back after alt-tab.
void Confine(HWND w)
{
    RECT rc, cur;
    GetClientRect(w, &rc);
    MapWindowPoints(w, nullptr, reinterpret_cast<POINT*>(&rc), 2);
    if (!GetClipCursor(&cur) || !EqualRect(&rc, &cur))
        gOrigClip(&rc);
}

void Recompute()
{
    bool active = false;
    int shape = Arrow;
    long latest = -1;
    AcquireSRWLockShared(&gOwnersLock);
    for (auto& [k, o] : gOwners)
        if (o.seq > latest) // two cursors up at once: the one that changed last
        {
            active = true;
            shape = o.shape;
            latest = o.seq;
        }
    ReleaseSRWLockShared(&gOwnersLock);
    bool was = gActive.exchange(active);
    int old = gShape.exchange(shape);
    if (was != active)
    {
        gActiveSince = GetTickCount64();
        gWorld = false;
    }
    if (was != active || old != shape)
        RefreshCursor();
}

// ---------------------------------------------------------------- hooks
BOOL WINAPI HookClipCursor(const RECT* r)
{
    // While its cursor is up the game pins the Windows cursor (zero-size rect) every frame
    // only on in-world screens. A few pins right after a menu opens are normal.
    if (r && r->right == r->left && r->bottom == r->top && gActive.load())
    {
        ULONGLONG now = GetTickCount64();
        gLastPin = now;
        if (!gWorld.load() && now - gActiveSince.load() > 500)
        {
            gWorld = true;
            Log("in-world screen: the game keeps its own cursor");
            RefreshCursor();
        }
    }
    HWND fg = FrontGameWindow();
    if (InCharge() && fg)
    {
        Confine(fg);
        return TRUE;
    }
    return gOrigClip(r);
}

HCURSOR WINAPI HookSetCursor(HCURSOR c)
{
    if (!c && InCharge())
    {
        static const HCURSOR shapes[] = {LoadCursor(nullptr, IDC_ARROW), LoadCursor(nullptr, IDC_HAND),
                                         LoadCursor(nullptr, IDC_SIZEALL), LoadCursor(nullptr, IDC_NO)};
        if (HWND fg = FrontGameWindow())
            Confine(fg);
        c = shapes[gShape.load()];
    }
    return gOrigSetCursor(c);
}

// Swap one entry in Cyberpunk2077.exe's import table. Other modules (CET, RED4ext,
// overlays) keep calling the real functions.
template<class T> bool PatchImport(const char* dll, const char* fn, T hook, T* orig)
{
    auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; d++)
    {
        if (_stricmp(reinterpret_cast<char*>(base + d->Name), dll) != 0 || !d->OriginalFirstThunk)
            continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++)
        {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                continue;
            auto ibn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(ibn->Name, fn) != 0)
                continue;
            DWORD old;
            if (!VirtualProtect(&slots->u1.Function, sizeof(void*), PAGE_READWRITE, &old))
                return false;
            *orig = reinterpret_cast<T>(slots->u1.Function);
            slots->u1.Function = reinterpret_cast<ULONG_PTR>(hook);
            VirtualProtect(&slots->u1.Function, sizeof(void*), old, &old);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- script natives
int ShapeFromContext(RED4ext::CName c)
{
    static const RED4ext::CName hover("Hover"), hold("HoldToComplete"), holdHover("hoverOnHoldToComplete"),
        pan("Pan"), invalid("InvalidAction");
    if (c == hover || c == hold || c == holdHover)
        return Hand;
    if (c == pan)
        return Move;
    if (c == invalid)
        return No;
    return Arrow;
}

// native func RawPointer_Report(owner: ref<IScriptable>, show: Bool, context: CName) -> Void
void Report(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, void*, const RED4ext::rtti::IType*)
{
    RED4ext::Handle<RED4ext::IScriptable> owner;
    bool show = false;
    RED4ext::CName context;
    RED4ext::GetParameter(frame, &owner);
    RED4ext::GetParameter(frame, &show);
    RED4ext::GetParameter(frame, &context);
    frame->code++;
    if (!owner)
        return;
    int shape = ShapeFromContext(context);
    AcquireSRWLockExclusive(&gOwnersLock);
    auto it = gOwners.find(owner.instance);
    if (!show)
        gOwners.erase(owner.instance);
    else if (it == gOwners.end() || it->second.shape != shape)
        gOwners[owner.instance] = {shape, ++gSeq};
    ReleaseSRWLockExclusive(&gOwnersLock);
    Recompute();
}

// native func RawPointer_InCharge() -> Bool: the Windows cursor stands in for the game's right now
void InChargeNative(RED4ext::IScriptable*, RED4ext::CStackFrame* frame, bool* out, const RED4ext::rtti::IType*)
{
    frame->code++;
    if (out)
        *out = InCharge();
}

void PostRegisterTypes()
{
    auto rtti = RED4ext::CRTTISystem::Get();
    RED4ext::CBaseFunction::Flags flags = {.isNative = true, .isStatic = true};

    auto report = RED4ext::CGlobalFunction::Create("RawPointer_Report", "RawPointer_Report", &Report);
    report->flags = flags;
    report->AddParam("handle:IScriptable", "owner");
    report->AddParam("Bool", "show");
    report->AddParam("CName", "context");
    rtti->RegisterFunction(report);

    auto inCharge = RED4ext::CGlobalFunction::Create("RawPointer_InCharge", "RawPointer_InCharge", &InChargeNative);
    inCharge->flags = flags;
    inCharge->SetReturnType("Bool");
    rtti->RegisterFunction(inCharge);
}

std::wstring PluginDir()
{
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&PluginDir), &self);
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring dir(path);
    return dir.substr(0, dir.find_last_of(L"\\/"));
}
} // namespace

RED4EXT_C_EXPORT bool RED4EXT_CALL Main(RED4ext::v1::PluginHandle handle, RED4ext::v1::EMainReason reason,
                                        const RED4ext::v1::Sdk* sdk)
{
    if (reason != RED4ext::v1::EMainReason::Load)
        return true;

    std::wstring dir = PluginDir();
    gLog = _wfsopen((dir + L"\\RawPointer.log").c_str(), L"w", _SH_DENYWR);
    Log("Raw Pointer %s, game %u.%u.%u", kVersion, sdk->runtime->major, sdk->runtime->minor, sdk->runtime->patch);

    // Without both hooks the scripts must not load either, or they would hide the game's
    // cursor with nothing in its place.
    if (!PatchImport("USER32.dll", "ClipCursor", &HookClipCursor, &gOrigClip) ||
        !PatchImport("USER32.dll", "SetCursor", &HookSetCursor, &gOrigSetCursor))
    {
        Log("ERROR: could not hook the game's mouse imports, Raw Pointer stays off");
        return true;
    }
    sdk->scripts->Add(handle, (dir + L"\\scripts").c_str());
    RED4ext::CRTTISystem::Get()->AddPostRegisterCallback(PostRegisterTypes);
    Log("hooks in");
    return true;
}

RED4EXT_C_EXPORT void RED4EXT_CALL Query(RED4ext::v1::PluginInfo* info)
{
    info->name = L"Raw Pointer";
    info->author = L"Raw Pointer contributors";
    info->version = RED4EXT_V1_SEMVER(1, 0, 0);
    // Only the exe's import table and the SDK's script registration are used, so the
    // plugin is not tied to one game patch.
    info->runtime = RED4EXT_V1_RUNTIME_VERSION_INDEPENDENT;
    info->sdk = RED4EXT_V1_SDK_VERSION_CURRENT;
}

RED4EXT_C_EXPORT uint32_t RED4EXT_CALL Supports()
{
    return RED4EXT_API_VERSION_1;
}

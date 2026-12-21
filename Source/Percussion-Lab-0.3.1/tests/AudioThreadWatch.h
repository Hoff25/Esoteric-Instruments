// SPDX-License-Identifier: MIT
// Counts the heap and lock calls this program makes on one thread while it is watched, in Debug and Release.
// The idea is the independent Claude reviewer's: the program's own import table is redirected, so the product, the
// core and JUCE, which are all linked into it, are counted without changing them.
#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

namespace audiothread {
struct Watched { const char* name; bool heap; };
constexpr Watched watched[] = {
    {"malloc", true}, {"calloc", true}, {"realloc", true}, {"free", true}, {"_aligned_malloc", true}, {"_aligned_free", true},
    {"_malloc_dbg", true}, {"_calloc_dbg", true}, {"_realloc_dbg", true}, {"_free_dbg", true}, {"HeapAlloc", true}, {"HeapFree", true},
    {"_Mtx_lock", false}, {"_Cnd_wait", false}, {"EnterCriticalSection", false}, {"AcquireSRWLockExclusive", false},
    {"AcquireSRWLockShared", false}, {"WaitForSingleObject", false}, {"WaitForSingleObjectEx", false}, {"WaitOnAddress", false}, {"Sleep", false},
    {"PostMessageW", false}, {"SendMessageW", false}, {"SetEvent", false}, {"WriteFile", false}, {"CreateFileW", false}, {"OutputDebugStringW", false}};
constexpr std::size_t watchedCount = std::size(watched);

inline thread_local bool watching = false;
inline thread_local long calls[watchedCount]{};
inline void* original[watchedCount]{};

template <std::size_t I>
std::uint64_t counted(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d, std::uint64_t e, std::uint64_t f, std::uint64_t g, std::uint64_t h) {
    if (watching) ++calls[I];
    return reinterpret_cast<decltype(&counted<I>)>(original[I])(a, b, c, d, e, f, g, h); // x64: spare arguments do no harm
}

template <std::size_t... I>
void redirectImports(std::index_sequence<I...>) {
    void* const ours[] = {reinterpret_cast<void*>(&counted<I>)...};
    auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name != 0; ++dll) {
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
        auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk);
        for (; name->u1.AddressOfData != 0; ++name, ++slot) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            const char* text = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name;
            for (std::size_t i = 0; i < watchedCount; ++i) {
                if (std::strcmp(text, watched[i].name) != 0) continue;
                DWORD protection = 0;
                VirtualProtect(&slot->u1.Function, sizeof(void*), PAGE_READWRITE, &protection);
                original[i] = reinterpret_cast<void*>(slot->u1.Function);
                slot->u1.Function = reinterpret_cast<ULONGLONG>(ours[i]);
                VirtualProtect(&slot->u1.Function, sizeof(void*), protection, &protection);
            }
        }
    }
}
inline const bool installed = (redirectImports(std::make_index_sequence<watchedCount>{}), true);

struct Count { long heap = 0, other = 0; std::string names; };

// Runs 'work' on this thread and reports the calls it made.
template <typename Work>
Count watch(Work&& work) {
    std::memset(calls, 0, sizeof calls);
    watching = true;
    work();
    watching = false;
    Count c;
    for (std::size_t i = 0; i < watchedCount; ++i) {
        if (calls[i] == 0) continue;
        (watched[i].heap ? c.heap : c.other) += calls[i];
        c.names += (c.names.empty() ? "" : ", ") + std::string(watched[i].name) + " x" + std::to_string(calls[i]);
    }
    return c;
}
}

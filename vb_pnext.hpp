#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// vb_pnext.hpp — безопасный обход pNext-цепочек (защита от циклов и мусора).
//
// Спецификация Vulkan требует ациклическую цепочку, в которой каждая структура
// встречается не более одного раза (кроме явно разрешённых). Если приложение
// передаёт цепочку с повторным адресом узла (A -> B -> A), каждый уникальный
// узел уже был посещён до повтора, поэтому остановка на повторе не теряет ни
// одной структуры. Обход ограничен VB_PNEXT_MAX_NODES узлами.
// Заголовок не зависит от остального ICD (используется и в тестах, и в shim).
// ─────────────────────────────────────────────────────────────────────────────
#include <vulkan/vulkan_core.h>
#include <cstddef>
#include <cstdio>

#ifndef VB_PNEXT_MAX_NODES
#define VB_PNEXT_MAX_NODES 256
#endif

enum class VbChainStatus { Ok, Cycle, TooLong };

struct VbChainReport {
    VbChainStatus status = VbChainStatus::Ok;
    size_t nodes = 0;              // посещено уникальных узлов
    const void* repeat_from = nullptr;  // узел, чей pNext указывает на уже посещённый
    const void* repeat_to = nullptr;    // повторно встреченный адрес
};

// Обходит цепочку, вызывая fn(node) для каждого уникального узла.
// fn может вернуть false, чтобы прервать обход (статус остаётся Ok).
template <class Node, class Fn>
inline VbChainReport vb_walk_pnext(Node* first, Fn&& fn) {
    VbChainReport r;
    const void* seen[VB_PNEXT_MAX_NODES];
    Node* prev = nullptr;
    for (Node* n = first; n; prev = n, n = n->pNext) {
        for (size_t i = 0; i < r.nodes; ++i) {
            if (seen[i] == n) {
                r.status = VbChainStatus::Cycle;
                r.repeat_from = prev;
                r.repeat_to = n;
                return r;
            }
        }
        if (r.nodes == VB_PNEXT_MAX_NODES) { r.status = VbChainStatus::TooLong; return r; }
        seen[r.nodes++] = n;
        if (!fn(n)) return r;
    }
    return r;
}

inline const char* vb_chain_status_name(VbChainStatus s) {
    switch (s) {
    case VbChainStatus::Ok: return "ok";
    case VbChainStatus::Cycle: return "cycle";
    case VbChainStatus::TooLong: return "too-long";
    }
    return "?";
}

// Печатает цепочку (до первого повтора) в FILE* — для диагностики.
inline VbChainReport vb_dump_pnext(FILE* out, const char* what, const void* head) {
    std::fprintf(out, "[VulkBridge] pNext chain of %s:\n", what);
    VbChainReport r = vb_walk_pnext(static_cast<const VkBaseInStructure*>(head),
        [&](const VkBaseInStructure* n) {
            std::fprintf(out, "  %p sType=%d pNext=%p\n", static_cast<const void*>(n),
                         static_cast<int>(n->sType), static_cast<const void*>(n->pNext));
            return true;
        });
    if (r.status != VbChainStatus::Ok)
        std::fprintf(out, "  !! %s: node %p -> already visited %p\n",
                     vb_chain_status_name(r.status), r.repeat_from, r.repeat_to);
    return r;
}

// Guard для существующих for-циклов:
//   for (auto [n, g] = vb_pnext_begin<T>(head); g.admit(n, __func__); n = n->pNext)
// admit() возвращает false на nullptr, повторном адресе или превышении лимита
// (последние два случая логируются в stderr один раз за цикл).
struct VbPnextGuard {
    const void* seen[VB_PNEXT_MAX_NODES];
    size_t count = 0;
    bool admit(const void* n, const char* where) {
        if (!n) return false;
        for (size_t i = 0; i < count; ++i)
            if (seen[i] == n) {
                std::fprintf(stderr, "[VulkBridge] WARN %s: cyclic pNext chain (node %p repeats after %zu nodes); "
                             "stopping traversal, all unique structures were processed\n", where, n, count);
                return false;
            }
        if (count == VB_PNEXT_MAX_NODES) {
            std::fprintf(stderr, "[VulkBridge] WARN %s: pNext chain longer than %d nodes, truncated\n",
                         where, VB_PNEXT_MAX_NODES);
            return false;
        }
        seen[count++] = n;
        return true;
    }
};
struct VbPnextStart {};
template <class T>
inline auto vb_pnext_begin(const void* head) {
    struct R { T* n; VbPnextGuard g; };
    return R{static_cast<T*>(const_cast<void*>(head)), VbPnextGuard{}};
}

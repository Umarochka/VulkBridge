// Регрессионные тесты pNext (VulkBridge). Часть A — без GPU/X: логика обхода.
// Часть B — vkCreateDevice самого ICD (dlopen, без loader), нужен $DISPLAY;
// без него часть B пропускается. alarm(10) превращает зависание в провал.
#include "../vb_pnext.hpp"
#include <vulkan/vk_icd.h>
#include <dlfcn.h>
#include <unistd.h>
#include <csignal>
#include <cstdlib>
#include <cstring>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static size_t count_guard(const void* head) {
    size_t k = 0;
    for (auto [n, g] = vb_pnext_begin<const VkBaseInStructure>(head); g.admit(n, "test"); n = n->pNext) ++k;
    return k;
}
static VbChainReport walk(const void* head, size_t* k) {
    *k = 0;
    return vb_walk_pnext(static_cast<const VkBaseInStructure*>(head), [&](const VkBaseInStructure*) { ++*k; return true; });
}

static void part_a() {
    size_t k;
    // 1. пустой pNext
    CHECK(walk(nullptr, &k).status == VbChainStatus::Ok && k == 0);
    CHECK(count_guard(nullptr) == 0);
    // 2. линейная цепочка Features2 -> V11 -> V12 (+ неизвестная структура)
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
    CHECK(walk(&f2, &k).status == VbChainStatus::Ok && k == 3);
    VkBaseInStructure unknown{static_cast<VkStructureType>(1000999000), nullptr};
    v12.pNext = &unknown;
    CHECK(walk(&f2, &k).status == VbChainStatus::Ok && k == 4);
    CHECK(count_guard(&f2) == 4);
    // 3. цикл как в Dota 2: V11 -> V12 -> V11
    v12.pNext = &v11; v11.pNext = &v12;
    VbChainReport r = walk(&v11, &k);
    CHECK(r.status == VbChainStatus::Cycle && k == 2 && r.repeat_from == &v12 && r.repeat_to == &v11);
    CHECK(count_guard(&v11) == 2);
    // 4. самоссылка
    VkBaseInStructure self{static_cast<VkStructureType>(1000999001), nullptr}; self.pNext = &self;
    CHECK(walk(&self, &k).status == VbChainStatus::Cycle && k == 1);
    // 5. слишком длинная цепочка
    static VkBaseInStructure big[VB_PNEXT_MAX_NODES + 5];
    for (size_t i = 0; i + 1 < sizeof big / sizeof *big; ++i) big[i].pNext = &big[i + 1];
    CHECK(walk(big, &k).status == VbChainStatus::TooLong && k == VB_PNEXT_MAX_NODES);
}

static int part_b(const char* icd_path) {
    if (!std::getenv("DISPLAY")) { std::puts("part B skipped: no DISPLAY"); return 0; }
    void* h = dlopen(icd_path, RTLD_NOW);
    if (!h) { std::fprintf(stderr, "dlopen %s: %s\n", icd_path, dlerror()); return 1; }
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(h, "vk_icdGetInstanceProcAddr"));
    if (!gipa) return 1;
    auto createInst = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ici.pApplicationInfo = &app;
    VkInstance inst{};
    if (createInst(&ici, nullptr, &inst) != VK_SUCCESS) return 1;
    auto enumPd = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(inst, "vkEnumeratePhysicalDevices"));
    auto createDev = reinterpret_cast<PFN_vkCreateDevice>(gipa(inst, "vkCreateDevice"));
    auto getF2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(gipa(inst, "vkGetPhysicalDeviceFeatures2"));
    auto destroyDev = reinterpret_cast<PFN_vkDestroyDevice>(gipa(inst, "vkDestroyDevice"));
    uint32_t n = 1; VkPhysicalDevice pd{};
    enumPd(inst, &n, &pd);
    CHECK(n == 1 && pd && createDev && getF2 && destroyDev);
    if (!pd || !createDev || !getF2 || !destroyDev) return 1;

    float prio = 1.f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; q.queueCount = 1; q.pQueuePriorities = &prio;
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; ci.queueCreateInfoCount = 1; ci.pQueueCreateInfos = &q;
    auto make = [&](const char* what, VkResult expect) {
        VkDevice d{}; VkResult r = createDev(pd, &ci, nullptr, &d);
        std::printf("  %-40s -> %d\n", what, r);
        CHECK(r == expect);
        if (r == VK_SUCCESS && d) destroyDev(d, nullptr);
    };
    // 6. без дополнительных структур
    make("no pNext", VK_SUCCESS);
    // Features2 -> V11 -> V12: запрос того, что вернул сам драйвер
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
    getF2(pd, &f2);
    CHECK(v12.pNext == nullptr && v11.pNext == &v12);   // драйвер не трогает pNext
    CHECK(v12.samplerMirrorClampToEdge == VK_TRUE && v12.timelineSemaphore == VK_FALSE);
    CHECK(v11.multiview == VK_FALSE);
    ci.pNext = &f2;
    make("Features2 -> V11 -> V12", VK_SUCCESS);
    // неподдерживаемая feature не выдаётся за поддерживаемую
    v12.timelineSemaphore = VK_TRUE;
    make("V12.timelineSemaphore=TRUE", VK_ERROR_FEATURE_NOT_PRESENT);
    v12.timelineSemaphore = VK_FALSE;
    // неизвестная структура
    VkBaseInStructure unknown{static_cast<VkStructureType>(1000999000), nullptr};
    v12.pNext = reinterpret_cast<void*>(&unknown);
    make("... -> unknown sType", VK_SUCCESS);
    // цикл: CreateInfo -> V11 -> V12 -> V11 (дамп из Dota 2)
    ci.pNext = &v11; v12.pNext = &v11;
    make("cycle V11 -> V12 -> V11", VK_SUCCESS);
    return 0;
}

int main(int argc, char** argv) {
    std::signal(SIGALRM, [](int) { std::fputs("FAIL: timeout (infinite pNext loop?)\n", stderr); std::_Exit(2); });
    alarm(10);
    part_a();
    if (argc > 1 && part_b(argv[1]) != 0) ++g_fail;
    std::printf(g_fail ? "vb_pnext_test: %d failure(s)\n" : "vb_pnext_test: OK\n", g_fail);
    return g_fail ? 1 : 0;
}

// Тест переписчика UBO → SSBO на вручную собранном SPIR-V (без glslang/SPIRV-Cross).
#include "../spirv_ubo_to_ssbo.hpp"
#include <cstdio>
#include <cstring>

using namespace vogl_spv;
static int g_fail = 0;
#define EXPECT(c, ...) do { if (!(c)) { ++g_fail; std::fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); std::fprintf(stderr, __VA_ARGS__); std::fputc('\n', stderr);} } while (0)

static void emit(std::vector<uint32_t>& m, uint32_t opc, std::initializer_list<uint32_t> ops) {
    m.push_back((static_cast<uint32_t>(ops.size() + 1) << 16) | opc);
    for (uint32_t o : ops) m.push_back(o);
}

// ids: 1 main, 2 void, 3 fn, 4 float, 5 UBO struct, 6 ptr(Uniform,5), 7 var ubo (set0 bind1),
// 8 PC struct, 9 ptr(PushConstant,8), 10 var pc, 11 uint, 12 const 2, 13 struct (array elem), 14 array[2] of 13,
// 15 ptr(Uniform,14), 16 var array-of-blocks (set0 bind3), 17 label, 18 ptr(Uniform,float) — результат access chain
static std::vector<uint32_t> build(bool share_with_pc) {
    std::vector<uint32_t> m = {0x07230203u, 0x00010000u, 0, 23, 0};
    emit(m, 17, {1});                                   // OpCapability Shader
    emit(m, 14, {0, 1});                                // OpMemoryModel Logical GLSL450
    emit(m, 15, {5, 1, 0x6e69616du, 0});                // OpEntryPoint GLCompute %1 "main"
    emit(m, 16, {1, 17, 1, 1, 1});                      // LocalSize 1 1 1
    // аннотации
    emit(m, 71, {5, 2});                                // Block %5
    emit(m, 72, {5, 0, 35, 0});                         // member 0 Offset 0
    emit(m, 71, {7, 34, 0});                            // DescriptorSet 0
    emit(m, 71, {7, 33, 1});                            // Binding 1
    emit(m, 71, {8, 2});                                // Block %8 (push constants)
    emit(m, 72, {8, 0, 35, 0});
    emit(m, 71, {13, 2});                               // Block %13 (массив блоков)
    emit(m, 72, {13, 0, 35, 0});
    emit(m, 71, {16, 34, 0});
    emit(m, 71, {16, 33, 3});
    // типы
    emit(m, 19, {2});                                   // void
    emit(m, 33, {3, 2});                                // fn
    emit(m, 22, {4, 32});                               // float
    emit(m, 30, {5, 4});                                // struct {float}
    emit(m, 32, {6, kClassUniform, 5});
    emit(m, 59, {6, 7, kClassUniform});
    emit(m, 30, {8, 4});
    emit(m, 32, {9, kClassPushConstant, 8});
    emit(m, 59, {9, 10, kClassPushConstant});
    emit(m, 21, {11, 32, 0});                           // uint
    emit(m, 43, {11, 12, 2});                           // const 2
    emit(m, 30, {13, 4});
    emit(m, 28, {14, 13, 12});                          // array[2] of struct
    emit(m, 32, {15, kClassUniform, 14});
    emit(m, 59, {15, 16, kClassUniform});
    emit(m, 32, {18, kClassUniform, 4});
    if (share_with_pc) {                                // struct %8 (Block, push constants) ещё и как Uniform-блок
        emit(m, 32, {21, kClassUniform, 8});
        emit(m, 59, {21, 22, kClassUniform});
    }
    // функция
    emit(m, 54, {2, 1, 0, 3});
    emit(m, 248, {17});
    emit(m, 253, {});
    emit(m, 56, {});
    return m;
}

static std::vector<std::vector<uint32_t>> decos(const std::vector<uint32_t>& m, uint32_t target) {
    std::vector<std::vector<uint32_t>> r;
    for (size_t i = 5; i < m.size();) {
        const uint32_t wc = m[i] >> 16, opc = m[i] & 0xFFFF;
        if (opc == 71 && m[i + 1] == target) r.emplace_back(m.begin() + i + 2, m.begin() + i + wc);
        i += wc;
    }
    return r;
}
static bool has(const std::vector<std::vector<uint32_t>>& d, uint32_t dec) {
    for (auto& x : d) if (!x.empty() && x[0] == dec) return true;
    return false;
}

int main() {
    // 1. Обычный случай: UBO и массив UBO конвертируются, push constants — нет.
    {
        auto in = build(false), out = in;
        uint32_t n = 0; std::string err;
        EXPECT(rewrite_ubo_to_ssbo(in, &out, &n, &err), "rewrite: %s", err.c_str());
        EXPECT(n == 2, "ожидалось 2 переменных, получено %u", n);
        EXPECT(has(decos(out, 5), kDecBufferBlock) && !has(decos(out, 5), kDecBlock), "UBO struct должен стать BufferBlock");
        EXPECT(has(decos(out, 13), kDecBufferBlock) && !has(decos(out, 13), kDecBlock), "struct массива блоков → BufferBlock");
        EXPECT(has(decos(out, 8), kDecBlock) && !has(decos(out, 8), kDecBufferBlock), "push constants должны остаться Block");
        EXPECT(has(decos(out, 7), kDecNonWritable) && has(decos(out, 16), kDecNonWritable), "NonWritable на переменных");
        EXPECT(has(decos(out, 7), 34) && has(decos(out, 7), 33), "DescriptorSet/Binding должны сохраниться");
        EXPECT(out.size() == in.size() + 6, "размер: +2 инструкции по 3 слова, а не %zd", static_cast<long>(out.size()) - static_cast<long>(in.size()));
        // Member Offset не тронут
        bool off = false;
        for (size_t i = 5; i < out.size();) {
            const uint32_t wc = out[i] >> 16, opc = out[i] & 0xFFFF;
            if (opc == 72 && out[i + 1] == 5 && out[i + 3] == 35 && out[i + 4] == 0) off = true;
            i += wc;
        }
        EXPECT(off, "Offset участника потерян");
        // Новые аннотации стоят ДО первой типовой инструкции (OpTypeVoid = 19)
        size_t first_type = 0, last_nw = 0;
        for (size_t i = 5; i < out.size();) {
            const uint32_t wc = out[i] >> 16, opc = out[i] & 0xFFFF;
            if (opc == 19 && !first_type) first_type = i;
            if (opc == 71 && out[i + 2] == kDecNonWritable) last_nw = i;
            i += wc;
        }
        EXPECT(last_nw && first_type && last_nw < first_type, "NonWritable должен быть в секции аннотаций");
        // Идемпотентность: повторный прогон ничего не меняет
        std::vector<uint32_t> out2; uint32_t n2 = 0;
        EXPECT(rewrite_ubo_to_ssbo(out, &out2, &n2, &err) && n2 == 0 && out2 == out, "повторный прогон должен быть no-op");
    }
    // 2. Конфликт: struct и в Uniform, и в PushConstant → ошибка.
    {
        auto in = build(true);
        std::vector<uint32_t> out; uint32_t n = 0; std::string err;
        EXPECT(!rewrite_ubo_to_ssbo(in, &out, &n, &err), "struct в Uniform и PushConstant одновременно должен давать ошибку");
        EXPECT(err.find("push constants") != std::string::npos, "текст ошибки: %s", err.c_str());
    }
    // 3. Мусор.
    {
        std::vector<uint32_t> bad = {0x07230203u, 0, 0, 1, 0, (0u << 16) | 71}, out; uint32_t n = 0; std::string err;
        EXPECT(!rewrite_ubo_to_ssbo(bad, &out, &n, &err), "битый модуль должен отклоняться");
        std::vector<uint32_t> notspv = {1, 2, 3, 4, 5}; err.clear();
        EXPECT(!rewrite_ubo_to_ssbo(notspv, &out, &n, &err), "не-SPIR-V должен отклоняться");
    }
    // 4. Модуль без UBO — без изменений.
    {
        std::vector<uint32_t> m = {0x07230203u, 0x00010000u, 0, 3, 0};
        emit(m, 17, {1}); emit(m, 14, {0, 1});
        std::vector<uint32_t> out; uint32_t n = 9; std::string err;
        EXPECT(rewrite_ubo_to_ssbo(m, &out, &n, &err) && n == 0 && out == m, "модуль без UBO менять нельзя");
    }
    if (g_fail) { std::printf("spirv_rewrite_test: FAILED (%d)\n", g_fail); return 1; }
    std::printf("spirv_rewrite_test: OK\n");
    return 0;
}

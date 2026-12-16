#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// spirv_ubo_to_ssbo.hpp — переписчик SPIR-V: uniform-блоки → storage-блоки.
//
// Зачем. SPIRV-Cross печатает UBO только в std140 (или scalar/enhanced layouts), а
// Vulkan-шейдеры (особенно из HLSL) часто имеют смещения/страйды, которые std140 не
// выражают («Buffer block cannot be expressed as any of std430, std140, scalar ...»).
// SSBO допускает std430 (массивы скаляров со страйдом 4, vec2 и т.д.), поэтому такой
// блок можно отдать драйверу как `buffer`.
//
// Что делает. Для каждой переменной класса Uniform, чей тип (через массивы) — struct
// с декорацией Block, заменяет декорацию структуры Block → BufferBlock и добавляет
// переменной NonWritable (блок остаётся «только для чтения»). Это старое представление
// SSBO; его применимость ограничена версией SPIR-V. Совместимость с SPIR-V 1.4/1.5
// и новее этим переписчиком не гарантируется. Offset / ArrayStride /
// MatrixStride / DescriptorSet / Binding сохраняются. Push constants (класс
// PushConstant) не затрагиваются.
//
// Модуль только std — тестируется отдельно (tests/spirv_rewrite_test.cpp).
// ─────────────────────────────────────────────────────────────────────────────

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vogl_spv {

namespace op {
constexpr uint32_t Decorate = 71, MemberDecorate = 72, DecorationGroup = 73, GroupDecorate = 74,
                   GroupMemberDecorate = 75, DecorateId = 332, DecorateString = 5632,
                   MemberDecorateString = 5633, TypeArray = 28, TypeRuntimeArray = 29,
                   TypeStruct = 30, TypePointer = 32, Variable = 59;
}
constexpr uint32_t kDecBlock = 2, kDecBufferBlock = 3, kDecNonWritable = 24;
constexpr uint32_t kClassUniform = 2, kClassPushConstant = 9;

inline bool is_annotation(uint32_t opcode) {
    return opcode == op::Decorate || opcode == op::MemberDecorate || opcode == op::DecorationGroup ||
           opcode == op::GroupDecorate || opcode == op::GroupMemberDecorate || opcode == op::DecorateId ||
           opcode == op::DecorateString || opcode == op::MemberDecorateString;
}

// Возвращает false и заполняет *error только при некорректном модуле или конфликте
// (struct одновременно в Uniform- и PushConstant-переменной). *converted — число
// переписанных переменных; если 0, *out == in.
inline bool rewrite_ubo_to_ssbo(const std::vector<uint32_t>& in, std::vector<uint32_t>* out,
                                uint32_t* converted, std::string* error)
{
    *out = in;
    *converted = 0;
    if (in.size() < 5 || in[0] != 0x07230203u) { *error = "не SPIR-V (magic)"; return false; }

    std::unordered_map<uint32_t, uint32_t> ptr_class, ptr_pointee;   // id указателя → класс / тип
    std::unordered_map<uint32_t, uint32_t> array_elem;               // id массива → тип элемента
    std::unordered_set<uint32_t> structs, block_structs, buffer_block_structs, nonwritable_vars;
    struct Var { uint32_t id, ptr_type, cls; };
    std::vector<Var> vars;
    size_t annotation_end = 5;

    for (size_t i = 5; i < in.size();) {
        const uint32_t wc = in[i] >> 16, opc = in[i] & 0xFFFFu;
        if (wc == 0 || i + wc > in.size()) { *error = "битая длина инструкции SPIR-V"; return false; }
        const uint32_t* w = &in[i];
        switch (opc) {
        case op::TypePointer:      if (wc >= 4) { ptr_class[w[1]] = w[2]; ptr_pointee[w[1]] = w[3]; } break;
        case op::TypeArray:        if (wc >= 4) array_elem[w[1]] = w[2]; break;
        case op::TypeRuntimeArray: if (wc >= 3) array_elem[w[1]] = w[2]; break;
        case op::TypeStruct:       if (wc >= 2) structs.insert(w[1]); break;
        case op::Variable:         if (wc >= 4) vars.push_back({w[2], w[1], w[3]}); break;
        case op::Decorate:
            if (wc >= 3) {
                if (w[2] == kDecBlock) block_structs.insert(w[1]);
                else if (w[2] == kDecBufferBlock) buffer_block_structs.insert(w[1]);
                else if (w[2] == kDecNonWritable) nonwritable_vars.insert(w[1]);
            }
            break;
        default: break;
        }
        if (is_annotation(opc)) annotation_end = i + wc;
        i += wc;
    }

    auto block_of = [&](uint32_t ptr_type) -> uint32_t {      // 0, если это не блок
        auto p = ptr_pointee.find(ptr_type);
        if (p == ptr_pointee.end()) return 0;
        uint32_t t = p->second;
        for (int depth = 0; depth < 8; ++depth) {              // массивы блоков
            auto a = array_elem.find(t);
            if (a == array_elem.end()) break;
            t = a->second;
        }
        return structs.count(t) ? t : 0;
    };

    std::unordered_set<uint32_t> convert_structs, push_structs;
    std::vector<uint32_t> convert_vars;
    for (const Var& v : vars) {
        const uint32_t s = block_of(v.ptr_type);
        if (!s) continue;
        if (v.cls == kClassPushConstant) push_structs.insert(s);
        else if (v.cls == kClassUniform && block_structs.count(s) && !buffer_block_structs.count(s)) {
            convert_structs.insert(s);
            convert_vars.push_back(v.id);
        }
    }
    for (uint32_t s : convert_structs) {
        if (push_structs.count(s)) {
            *error = "struct %" + std::to_string(s) + " используется и как Uniform-блок, и как push constants";
            return false;
        }
    }
    if (convert_vars.empty()) return true;

    // 1) Block → BufferBlock.
    for (size_t i = 5; i < out->size();) {
        const uint32_t wc = (*out)[i] >> 16, opc = (*out)[i] & 0xFFFFu;
        if (opc == op::Decorate && wc >= 3 && (*out)[i + 2] == kDecBlock && convert_structs.count((*out)[i + 1]))
            (*out)[i + 2] = kDecBufferBlock;
        i += wc;
    }
    // 2) NonWritable для переменных (после последней аннотации).
    std::vector<uint32_t> extra;
    for (uint32_t id : convert_vars) {
        if (nonwritable_vars.count(id)) continue;
        extra.push_back((3u << 16) | op::Decorate);
        extra.push_back(id);
        extra.push_back(kDecNonWritable);
    }
    out->insert(out->begin() + static_cast<std::ptrdiff_t>(annotation_end), extra.begin(), extra.end());
    *converted = static_cast<uint32_t>(convert_vars.size());
    return true;
}

} // namespace vogl_spv

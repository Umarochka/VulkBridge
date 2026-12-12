#pragma once
#include "vogl_objects.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// gl_enums.hpp — преобразование перечислений Vulkan в перечисления OpenGL
// ─────────────────────────────────────────────────────────────────────────────

inline GLenum vogl_gl_compare_op(VkCompareOp op) {
    switch (op) {
    case VK_COMPARE_OP_NEVER:            return GL_NEVER;
    case VK_COMPARE_OP_LESS:             return GL_LESS;
    case VK_COMPARE_OP_EQUAL:            return GL_EQUAL;
    case VK_COMPARE_OP_LESS_OR_EQUAL:    return GL_LEQUAL;
    case VK_COMPARE_OP_GREATER:          return GL_GREATER;
    case VK_COMPARE_OP_NOT_EQUAL:        return GL_NOTEQUAL;
    case VK_COMPARE_OP_GREATER_OR_EQUAL: return GL_GEQUAL;
    default:                             return GL_ALWAYS;
    }
}

inline GLenum vogl_gl_blend_factor(VkBlendFactor f) {
    switch (f) {
    case VK_BLEND_FACTOR_ZERO:                      return GL_ZERO;
    case VK_BLEND_FACTOR_ONE:                       return GL_ONE;
    case VK_BLEND_FACTOR_SRC_COLOR:                 return GL_SRC_COLOR;
    case VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR:       return GL_ONE_MINUS_SRC_COLOR;
    case VK_BLEND_FACTOR_DST_COLOR:                 return GL_DST_COLOR;
    case VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR:       return GL_ONE_MINUS_DST_COLOR;
    case VK_BLEND_FACTOR_SRC_ALPHA:                 return GL_SRC_ALPHA;
    case VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:       return GL_ONE_MINUS_SRC_ALPHA;
    case VK_BLEND_FACTOR_DST_ALPHA:                 return GL_DST_ALPHA;
    case VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA:       return GL_ONE_MINUS_DST_ALPHA;
    case VK_BLEND_FACTOR_CONSTANT_COLOR:            return GL_CONSTANT_COLOR;
    case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR:  return GL_ONE_MINUS_CONSTANT_COLOR;
    case VK_BLEND_FACTOR_CONSTANT_ALPHA:            return GL_CONSTANT_ALPHA;
    case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA:  return GL_ONE_MINUS_CONSTANT_ALPHA;
    case VK_BLEND_FACTOR_SRC_ALPHA_SATURATE:        return GL_SRC_ALPHA_SATURATE;
    case VK_BLEND_FACTOR_SRC1_COLOR:                return GL_SRC1_COLOR;
    case VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR:      return GL_ONE_MINUS_SRC1_COLOR;
    case VK_BLEND_FACTOR_SRC1_ALPHA:                return GL_SRC1_ALPHA;
    case VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA:      return GL_ONE_MINUS_SRC1_ALPHA;
    default:                                        return GL_ONE;
    }
}

inline GLenum vogl_gl_blend_op(VkBlendOp op) {
    switch (op) {
    case VK_BLEND_OP_ADD:              return GL_FUNC_ADD;
    case VK_BLEND_OP_SUBTRACT:         return GL_FUNC_SUBTRACT;
    case VK_BLEND_OP_REVERSE_SUBTRACT: return GL_FUNC_REVERSE_SUBTRACT;
    case VK_BLEND_OP_MIN:              return GL_MIN;
    case VK_BLEND_OP_MAX:              return GL_MAX;
    default:                           return GL_FUNC_ADD;
    }
}

inline GLenum vogl_gl_stencil_op(VkStencilOp op) {
    switch (op) {
    case VK_STENCIL_OP_KEEP:                return GL_KEEP;
    case VK_STENCIL_OP_ZERO:                return GL_ZERO;
    case VK_STENCIL_OP_REPLACE:             return GL_REPLACE;
    case VK_STENCIL_OP_INCREMENT_AND_CLAMP: return GL_INCR;
    case VK_STENCIL_OP_DECREMENT_AND_CLAMP: return GL_DECR;
    case VK_STENCIL_OP_INVERT:              return GL_INVERT;
    case VK_STENCIL_OP_INCREMENT_AND_WRAP:  return GL_INCR_WRAP;
    case VK_STENCIL_OP_DECREMENT_AND_WRAP:  return GL_DECR_WRAP;
    default:                                return GL_KEEP;
    }
}

inline GLenum vogl_gl_logic_op(VkLogicOp op) {
    switch (op) {
    case VK_LOGIC_OP_CLEAR:         return GL_CLEAR;
    case VK_LOGIC_OP_AND:           return GL_AND;
    case VK_LOGIC_OP_AND_REVERSE:   return GL_AND_REVERSE;
    case VK_LOGIC_OP_COPY:          return GL_COPY;
    case VK_LOGIC_OP_AND_INVERTED:  return GL_AND_INVERTED;
    case VK_LOGIC_OP_NO_OP:         return GL_NOOP;
    case VK_LOGIC_OP_XOR:           return GL_XOR;
    case VK_LOGIC_OP_OR:            return GL_OR;
    case VK_LOGIC_OP_NOR:           return GL_NOR;
    case VK_LOGIC_OP_EQUIVALENT:    return GL_EQUIV;
    case VK_LOGIC_OP_INVERT:        return GL_INVERT;
    case VK_LOGIC_OP_OR_REVERSE:    return GL_OR_REVERSE;
    case VK_LOGIC_OP_COPY_INVERTED: return GL_COPY_INVERTED;
    case VK_LOGIC_OP_OR_INVERTED:   return GL_OR_INVERTED;
    case VK_LOGIC_OP_NAND:          return GL_NAND;
    case VK_LOGIC_OP_SET:           return GL_SET;
    default:                        return GL_COPY;
    }
}

inline GLenum vogl_gl_topology(VkPrimitiveTopology t) {
    switch (t) {
    case VK_PRIMITIVE_TOPOLOGY_POINT_LIST:                    return GL_POINTS;
    case VK_PRIMITIVE_TOPOLOGY_LINE_LIST:                     return GL_LINES;
    case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP:                    return GL_LINE_STRIP;
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:                 return GL_TRIANGLES;
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:                return GL_TRIANGLE_STRIP;
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN:                  return GL_TRIANGLE_FAN;
    case VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY:      return GL_LINES_ADJACENCY;
    case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY:     return GL_LINE_STRIP_ADJACENCY;
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY:  return GL_TRIANGLES_ADJACENCY;
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY: return GL_TRIANGLE_STRIP_ADJACENCY;
    case VK_PRIMITIVE_TOPOLOGY_PATCH_LIST:                    return GL_PATCHES;
    default:                                                  return GL_TRIANGLES;
    }
}

inline GLenum vogl_gl_address_mode(VkSamplerAddressMode m) {
    switch (m) {
    case VK_SAMPLER_ADDRESS_MODE_REPEAT:               return GL_REPEAT;
    case VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT:      return GL_MIRRORED_REPEAT;
    case VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE:        return GL_CLAMP_TO_EDGE;
    case VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER:      return GL_CLAMP_TO_BORDER;
    case VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE: return GL_MIRROR_CLAMP_TO_EDGE;
    default:                                           return GL_REPEAT;
    }
}

inline GLenum vogl_gl_swizzle(VkComponentSwizzle s, GLenum identity) {
    switch (s) {
    case VK_COMPONENT_SWIZZLE_ZERO: return GL_ZERO;
    case VK_COMPONENT_SWIZZLE_ONE:  return GL_ONE;
    case VK_COMPONENT_SWIZZLE_R:    return GL_RED;
    case VK_COMPONENT_SWIZZLE_G:    return GL_GREEN;
    case VK_COMPONENT_SWIZZLE_B:    return GL_BLUE;
    case VK_COMPONENT_SWIZZLE_A:    return GL_ALPHA;
    default:                        return identity;
    }
}

#ifndef BLEED_RENDERER_ABI_H
#define BLEED_RENDERER_ABI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct DrawRect {
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t rgba8;
    uint32_t z;
} DrawRect;
_Static_assert(sizeof(DrawRect) == 24, "DrawRect: size");
_Static_assert(_Alignof(DrawRect) == 4, "DrawRect: align");
_Static_assert(offsetof(DrawRect, x) == 0, "DrawRect.x: offset");
_Static_assert(offsetof(DrawRect, y) == 4, "DrawRect.y: offset");
_Static_assert(offsetof(DrawRect, width) == 8, "DrawRect.width: offset");
_Static_assert(offsetof(DrawRect, height) == 12, "DrawRect.height: offset");
_Static_assert(offsetof(DrawRect, rgba8) == 16, "DrawRect.rgba8: offset");
_Static_assert(offsetof(DrawRect, z) == 20, "DrawRect.z: offset");

typedef struct DrawQuad {
    uint64_t buffer_id;
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t opacity;
    uint32_t z;
} DrawQuad;
_Static_assert(sizeof(DrawQuad) == 32, "DrawQuad: size");
_Static_assert(_Alignof(DrawQuad) == 8, "DrawQuad: align");
_Static_assert(offsetof(DrawQuad, buffer_id) == 0, "DrawQuad.buffer_id: offset");
_Static_assert(offsetof(DrawQuad, x) == 8, "DrawQuad.x: offset");
_Static_assert(offsetof(DrawQuad, y) == 12, "DrawQuad.y: offset");
_Static_assert(offsetof(DrawQuad, width) == 16, "DrawQuad.width: offset");
_Static_assert(offsetof(DrawQuad, height) == 20, "DrawQuad.height: offset");
_Static_assert(offsetof(DrawQuad, opacity) == 24, "DrawQuad.opacity: offset");
_Static_assert(offsetof(DrawQuad, z) == 28, "DrawQuad.z: offset");

typedef struct HudGlyphQuad {
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t glyph_index;
    uint32_t rgba8;
    uint32_t z;
} HudGlyphQuad;
_Static_assert(sizeof(HudGlyphQuad) == 28, "HudGlyphQuad: size");
_Static_assert(_Alignof(HudGlyphQuad) == 4, "HudGlyphQuad: align");
_Static_assert(offsetof(HudGlyphQuad, x) == 0, "HudGlyphQuad.x: offset");
_Static_assert(offsetof(HudGlyphQuad, y) == 4, "HudGlyphQuad.y: offset");
_Static_assert(offsetof(HudGlyphQuad, width) == 8, "HudGlyphQuad.width: offset");
_Static_assert(offsetof(HudGlyphQuad, height) == 12, "HudGlyphQuad.height: offset");
_Static_assert(offsetof(HudGlyphQuad, glyph_index) == 16, "HudGlyphQuad.glyph_index: offset");
_Static_assert(offsetof(HudGlyphQuad, rgba8) == 20, "HudGlyphQuad.rgba8: offset");
_Static_assert(offsetof(HudGlyphQuad, z) == 24, "HudGlyphQuad.z: offset");

typedef struct OutputDrawHeader {
    uint64_t output_id;
    uint32_t width;
    uint32_t height;
    uint32_t rect_count;
    uint32_t quad_count;
    uint32_t glyph_count;
} OutputDrawHeader;
_Static_assert(sizeof(OutputDrawHeader) == 32, "OutputDrawHeader: size");
_Static_assert(_Alignof(OutputDrawHeader) == 8, "OutputDrawHeader: align");
_Static_assert(offsetof(OutputDrawHeader, output_id) == 0, "OutputDrawHeader.output_id: offset");
_Static_assert(offsetof(OutputDrawHeader, width) == 8, "OutputDrawHeader.width: offset");
_Static_assert(offsetof(OutputDrawHeader, height) == 12, "OutputDrawHeader.height: offset");
_Static_assert(offsetof(OutputDrawHeader, rect_count) == 16, "OutputDrawHeader.rect_count: offset");
_Static_assert(offsetof(OutputDrawHeader, quad_count) == 20, "OutputDrawHeader.quad_count: offset");
_Static_assert(offsetof(OutputDrawHeader, glyph_count) == 24, "OutputDrawHeader.glyph_count: offset");

#endif

#ifndef LR2_RENDERENUMS_H
#define LR2_RENDERENUMS_H

// LR2.MAP names both enum types. Enumerator spellings are [inferred].
// The PC and PAL race-light draw select 5 before particle setup and 6 after the last submission.
enum eRenderPipeline {
    RENDER_PIPELINE_0 = 0,   // cParticleManager::Render resets the pipeline first [inferred spelling]
    RENDER_PIPELINE_BEGIN_PARTICLES = 5,
    RENDER_PIPELINE_END_PARTICLES = 6,
    // PAL SetRenderPipeline maps 14 to the closing phase for the currently open pipeline.
    RENDER_PIPELINE_END_CURRENT = 14
};

// cPS2Renderer::SetTransparency on PC disables blending for 0 and
// selects D3DBLEND_ONE for both source and destination for 4.
enum eTransparencyType {
    TRANSPARENCY_OPAQUE = 0,
    TRANSPARENCY_ADDITIVE = 4
};

// LR2.MAP attests the type; numeric enumerator spelling is [inferred].
enum eMapType { MAP_TYPE_0 = 0 };

// Type attested by the render-cache Add methods. Enumerator spelling [inferred].
enum eRenderType { RENDER_TYPE_0 = 0, RENDER_TYPE_1 = 1, RENDER_TYPE_2 = 2 };   // 2: cScriptTrigger::Render marker

// LR2.MAP names the type; zero clears the modifier in CreateRenderSetup.
// Enumerator spelling is inferred.
enum eTextureModifier { TEXTURE_MODIFIER_NONE = 0 };

// LR2.MAP names the primitive-type enum; the PS2 GetNumIndices switch accepts
// six values (0..5). The original enumerator spellings are not in the map.
enum ePrimitiveType {
    PRIMITIVE_TYPE_0 = 0,
    PRIMITIVE_TYPE_1 = 1,
    PRIMITIVE_TYPE_2 = 2,
    PRIMITIVE_TYPE_3 = 3,
    PRIMITIVE_TYPE_4 = 4,
    PRIMITIVE_TYPE_5 = 5
};

#endif

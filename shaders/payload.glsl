// Shared by every ray tracing stage: the hit payload and the material ids.
// Payloads on the same location are shared memory, so every stage must see
// the identical struct -- hence one definition included everywhere.
#ifndef PAYLOAD_GLSL
#define PAYLOAD_GLSL

// Material ids (Material enum in src/mechanism.h).
const int MAT_SOLID = 1;   // diffuse, with an optional mirror share
const int MAT_GLASS = 2;
const int MAT_LAMP  = 3;   // the key light: sampled directly (shadow rays / next event estimation)
const int MAT_PANEL = 4;   // other emitters (ceiling panels): found by the paths themselves

// Procedural surface patterns of solid materials (Pattern enum in src/mechanism.h).
const int PATTERN_NONE  = 0;
const int PATTERN_HOLES = 1;   // optical breadboard: threaded holes on a square grid
const int PATTERN_TILES = 2;   // square tiles with grout lines
const int PATTERN_WALL  = 3;   // tiles up to a wainscot, paint above

struct HitPayload {
    vec3  hitPos;
    vec3  normal;        // faces against the incoming ray
    vec3  albedo;
    float reflectivity;  // mirror share of a solid; radiance of a panel
    float matId;         // MAT_*
    float t;             // < 0 means miss
    float frontFace;     // 1 = ray hit the outer surface, 0 = inside
    float pattern;       // PATTERN_*
    float patternScale;  // grid pitch of the pattern, world units
};

#endif

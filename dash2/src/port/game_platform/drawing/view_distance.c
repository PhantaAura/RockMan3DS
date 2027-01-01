/* The view distance and the detail levels, for the drawing only, the simple models' two tests, and the room the
   drawing memory needs for them */

#include <stdint.h>
#include <string.h>

#include "entity.h"
#include "game_globals.h"
#include "gameplay_state.h"
#include "main_draw_commands.h"
#include "main_game_loop.h"
#include "map_drawing.h"
#include "model_animation.h"
#include "model_resource.h"
#include "scene_geometry_packets.h"

/* SDL's, declared here because the game's headers don't mix with the system's */
void SDL_Log(const char *format, ...);

/* The farther view reaches 4 times the game's distance, the game's own in caves and ruins */
#ifdef __3DS__
int g_fartherView = 0;
#define kSceneDepths 0x1000
#define kGameplayPacketBytes 0x60000
#else
int g_fartherView = 1;
#define kSceneDepths 0x4000
#define kGameplayPacketBytes 0x400000
#endif
static uint32_t s_drawingMemory[2 * kGameplayPacketBytes / 4 + 2 * kSceneDepths];
#define kDrawingMemory ((uint8_t *)s_drawingMemory)
#define kSceneOrderingTables (s_drawingMemory + 2 * kGameplayPacketBytes / 4)
/* 4 times the game's largest distance, in the depths shapes are drawn at, so the 0x800 depths left before the table's
   end hold how far a shape reaches past the point it is tested at */
#define kFarthestView (4 * 0xE00)

/* The game's own gameplay area (bank 0) */
static int s_gameAreaBytes;

/* Whether the farther view fits the frame's packet area, worked out once a frame */
static int s_frameChecked, s_fartherFits;
/* The area the log last named for not fitting */
static int s_shortStage = -1, s_shortArea = -1;

uint32_t *SceneOrderingTable(int buffer)
{
    return kSceneOrderingTables + (buffer & 1) * kSceneDepths;
}

const void *DrawingMemory(size_t *bytes)
{
    *bytes = sizeof(s_drawingMemory);
    return s_drawingMemory;
}

int SceneDepths(void)
{
    return kSceneDepths;
}

static int farther_distance(int distance)
{
    /* The view is tested in the map's units, which are drawn shifted up by its scale */
    const int farthest = kFarthestView >> g_mapScaleShift;
    int farther;
    if (!g_fartherView || distance <= 0 || distance >= farthest) {
        return distance;
    }
    /* The areas of caves and ruins fade to black, the others to 0x404040 gray (their MapRenderSettings) */
    if (g_geometry.fc[0] == 0 && g_geometry.fc[1] == 0 && g_geometry.fc[2] == 0) {
        return distance;
    }
    farther = distance * 4;
    return farther < farthest ? farther : farthest;
}

/* Every polygon of a model's mesh at one detail, `parts` parts of 16 bytes that start with their triangle and quad
   counts, as DrawMesh writes them */
static int mesh_bytes(const uint8_t *mesh, int parts)
{
    int bytes = 0, part;
    for (part = 0; part < parts; part++, mesh += 0x10) {
        bytes += mesh[0] * (int)sizeof(MapTileTrianglePacket) + mesh[1] * (int)sizeof(MapTileQuadPacket);
    }
    return bytes;
}

/* A model's largest mesh of its 3 details */
static int model_bytes(const uint8_t *model, const int parts[3])
{
    ModelResourceDescriptor descriptor;
    uint32_t meshes[3];
    int most = 0, detail;
    memcpy(&descriptor, model, sizeof(descriptor));
    meshes[0] = descriptor.highMeshOffset;
    meshes[1] = descriptor.mediumMeshOffset;
    meshes[2] = descriptor.lowMeshOffset;
    for (detail = 0; detail < 3; detail++) {
        const int bytes = mesh_bytes(g_modelData + meshes[detail], parts[detail]);
        most = bytes > most ? bytes : most;
    }
    return most;
}

/* The models DrawEntities and DrawMenuActors draw this frame */
static int drawn_model_bytes(void)
{
    static const int one_part[3] = {1, 1, 1};
    int bytes = 0, i;
    for (i = 0; i < (int)(sizeof(g_actors) / sizeof(g_actors[0])); i++) {
        const Actor *actor = &g_actors[i];
        if (((signed char)actor->flags & actor->engineFlags & 2) != 0) {
            const int parts[3] = {actor->partCount, actor->mediumPartCount, actor->lowPartCount};
            bytes += model_bytes(actor->model, parts);
        }
    }
    for (i = 0; i < (int)(sizeof(g_models) / sizeof(g_models[0])); i++) {
        if (((signed char)g_models[i].flags & g_models[i].engineFlags & 2) != 0) {
            bytes += model_bytes(g_models[i].model, one_part);
        }
    }
    for (i = 0; i < (int)(sizeof(g_effects) / sizeof(g_effects[0])); i++) {
        if (((signed char)g_effects[i].flags & g_effects[i].engineFlags & 6) == 6) {
            bytes += model_bytes(g_effects[i].model, one_part);
        }
    }
    for (i = 0; i < (int)(sizeof(g_objects) / sizeof(g_objects[0])); i++) {
        if (((signed char)g_objects[i].flags & g_objects[i].engineFlags & 6) == 6) {
            bytes += model_bytes(g_objects[i].model, one_part);
        }
    }
    return bytes;
}

/* Worked out at the frame's first farther distance, once the objects have moved. All the game draws besides the map,
   the models and the shadows fits its own area, widened with the screen like its 2D. */
static int farther_fits(void)
{
    int written, map, models, rest;
    if (s_frameChecked) {
        return s_fartherFits;
    }
    s_frameChecked = 1;
    written = (int)((uintptr_t)g_nextPacket -
                    (uintptr_t)g_primPacketAreas[g_primPacketBank & 3][g_drawBufferIndex & 1]);
    map = MostMapPacketBytes();
    models = drawn_model_bytes();
    rest = QUEUED_SHADOW_COUNT * (int)sizeof(POLY_FT4) + s_gameAreaBytes * (160 + g_screenExtraWidth) / 160;
    s_fartherFits = written + map + models + rest <= kGameplayPacketBytes;
    if (!s_fartherFits && (g_gameplayState.location.bytes.stage != s_shortStage ||
                           g_gameplayState.location.bytes.area != s_shortArea)) {
        s_shortStage = g_gameplayState.location.bytes.stage;
        s_shortArea = g_gameplayState.location.bytes.area;
        SDL_Log("The farther view keeps the game's distance in stage %02X area %d: its packets could take %d bytes "
                "(%d written, the map %d, the models %d, the rest %d) of %d",
                s_shortStage, s_shortArea, written + map + models + rest, written, map, models, rest,
                kGameplayPacketBytes);
    }
    return s_fartherFits;
}

void ViewDistanceFrameStart(void)
{
    s_frameChecked = 0;
}

int FarthestViewDistance(int distance)
{
    return farther_distance(distance);
}

int ViewDistance(int distance)
{
    const int farther = farther_distance(distance);
    return farther > distance && farther_fits() ? farther : distance;
}

/* Whether the model test in progress takes the farther view's distance and a wide screen's sides */
static int s_fullModelTest;
/* The matrix the game left a model only the second test draws */
static EntityMatrix s_gameMatrix;
static int s_gameMatrixKept;

int ModelTestDistance(int distance)
{
    return s_fullModelTest ? ViewDistance(distance) : distance;
}

int ModelSideTest(int x, int offset, int span)
{
    return s_fullModelTest ? IN_WIDE_RANGE(x, offset, span) : (uint16_t)(x + offset) <= span;
}

void UseGameView(void)
{
    s_fullModelTest = 0;
}

int UseFullView(void)
{
    s_fullModelTest = 1;
    return g_fartherView || g_screenExtraWidth > 0;
}

int KeepModelMatrix(const Model *model)
{
    s_gameMatrix = model->matrix;
    s_gameMatrixKept = 1;
    return 1;
}

void PutBackModelMatrix(Model *model)
{
    if (s_gameMatrixKept) {
        model->matrix = s_gameMatrix;
        s_gameMatrixKept = 0;
    }
}

int DetailDistance(int distance)
{
    return g_fartherView ? distance * 4 : distance;
}

int ViewScale256(int distance)
{
    return distance > 0 ? farther_distance(distance) * 256 / distance : 256;
}

/* The packets' areas, 30 times as large as the game's gameplay ones. They lie outside the memory the game loads into,
   so every bank uses them. */
void UseLargeDrawingAreas(void)
{
    int bank;
    s_gameAreaBytes = (int)(g_primPacketAreas[0][1] - g_primPacketAreas[0][0]);
    for (bank = 0; bank < 4; ++bank) {
        g_primPacketAreas[bank][0] = kDrawingMemory;
        g_primPacketAreas[bank][1] = kDrawingMemory + kGameplayPacketBytes;
    }
}

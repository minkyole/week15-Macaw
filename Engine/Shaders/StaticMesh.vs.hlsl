#define MacawInstanced 1
#define MACAW_STATIC_LIGHTMAP_UV 1
#include "MeshVertex.hlsli"

FPixelInput VertexMain(FMeshVertexInput Input) {
    return BuildPixelInput(Input);
}

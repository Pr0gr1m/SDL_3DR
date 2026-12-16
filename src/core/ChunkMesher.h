#ifndef SDL1_CHUNKMESHER_H
#define SDL1_CHUNKMESHER_H
#include <vector>

#include "Chunk.h"
#include "ObjectsManager.h"
#include "Vertex3D.h"

///Generate LOD mesh for a LOD level (LOD level is in range [0, inf))
[[nodiscard]] Mesh generateMeshLOD(const Mesh *mesh, int lod);

///Builds the chunk-local triangle list (12 triangles per block) of the chunk
[[nodiscard]] std::vector<Vertex3D> buildChunkMesh(const Chunk<ObjectsManager::chunkSizeXYZ> &chunk);

#endif //SDL1_CHUNKMESHER_H

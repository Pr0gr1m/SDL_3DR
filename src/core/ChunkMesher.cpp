#include "ChunkMesher.h"

#include <array>

#include "Face.h"

namespace {
    ///Neighbor cell offset per face direction, in the same order as the faces: +Y, -Y, +X, -X, +Z, -Z
    constexpr std::array<std::array<int, 3>, 6> kNeighborOffsets = {
        {{0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}
    };

    ///Indices into the block's eight corners of the two triangles of each face direction
    constexpr std::array<std::array<std::array<int, 3>, 2>, 6> kFaceCorners = {
        {
            {{{4, 5, 6}, {4, 6, 7}}}, // top, +Y
            {{{0, 2, 1}, {0, 3, 2}}}, // bottom, -Y
            {{{3, 7, 6}, {3, 6, 2}}}, // right, +X
            {{{0, 1, 5}, {0, 5, 4}}}, // left, -X
            {{{1, 2, 6}, {1, 6, 5}}}, // front, +Z
            {{{0, 4, 7}, {0, 7, 3}}} // back, -Z
        }
    };
}

std::vector<Vertex3D> buildChunkMesh(const Chunk<ChunkManager::chunkSizeXYZ> &chunk, const ChunkManager &chunkManager) {
    std::vector<Vertex3D> vertices;

    for (int y = 0; y < ChunkManager::chunkSizeXYZ; y += 1) {
        for (int z = 0; z < ChunkManager::chunkSizeXYZ; z += 1) {
            for (int x = 0; x < ChunkManager::chunkSizeXYZ; x += 1) {
                if (!chunk.blocks[chunk.blockIndex(x, y, z)].has_value()) continue;

                auto objectAt = chunk.Get(Vector(x, y, z))->value();
                auto objectAtMesh = objectAt.mesh;

                for (size_t i = 0; i < objectAtMesh->numTriangles; i += 1) {
                    Int3 triangle = objectAtMesh->triangles[i];

                    Vector vA = objectAtMesh->verticies[triangle.a];
                    Vector vB = objectAtMesh->verticies[triangle.b];
                    Vector vC = objectAtMesh->verticies[triangle.c];

                    Face face(vA, vB, vC);
                    face += objectAt.Position;

                    for (const auto &vertex: face.GetFaceDrawCallVerticies()) {
                        vertices.push_back(vertex);
                    }
                }
            }
        }
    }

    return vertices;
}

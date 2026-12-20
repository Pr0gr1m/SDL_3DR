#include "ChunkMesher.h"
#include <cmath>
#include <list>
#include <vector>

#include "Chunk.h"
#include "Face.h"
#include "ObjectsManager.h"

//also make it static since it is only needed here
static constexpr float neededPercentage = 0; //0.35f; // = 35% of verticies in area compared to average number of verticies per area cuz thats how lod works

Mesh generateMeshLOD(Mesh *mesh, int lod) {
    if (mesh == nullptr) return Mesh{};
    if (mesh->numVerticies == 0 || mesh->numTriangles == 0) return Mesh{};
    if (lod == 0) return *mesh;

    if (mesh->lod1Mesh != nullptr) {
        return *mesh->lod1Mesh;
    }

    //Bounding box
    Vector minBound = mesh->verticies[0];
    Vector maxBound = mesh->verticies[0];
    for (size_t i = 1; i < mesh->numVerticies; ++i) {
        minBound.x = std::min(minBound.x, mesh->verticies[i].x);
        minBound.y = std::min(minBound.y, mesh->verticies[i].y);
        minBound.z = std::min(minBound.z, mesh->verticies[i].z);
        maxBound.x = std::max(maxBound.x, mesh->verticies[i].x);
        maxBound.y = std::max(maxBound.y, mesh->verticies[i].y);
        maxBound.z = std::max(maxBound.z, mesh->verticies[i].z);
    }

    Vector boundsSize = Vector(
        std::max(maxBound.x - minBound.x, 0.001f),
        std::max(maxBound.y - minBound.y, 0.001f),
        std::max(maxBound.z - minBound.z, 0.001f)
    );

    //Divisor/step size based on LOD
    auto cellSize = static_cast<float>(lod + 1);

    const int cellsX = std::max(1, static_cast<int>(std::ceil(boundsSize.x / cellSize)));
    const int cellsY = std::max(1, static_cast<int>(std::ceil(boundsSize.y / cellSize)));
    const int cellsZ = std::max(1, static_cast<int>(std::ceil(boundsSize.z / cellSize)));
    const int cellsNum = cellsX * cellsY * cellsZ;

    auto getIndex = [cellsX, cellsY](int x, int y, int z) {
        return x + y * cellsX + z * cellsX * cellsY;
    };

    //Avg vertex density
    float meshVolume = boundsSize.x * boundsSize.y * boundsSize.z;
    if (meshVolume == 0) return Mesh{};

    float avgNumVerticiesPerArea = static_cast<float>(mesh->numVerticies) / meshVolume;

    SDL_Log("With avg num verticies per area being %f", avgNumVerticiesPerArea);
    
    //Count vertices per grid cell (zero-initialized)
    std::vector<int> numberPerDivisor(cellsNum, 0);
    for (size_t i = 0; i < mesh->numVerticies; ++i) {
        const auto &v = mesh->verticies[i];
        int indX = std::clamp(static_cast<int>((v.x - minBound.x) / cellSize), 0, cellsX - 1);
        int indY = std::clamp(static_cast<int>((v.y - minBound.y) / cellSize), 0, cellsY - 1);
        int indZ = std::clamp(static_cast<int>((v.z - minBound.z) / cellSize), 0, cellsZ - 1);
        numberPerDivisor[getIndex(indX, indY, indZ)] += 1;
    }

    //resere since it will be <=
    std::vector<Vector<float> > verticies;
    verticies.reserve(mesh->numVerticies);
    std::vector<Int3> triangles;
    triangles.reserve(mesh->numTriangles);

    //Track created vertex index for each non-empty grid cell (-1 if none)
    std::vector<int> cellToVertexIndex(cellsNum, -1);

    // Generate vertices for dense cells
    for (int indZ = 0; indZ < cellsZ; ++indZ) {
        for (int indY = 0; indY < cellsY; ++indY) {
            for (int indX = 0; indX < cellsX; ++indX) {
                int cellIdx = getIndex(indX, indY, indZ);
                float percentage = static_cast<float>(numberPerDivisor[cellIdx]) / avgNumVerticiesPerArea;

                if (percentage >= neededPercentage) {
                    cellToVertexIndex[cellIdx] = static_cast<int>(verticies.size());
                    verticies.emplace_back(
                        minBound.x + (static_cast<float>(indX) + 0.5f) * cellSize,
                        minBound.y + (static_cast<float>(indY) + 0.5f) * cellSize,
                        minBound.z + (static_cast<float>(indZ) + 0.5f) * cellSize
                    );
                }
            }
        }
    }

    // Generate triangles connecting adjacent valid cells
    for (int indZ = 0; indZ < cellsZ - 1; ++indZ) {
        for (int indY = 0; indY < cellsY - 1; ++indY) {
            for (int indX = 0; indX < cellsX - 1; ++indX) {
                int idxOrigin = cellToVertexIndex[getIndex(indX, indY, indZ)];
                int idxRight = cellToVertexIndex[getIndex(indX + 1, indY, indZ)];
                int idxUp = cellToVertexIndex[getIndex(indX, indY + 1, indZ)];
                int idxForward = cellToVertexIndex[getIndex(indX, indY, indZ + 1)];

                if (idxOrigin != -1) {
                    if (idxRight != -1 && idxUp != -1) {
                        triangles.push_back(Int3{idxOrigin, idxRight, idxUp});
                    }
                    if (idxRight != -1 && idxForward != -1) {
                        triangles.push_back(Int3{idxOrigin, idxRight, idxForward});
                    }
                    if (idxUp != -1 && idxForward != -1) {
                        triangles.push_back(Int3{idxOrigin, idxUp, idxForward});
                    }
                }
            }
        }
    }

    // Allocate persistent memory for the new Mesh
    auto *newMesh = new Mesh{};
    newMesh->numVerticies = verticies.size();
    if (!verticies.empty()) {
        newMesh->verticies = new Vector<float>[verticies.size()];
        std::copy(verticies.begin(), verticies.end(), newMesh->verticies);
    } else {
        newMesh->verticies = nullptr;
    }

    newMesh->numTriangles = triangles.size();
    if (!triangles.empty()) {
        newMesh->triangles = new Int3[triangles.size()];
        std::copy(triangles.begin(), triangles.end(), newMesh->triangles);
    } else {
        newMesh->triangles = nullptr;
    }

    mesh->lod1Mesh = newMesh;
    return *newMesh;
}

std::vector<Vertex3D> buildChunkMesh(const Chunk<ObjectsManager::chunkSizeXYZ> &chunk) {
    std::vector<Vertex3D> vertices;

    for (const auto &object: chunk.objects) {
        auto objectAtMesh = object.mesh;

        auto LODDMesh = generateMeshLOD(objectAtMesh, 0 + object.debug); //*objectAtMesh;

        for (size_t i = 0; i < LODDMesh.numTriangles; i += 1) {
            Int3 triangle = LODDMesh.triangles[i];

            Vector vA = LODDMesh.verticies[triangle.a];
            Vector vB = LODDMesh.verticies[triangle.b];
            Vector vC = LODDMesh.verticies[triangle.c];

            Face face(vA, vB, vC);
            face += object.Position;

            for (const auto &vertex: face.GetFaceDrawCallVerticies()) {
                vertices.push_back(vertex);
            }
        }
    }
    return vertices;
}

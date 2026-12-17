#ifndef SDL1_MESH_H
#define SDL1_MESH_H

#include <cstdint>

#include "Vector.h"
#include "Int3.h"

/**
 *@class Mesh
 *@brief A Trivial class representing mesh, containing verticies and triangles pointers
 */
class Mesh {
public:
    ~Mesh() = default;

    //imo good idea if i could generate lod recursively and break at like l4, but id probably need preprocessed array of objects to generate lod?
    ///Pointer to next LOD mesh <c>(currentLodMesh+1)</c>, can be nullptr
    //Mesh *nextLODMesh{nullptr};
    ///Current mesh's LOD
    //uint8_t currentLodMesh{0}; //8 bit unsigned has range [0,255]

    Mesh *lod1Mesh{nullptr};

    ///Max mesh bounds - top forward corner
    Vector<float> renderBounds{};

    ///Pointer to verticies array
    Vector<float> *verticies = nullptr;
    ///Pointer to triangles array
    Int3 *triangles = nullptr;

    ///Num of verticies in verticies array
    size_t numVerticies = 0;
    ///Num of triangles in triangles array
    size_t numTriangles = 0;

    Mesh() = default;

    Mesh(Vector<float> *verticies, int numVerticies, Int3 *triangles, int numTriangles)
        : verticies(verticies), triangles(triangles), numVerticies(numVerticies), numTriangles(numTriangles) {
        for (int i = 0; i < numVerticies; i++) {
            Vector vertex = *(verticies + i);
            renderBounds.x = std::max(renderBounds.x, vertex.x);
            renderBounds.y = std::max(renderBounds.y, vertex.y);
            renderBounds.z = std::max(renderBounds.z, vertex.z);
        }
    }

    ///Deletes triangles, verticies and triggers recursive dispose of lod1mesh, as such Dispose should be ran at mesh with L0
    void Dispose() {
        if (triangles) {
            delete[] triangles;
            triangles = nullptr;
        }

        if (verticies) {
            delete[] verticies;
            verticies = nullptr;
        }

        if (lod1Mesh) {
            lod1Mesh->Dispose();
            delete lod1Mesh;
            lod1Mesh = nullptr;
        }
    }

    bool operator==(const Mesh &mesh) const {
        return numVerticies == mesh.numVerticies && verticies == mesh.verticies && numTriangles == mesh.numTriangles && triangles == mesh.triangles;
    }
};

#endif //SDL1_MESH_H

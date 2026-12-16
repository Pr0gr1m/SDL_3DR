#ifndef SDL1_OBJECT_H
#define SDL1_OBJECT_H

#include "Mesh.h"
#include "Vector.h"
#include "Block.h"

/**
 *@class Object
 *@brief Class representing a created object with a mesh e.g cube at a position
 */
class Object {
public:
    Object() : mesh(nullptr), Position(0, 0, 0), alpha(0), beta(0), gamma(0) {
    }

    // ~Object() {
    //     if (mesh) {
    //         delete[] mesh->triangles;
    //         delete[] mesh->verticies;
    //         delete mesh;
    //         mesh = nullptr;
    //     }
    // }

    Object(Mesh *m1, Vector<float> pos) : mesh(m1), Position(pos), alpha(0), beta(0), gamma(0) {
        // float alpha = 0, beta = 0, gamma = 0;
        //
        // float cx = cos(alpha), sx = sin(alpha);
        // float cy = cos(beta), sy = sin(beta);
        // float cz = cos(gamma), sz = sin(gamma);
        //
        // rotationMatrix3D = {
        //     //Row 0 (X axis in world after rotation)
        //     cy * cz,
        //     sx * sy * cz - cx * sz,
        //     cx * sy * cz + sx * sz,
        //
        //     //Row 1 (Y axis)
        //     cy * sz,
        //     sx * sy * sz + cx * cz,
        //     cx * sy * sz - sx * cz,
        //
        //     //Row 2 (Z axis)
        //     -sy,
        //     sx * cy,
        //     cx * cy
        // };
    }

    Object(Mesh *mesh, Vector<float> position, Vector<float> rotAngle) : mesh(mesh), Position(position), alpha(rotAngle.x), beta(rotAngle.y), gamma(rotAngle.z) {
        // float alpha = rotAngle.z;
        // float beta = rotAngle.y;
        // float gamma = rotAngle.x;
        //
        // float cx = cos(alpha), sx = sin(alpha);
        // float cy = cos(beta), sy = sin(beta);
        // float cz = cos(gamma), sz = sin(gamma);
        // rotationMatrix3D = {
        //     // Row 0 (X axis in world after rotation)
        //     cy * cz,
        //     sx * sy * cz - cx * sz,
        //     cx * sy * cz + sx * sz,
        //
        //     // Row 1 (Y axis)
        //     cy * sz,
        //     sx * sy * sz + cx * cz,
        //     cx * sy * sz - sx * cz,
        //
        //     // Row 2 (Z axis)
        //     -sy,
        //     sx * cy,
        //     cx * cy
        // };
    };

    ///Pointer to object's mesh
    Mesh *mesh;

    ///Objects world position
    Vector<float> Position{};

    ///Objects rotation matrix
    float alpha, beta, gamma;

    ///optional - to be replaced with objectData of some sort like NBT
    BlockType blockType = Dirt;

    bool debug = false;

    bool operator==(const Object &other) const {
        return Position == other.Position && mesh == other.mesh;
    }
};


#endif //SDL1_OBJECT_H


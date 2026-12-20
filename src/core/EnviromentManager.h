#ifndef SDL1_ENVIROMENTMANAGER_H
#define SDL1_ENVIROMENTMANAGER_H
#include <SDL3/SDL_gpu.h>

#include "GlobalVariables.h"
#include "Vector.h"
#include "Vertex3D.h"


class EnvironmentManager {
    VectorF skyMeshPosition{}; //idea is that dome will follow player
    constexpr static int skyMeshRadius{10}; //since sky mesh is (inverted) sphere
    constexpr static int skyMeshFaceCountPerDegree{1}; //1 - 180 for hemisphere in straight line

public:
    SDL_GPUTransferBuffer *transferBuffer{nullptr};
    SDL_GPUBuffer *buffer{nullptr};

    Vertex3D *skyMeshVertices{};
    int skyMeshVerticesCount{};

    //alpha - x beta - y. Need to be in radians
    float sunAlpha{}, sunBeta{};

    bool dirty = true;

private:
    SDL_GPUDevice *device{nullptr};

public:
    EnvironmentManager(SDL_GPUDevice *device) : device(device) {
        sunAlpha = DEG_2_RAD * 0;
        sunBeta = DEG_2_RAD * 90;
    };

    //probably very expensive, so call once. Delete verticies with delete[]
    void constructSkyMeshVertices();

    void Upload();

    ~EnvironmentManager() {
        if (this->buffer) SDL_ReleaseGPUBuffer(this->device, this->buffer);
        if (this->transferBuffer) SDL_ReleaseGPUTransferBuffer(this->device, this->transferBuffer);

        if (this->skyMeshVertices) delete[] this->skyMeshVertices;
    }

    ///Returns sun position as <c>Vector<float></c>. Not normalized.
    [[nodiscard]] VectorF getSunPosition() {
        if (sunAlpha < 0) sunAlpha += static_cast<float>(2 * M_PI);
        if (sunAlpha > static_cast<float>(2 * M_PI)) sunAlpha -= static_cast<float>(2 * M_PI);

        if (sunBeta < 0) sunBeta += static_cast<float>(2 * M_PI);
        if (sunBeta > static_cast<float>(2 * M_PI)) sunBeta -= static_cast<float>(2 * M_PI);

        return VectorF{1 * std::sin(sunAlpha), 1 * std::sin(sunBeta), 1 * std::cos(sunAlpha)};
    }
};

#endif //SDL1_ENVIROMENTMANAGER_H

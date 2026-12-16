#ifndef SDL1_ENVIROMENTMANAGER_H
#define SDL1_ENVIROMENTMANAGER_H
#include <SDL3/SDL_gpu.h>

#include "Vector.h"
#include "Vertex3D.h"


class EnvironmentManager {
private:
    Vector<float> skyMeshPosition{};
    constexpr static int skyMeshRadius{10}; //since sky mesh is (inverted) sphere
    constexpr static int skyMeshFaceCountPerDegree{1}; //1 - 180 for hemisphere in straight line

public:
    SDL_GPUTransferBuffer *transferBuffer{nullptr};
    SDL_GPUBuffer *buffer{nullptr};

    Vertex3D *skyMeshVertices{};
    int skyMeshVerticesCount{};

private:
    SDL_GPUDevice *device{nullptr};

public:
    EnvironmentManager(SDL_GPUDevice *device) : device(device) {
    };

    //probably very expensive. call once. Remember to delete verticies with delete[]
    void constructSkyMeshVertices();

    void Upload();

    ~EnvironmentManager() {
        if (this->buffer) SDL_ReleaseGPUBuffer(this->device, this->buffer);
        if (this->transferBuffer) SDL_ReleaseGPUTransferBuffer(this->device, this->transferBuffer);
    }
};

#endif //SDL1_ENVIROMENTMANAGER_H

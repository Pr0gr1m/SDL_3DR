#ifndef SDL1_ENVIROMENTMANAGER_H
#define SDL1_ENVIROMENTMANAGER_H
#include <SDL3/SDL_gpu.h>

#include "GlobalVariables.h"
#include "ThreadManager.h"
#include "Vector.h"
#include "Vertex3D.h"

class EnvironmentManager {
    constexpr inline static int skyMeshRadius{20}; //since sky mesh is (inverted) sphere, 50 def
    constexpr inline static int skyMeshFaceCountPerDegree{1}; //1 - 180 for hemisphere in straight line
    constexpr inline static int additionalYPoints{10}; //must be %2 == 0
    constexpr inline static int pointsPer90Degrees = 15;
    constexpr inline static int degreesPerPoint = 90 / pointsPer90Degrees; //=18
    constexpr inline static int numPointsX = pointsPer90Degrees * 4; //=20
    constexpr inline static int numPointsY = pointsPer90Degrees + 1; //=6

public:
    inline static VectorF skyMeshPosition{VectorF{0, 0, 0}}; //idea is that dome will follow player

    SDL_GPUTransferBuffer *transferBuffer{nullptr};
    SDL_GPUBuffer *buffer{nullptr};

    inline static std::vector<Vertex3D> skyMeshVertices{};

    [[nodiscard]] static size_t skyMeshVerticiesCount() {
        return skyMeshVertices.size();
    };

    //alpha - x beta - y. Need to be in radians
    inline static float sunAlpha{}, sunBeta{};


    inline static bool dirty = true;

private:
    SDL_GPUDevice *device{nullptr};

public:
    EnvironmentManager(SDL_GPUDevice *device) : device(device) {
        sunAlpha = DEG_2_RAD * 0;
        sunBeta = DEG_2_RAD * 90;
    };

    static void constructSkyMeshVertices();

    void Upload();

    ~EnvironmentManager() {
        if (this->buffer) SDL_ReleaseGPUBuffer(this->device, this->buffer);
        if (this->transferBuffer) SDL_ReleaseGPUTransferBuffer(this->device, this->transferBuffer);
    }

    ///Returns sun position as <c>Vector<float></c>. Not normalized.
    [[nodiscard]] static VectorF getSunPosition() {
        if (sunAlpha < 0) sunAlpha += static_cast<float>(2 * M_PI);
        if (sunAlpha > static_cast<float>(2 * M_PI)) sunAlpha -= static_cast<float>(2 * M_PI);

        if (sunBeta < 0) sunBeta += static_cast<float>(2 * M_PI);
        if (sunBeta > static_cast<float>(2 * M_PI)) sunBeta -= static_cast<float>(2 * M_PI);

        return VectorF{1 * std::sin(sunAlpha), 1 * std::sin(sunBeta), 1 * std::cos(sunAlpha)};
    }
};

#endif //SDL1_ENVIROMENTMANAGER_H

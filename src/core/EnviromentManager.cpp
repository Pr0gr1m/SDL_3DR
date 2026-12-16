#include "EnviromentManager.h"

#include <numbers>
#include <vector>
#include <SDL3/SDL_log.h>

#include "GlobalVariables.h"
#include "Vertex3D.h"

void EnvironmentManager::constructSkyMeshVertices() {
    constexpr auto L = 2 * std::numbers::pi * skyMeshRadius;
    constexpr auto hemisphereDegrees = 360 / 2;
    constexpr auto pointsPer90Degrees = 5; //hemisphereDegrees * skyMeshFaceCountPerDegree;
    constexpr auto degreesPerPoint = 90 / (pointsPer90Degrees - 1);

    //180 / 90 * pointsPer90Degrees per single line of 180 degrees

    // Vector vertices[(180 / 90) * pointsPer90Degrees];
    auto *vertices = new Vertex3D[pointsPer90Degrees * pointsPer90Degrees];
    int idx = 0;

    for (int xAngle = -10; xAngle < 10; xAngle++) {
        for (int y = 0; y < pointsPer90Degrees; y++) {
            int yAngle = y * degreesPerPoint;
            double yAngleRad = yAngle * (std::numbers::pi / 180);
            double xAngleRad = xAngle * (std::numbers::pi / 180);

            double verticeX = skyMeshPosition.x + skyMeshRadius * std::cos(yAngleRad);
            double verticeY = skyMeshPosition.y + skyMeshRadius * std::sin(yAngleRad);
            double verticeZ = skyMeshPosition.z + skyMeshRadius * std::sin(xAngleRad);

            double progress = 1 - static_cast<double>(yAngle) / 180;
            //SDL_FColor fColor{static_cast<float>(progress * 50), static_cast<float>(progress * 100), static_cast<float>(progress * 200)};
            SDL_FColor fColor{255, 255, 255};
            Vector vertexPosition = {static_cast<float>(verticeX), static_cast<float>(verticeY), static_cast<float>(verticeZ)};
            Vector vertexNormal = (vertexPosition - skyMeshPosition).Normalized();
            const Vector worldUp{0, 1, 0};
            Vector vertexTangent = {};

            vertices[idx++] = Vertex3D{Vector(static_cast<float>(verticeX), static_cast<float>(verticeY), static_cast<float>(verticeZ)), fColor, Vector<float>(0, 1, 0), 0, 0, Vector<float>(0, 0, 1)};
        }
    }

    this->skyMeshVertices = std::move(vertices);
    this->skyMeshVerticesCount = idx;
}

void EnvironmentManager::Upload() {
    this->constructSkyMeshVertices();

    if (this->transferBuffer) SDL_ReleaseGPUTransferBuffer(this->device, this->transferBuffer);
    if (this->buffer) SDL_ReleaseGPUBuffer(this->device, this->buffer);

    const auto sizeBytes = static_cast<Uint32>(std::bit_ceil(sizeof(Vertex3D) * skyMeshVerticesCount));

    const SDL_GPUTransferBufferCreateInfo transferCreateInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeBytes, 0};
    this->transferBuffer = SDL_CreateGPUTransferBuffer(this->device, &transferCreateInfo);

    const SDL_GPUBufferCreateInfo bufferCreateInfo{SDL_GPU_BUFFERUSAGE_VERTEX, sizeBytes};
    this->buffer = SDL_CreateGPUBuffer(this->device, &bufferCreateInfo);

    if (this->transferBuffer && this->buffer) {
        auto *mappedData = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(this->device, this->transferBuffer, true)); //cycling doesnt change much for smaller words
        if (mappedData == nullptr) {
            SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to map chunk transfer buffer: %s", SDL_GetError());
        }

        SDL_memcpy(mappedData, &skyMeshVertices[0], sizeof(Vertex3D) * skyMeshVerticesCount);

        SDL_UnmapGPUTransferBuffer(this->device, this->transferBuffer);
    }

    delete [] skyMeshVertices;
}
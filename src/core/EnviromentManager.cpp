#include "EnviromentManager.h"

#include <numbers>
#include <vector>
#include <SDL3/SDL_log.h>

#include "GlobalVariables.h"
#include "Vertex3D.h"

void EnvironmentManager::constructSkyMeshVertices() {
    if (!dirty) {
        return;
    }

    auto *vPositions = new VectorF[numPointsX * (numPointsY + additionalYPoints)]{};

    auto getIdx = [](int x, int y) {
        return y + x * (numPointsY + additionalYPoints);
    };

    for (int x = 0; x < numPointsX; x++) {
        for (int y = 0; y < additionalYPoints + numPointsY; y++) {
            int xAngle = x * degreesPerPoint;
            int yAngle = (y - additionalYPoints / 2) * degreesPerPoint;

            double yAngleRad = yAngle * (std::numbers::pi / 180);
            double xAngleRad = xAngle * (std::numbers::pi / 180);

            double vX = skyMeshRadius * std::sin(yAngleRad) * std::cos(xAngleRad);
            double vZ = skyMeshRadius * std::sin(yAngleRad) * std::sin(xAngleRad);
            double vY = skyMeshRadius * std::cos(yAngleRad);

            VectorF vertexPosition = {static_cast<float>(vX), static_cast<float>(vY), static_cast<float>(vZ)};
            vPositions[getIdx(x, y)] = skyMeshPosition + vertexPosition;
        }
    }

    std::vector<Vertex3D> verticies{};
    verticies.reserve(numPointsX * (numPointsY - 1) * 6); //20 * 5 * 6 = 600

    for (int y = 0; y < additionalYPoints + numPointsY - 1; y++) {
        for (int x = 0; x < numPointsX; x++) {
            int nextX = (x + 1) % numPointsX; //19 -> 0

            VectorF cornerA = vPositions[getIdx(x, y)];
            VectorF cornerB = vPositions[getIdx(nextX, y)];
            VectorF cornerC = vPositions[getIdx(nextX, y + 1)];
            VectorF cornerD = vPositions[getIdx(x, y + 1)];

            int yAngle = (y - additionalYPoints / 2) * degreesPerPoint;
            double progress = 1 - static_cast<double>(yAngle) / 180;
            progress *= 0.9f;
            SDL_FColor fColor{static_cast<float>(progress) * 0.5f, static_cast<float>(progress) * 0.8f, static_cast<float>(progress) * 1, 1};

            auto pushVertex = [&verticies, fColor](VectorF vert) {
                Vector normal = (vert - skyMeshPosition).Normalized();
                verticies.push_back({vert, fColor, normal, 0.f, 0.f, worldUp.Cross(normal)});
            };

            pushVertex(cornerA);
            pushVertex(cornerB);
            pushVertex(cornerC);

            pushVertex(cornerA);
            pushVertex(cornerC);
            pushVertex(cornerD);
        }
    }

    delete[] vPositions;

    skyMeshVertices = std::move(verticies);
    dirty = false;
}

void EnvironmentManager::Upload() {
    EnvironmentManager::constructSkyMeshVertices();

    if (this->transferBuffer) SDL_ReleaseGPUTransferBuffer(this->device, this->transferBuffer);
    if (this->buffer) SDL_ReleaseGPUBuffer(this->device, this->buffer);

    const auto sizeBytes = static_cast<Uint32>(std::bit_ceil(sizeof(Vertex3D) * this->skyMeshVerticiesCount()));

    const SDL_GPUTransferBufferCreateInfo transferCreateInfo{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeBytes, 0};
    this->transferBuffer = SDL_CreateGPUTransferBuffer(this->device, &transferCreateInfo);

    const SDL_GPUBufferCreateInfo bufferCreateInfo{SDL_GPU_BUFFERUSAGE_VERTEX, sizeBytes};
    this->buffer = SDL_CreateGPUBuffer(this->device, &bufferCreateInfo);

    if (this->transferBuffer && this->buffer) {
        auto *mappedData = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(this->device, this->transferBuffer, true)); //cycling doesnt change much for smaller words
        if (mappedData == nullptr) {
            SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to map chunk transfer buffer: %s", SDL_GetError());
        }

        SDL_memcpy(mappedData, &skyMeshVertices[0], sizeof(Vertex3D) * this->skyMeshVerticiesCount());

        SDL_UnmapGPUTransferBuffer(this->device, this->transferBuffer);
    }
}
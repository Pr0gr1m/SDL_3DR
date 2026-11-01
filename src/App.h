#pragma once
#include <memory>
#include <thread>
#include <vector>
#include <SDL3/SDL.h>

#include "ChunkMeshStore.h"
#include "FrameProfiler.h"
#include "core/Camera.h"
#include "core/Ray.h"
#include "core/Chunk.h"
#include "core/ChunkManager.h"
#include "core/ParticleSystem.h"
#include "core/Player.h"
#include "core/SkyStarsParticleSystem.h"
#include "core/TextureManager.h"

/**
 * @class App
 * @brief Main application class
 */
class App {
public:
    void MoveCameraHorizontal(const Vector &localDirection, float distance);

    void MoveCameraWithForce(const Vector &forceDir, float mag);

    void RotateCameraLocal(Vector degreesCameraEulerAngle);

    void MoveCameraBasedOnStates();

    void BuildCameraFromState();

    App(int argc, char **argv);

    ///Initializes application
    SDL_AppResult Init();

    ///Iterates over application
    SDL_AppResult Iterate();

    ///Observer on event
    SDL_AppResult Event(const SDL_Event *event);

    ///Quits application
    void Quit(SDL_AppResult result);

    ~App();

    /**
     * @enum ShaderBinaryFormat
     * @brief Describes different compiled shader binaries format
     */
    enum class ShaderBinaryFormat {
        Spirv,
        Dxil, //unused
    };

    /**
     * @struct LoadedShaderBinary
     * @brief Describes a compiled and loaded shader binary
     */
    struct LoadedShaderBinary {
        std::vector<std::byte> bytes;
        SDL_GPUShaderFormat sdlFormat;
    };

    Uint64 deltaTimeMS; //KEEP IN MIND - NEED TO DIVIDE BY 1000 TO GET SECONDS
    Uint64 currentMillisecondsSinceStart;

private:
    static constexpr size_t kFreeModeProfilerWindowFrames = 600;

    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> m_Window;
    std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> m_gpuDevice;

    std::unique_ptr<ChunkManager> chunkManager;
    std::unique_ptr<TextureManager> textureManager;

    std::unique_ptr<Camera> sceneCamera = nullptr;

    std::unique_ptr<Player> player = nullptr;

    std::vector<std::unique_ptr<ParticleSystem<particleSystemMaxParticles> > > particleSystems;
    std::unique_ptr<SkyStarsParticleSystem<skyStarsMaxParticles> > skyStarsParticleSystem;

    Vector cubeVerticies[8] =
    {
        {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f},
        {0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}
    };

    Int3 cubeTriangles[12] = {
        // Top
        {0, 1, 2}, {0, 2, 3},
        // Front
        {0, 5, 1}, {0, 4, 5},
        // Right
        {0, 3, 7}, {0, 7, 4},
        // Back
        {3, 2, 6}, {3, 6, 7},
        // Left
        {1, 5, 6}, {1, 6, 2},
        // Bottom
        {4, 7, 6}, {4, 6, 5}
    };

    std::unique_ptr<Mesh> cubeMesh{};

    bool UploadDirtTexturesToGPU();

    SDL_AppResult OnRender();

    SDL_AppResult OnUpdate();

    // void ConstructChunkAt(int, int, bool flat = false) const;
    void ConstructChunkLineAtPosition(Vector, bool flat = false) const;

    [[nodiscard]] RaycastHit CheckIsPointInsideAny(Vector) const;

    /**
     * Raycasts a ray using DDA algorythm and returns a result
     * @param origin Ray's orign
     * @param dir Ray's normalized direction
     * @param maxDistance Maximum distance in blocks / roughly
     * @param fullDebug Full debug?
     * @return If success, returns a raycasthit with collision information else returns RaycastHit_NULL
     */
    [[nodiscard]] RaycastHit RaycastRay(Vector origin, Vector dir, float maxDistance = 1) const;

    /**
     * Tries loading an object from a .obj file.
     * Object must be destroyed with delete.
     * @return
     */
    [[nodiscard]] Object *loadObjectFromBlenderFIle(const std::string &) const;

    std::unique_ptr<ChunkMeshStore> chunkMeshStore;

    SDL_GPUGraphicsPipeline *graphicsPipeline = nullptr;
    SDL_GPUGraphicsPipeline *lineGraphicsPipeline = nullptr;
    SDL_GPUGraphicsPipeline *starGraphicsPipeline = nullptr;

    SDL_GPUTexture *depthTexture = nullptr;

    SDL_GPUTexture *normalTexture = nullptr;
    SDL_GPUSampler *normalSampler = nullptr;
    SDL_GPUTexture *colourTexture = nullptr;
    SDL_GPUSampler *colourSampler = nullptr;

    char *basePath;

    const char *kVertexShaderPath = {"shaders/vertex.spv"};
    const char *kFragmentShaderPath = {"shaders/fragment.spv"};
    const char *kBlandColourShaderPath = {"shaders/blandColour.spv"};

    FrameProfiler frameProfiler{kFreeModeProfilerWindowFrames};
    const char *presentModeName = "unknown";

    bool benchmarkActive = false;
    Uint64 benchmarkFrame = 0;
    Vector benchmarkSavedPosition;

    Object *createdObject;

    std::vector<Int3> toBeConstructedChunkPositions;
    std::mutex chunkQueueMutex;

    std::jthread chunkConstructionThread;
    Vector cameraPositionSnapshot;

    void BuildToBeConstructedChunks();

    ///Toggles the deterministic camera orbit used for timing comparisons
    void ToggleBenchmark();

    ///Places the camera on the benchmark path for the current benchmark frame
    void ApplyBenchmarkPose() const;

    ///Logs the profiler header describing mode, present mode, build and world size
    void LogProfilerHeader() const;

    ///Checks camera position to create new chunks
    void UpdateMovementAndCreateNewChunks();
};

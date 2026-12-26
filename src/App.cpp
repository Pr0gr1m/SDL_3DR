#include "App.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>
#include <chrono>
#include <cstring>
#include <string>
#include <limits>
#include <list>
#include <mutex>
#include <optional>
#include <random>
#include <ranges>
#include <regex>
#include <thread>
#include <utility>

#include <SDL3/SDL.h>
#include <imgui.h>

#include "core/noise/SimplexNoise.h"
#include "core/Vector.h"
#include "core/Camera.h"
#include "core/Chunk.h"
#include "core/ChunkMesher.h"
#include "core/GenericParticleSystem.h"
#include "core/Matrix4D.h"
#include "core/Vertex3D.h"
#include "core/ShaderHelper.h"
#include "core/Face.h"

//POSITION IS FROM -1 TO 1
//COLOR FROM 0 to 1
//N. COORDS FROM 0 TO 1

//To conpile shaders use glslc commands:
//  glslc -fshader-stage=vertex src/shaders/vertex.glsl -o src/shaders/vertex.spv
//  glslc -fshader-stage=fragment src/shaders/fragment.glsl -o src/shaders/fragment.spv
//  glslc -fshader-stage=fragment src/shaders/linefragment.glsl -o src/shaders/lifragment.spv

static SimplexNoise *noise;

Vector startingCameraPos = Vector(4.f, 50.f, 4.f);
Vector degreesCameraEulerAngle = Vector(0.f, 0.f, 0.f);

inline constexpr Uint32 BytesPerPixel = 4; //8 bits from red, green, blue, alpha channels = 32 bits = 4 bytes
inline constexpr float cameraMinYPosition = -5;
inline constexpr float Epsilon = +0.0001f; //simplex noise generates value 0 in integer coordinates hence epsilon
inline constexpr int groundZeroYLevel = -2; //only 1 chunk for test

//TODO: Add caching to texture manager, maybe some CMake commands to recache
//TODO: Optimize with diff. cullings
//TODO: Add screen space GI?
//TODO: Change collisions systems to suit loaded objects. Idk if i should segregate obj.s between blocks which use DDA raycasting and normal models with seperate colliders?
//TODO: Fix auto-lod system
//TODO: Add sky dome mesh and maybe simulate sunsets (Sebastian Lague's vid) and shi
//TODO: Add volumetric/camera post processing effects
//TODO: Add shadows
//TODO: Add emmisive voxels

void App::BuildCameraFromState() {
    sceneCamera = std::make_unique<Camera>(startingCameraPos, degreesCameraEulerAngle.x, degreesCameraEulerAngle.y, degreesCameraEulerAngle.z, defaultAspectRatio);
    cameraPositionSnapshot = sceneCamera->Position;
}

Vector<float> HorizontalDirection(Vector<float> direction) {
    direction.y = 0.f;
    return direction.Normalized();
}

inline constexpr Uint64 kBenchmarkHoldFrames = 300;
inline constexpr Uint64 kBenchmarkRevolutionFrames = 600;
inline constexpr Uint64 kBenchmarkLoopFrames = kBenchmarkHoldFrames + kBenchmarkRevolutionFrames;
inline constexpr float kBenchmarkOrbitRadius = 28.f;
inline constexpr float kBenchmarkCameraHeight = 30.f;

struct BenchmarkPose {
    Vector<float> position;
    Vector<float> lookDegrees;
};

//Orbit around the middle of the four starting chunks; holds still for the first frames of every loop
BenchmarkPose BenchmarkPoseForFrame(const Uint64 frame) {
    const Vector orbitCentre(15.5f, 3.f, 15.5f);
    const Uint64 loopFrame = frame % kBenchmarkLoopFrames;
    const float angle = loopFrame < kBenchmarkHoldFrames
                            ? 0.f
                            : 2.f * static_cast<float>(M_PI) * static_cast<float>(loopFrame - kBenchmarkHoldFrames) / static_cast<float>(kBenchmarkRevolutionFrames);

    const Vector position(orbitCentre.x + kBenchmarkOrbitRadius * std::sin(angle), kBenchmarkCameraHeight, orbitCentre.z + kBenchmarkOrbitRadius * std::cos(angle));
    const Vector direction = (orbitCentre - position).Normalized();

    //Inverse of the forward vector in Camera::UpdateDirectionVectors
    const float pitchDegrees = std::asin(direction.y) / DEG_2_RAD;
    const float yawDegrees = std::atan2(direction.x, -direction.z) / DEG_2_RAD;
    return {position, Vector(pitchDegrees, yawDegrees, 0.f)};
}

//Must match the Uniforms block in vertex.glsl (std140: mat4 followed by vec4)
struct ChunkUniforms {
    float viewProjection[16];
    float chunkOffset[4];
};

static_assert(sizeof(ChunkUniforms) == 80, "ChunkUniforms must match the vertex shader uniform block");

//Blocks are centred on integer coordinates, so a chunk spans [atPosition - 0.5, atPosition + chunkSize - 0.5] on every axis
bool IsChunkInFrustum(const Camera &camera, const Int3 &chunkLookup) {
    const float minCorner[3] = {
        static_cast<float>(chunkLookup.a) - kBlockHalfExtent,
        static_cast<float>(chunkLookup.b) - kBlockHalfExtent,
        static_cast<float>(chunkLookup.c) - kBlockHalfExtent
    };
    constexpr auto chunkExtent = static_cast<float>(ObjectsManager::chunkSizeXYZ);


    //for (const auto &plane: camera.frustrumPlanes) {
    //Corner furthest along the plane normal, if even that one is behind the plane the box is outside
    //const float x = plane.A >= 0.f ? minCorner[0] + chunkExtent : minCorner[0];
    //const float y = plane.B >= 0.f ? minCorner[1] + chunkExtent : minCorner[1];
    //const float z = plane.C >= 0.f ? minCorner[2] + chunkExtent : minCorner[2];
    //if (plane.A * x + plane.B * y + plane.C * z + plane.D < 0.f) return false;
    //}

    std::ranges::all_of(camera.frustrumPlanes, [&](const auto &plane) {
        const float x = plane.A >= 0.f ? minCorner[0] + chunkExtent : minCorner[0];
        const float y = plane.B >= 0.f ? minCorner[1] + chunkExtent : minCorner[1];
        const float z = plane.C >= 0.f ? minCorner[2] + chunkExtent : minCorner[2];
        return (plane.A * x + plane.B * y + plane.C * z + plane.D < 0.f);
    });

    return true;
}

#ifdef __VERSION__
inline constexpr const char *kCompilerVersion = __VERSION__;
#else
inline constexpr const char *kCompilerVersion = "unknown";
#endif

#ifdef NDEBUG
inline constexpr const char *kNdebugState = __DATE__; //"defined";
#else
inline constexpr const char *kNdebugState = "not defined";
#endif

int BlockCoordinateFromPoint(const float point) {
    return static_cast<int>(std::floor(point + kBlockHalfExtent));
}

template<typename N> requires std::is_arithmetic_v<N>
Vector<N> BlockPositionFromPoint(const Vector<N> &point) {
    return Vector<N>(
        static_cast<float>(BlockCoordinateFromPoint(point.x)),
        static_cast<float>(BlockCoordinateFromPoint(point.y)),
        static_cast<float>(BlockCoordinateFromPoint(point.z))
    );
}

void App::MoveCameraHorizontal(const Vector<float> &localDirection, const float distance) {
    sceneCamera->UpdateDirectionVectors();
    const Vector worldOffset =
            (HorizontalDirection(sceneCamera->right) * localDirection.x) +
            (HorizontalDirection(sceneCamera->forward) * localDirection.z);

    if (worldOffset.Magnitude() > 0.f) {
        sceneCamera->Position += worldOffset.Normalized() * distance;
    }
}

void App::MoveCameraWithForce(const Vector<float> &forceDir, const float mag) {
    sceneCamera->AddForceThisTick(forceDir, mag);
}

void App::RotateCameraLocal(const Vector<float> degreesCameraEulerAngle) {
    sceneCamera->pitch = degreesCameraEulerAngle.x;
    sceneCamera->yaw = degreesCameraEulerAngle.y;
    sceneCamera->roll = degreesCameraEulerAngle.z;

    sceneCamera->UpdateDirectionVectors();
}

void App::MoveCameraBasedOnStates() {
    if (sceneCamera->GetMoveState(Camera::Forward)) {
        MoveCameraHorizontal(Vector(0.f, 0.f, 1.f), kMoveSpeed * (float) sceneCamera->deltaTimeMS / 1000.f);
    }

    if (sceneCamera->GetMoveState(Camera::Backward)) {
        MoveCameraHorizontal(Vector(0.f, 0.f, -1.f), kMoveSpeed * (float) sceneCamera->deltaTimeMS / 1000.f);
    }

    if (sceneCamera->GetMoveState(Camera::Left)) {
        MoveCameraHorizontal(Vector(-1.f, 0.f, 0.f), kMoveSpeed * (float) sceneCamera->deltaTimeMS / 1000.f);
    }

    if (sceneCamera->GetMoveState(Camera::Right)) {
        MoveCameraHorizontal(Vector(1.f, 0.f, 0.f), kMoveSpeed * (float) sceneCamera->deltaTimeMS / 1000.f);
    }

    if (sceneCamera->GetMoveState(Camera::Up)) {
        MoveCameraWithForce(GetGravityVector<float>().Normalized().Negated(), kJumpForceMagnitude);
    }

    if (sceneCamera->GetMoveState(Camera::Down)) {
        MoveCameraWithForce(GetGravityVector<float>().Normalized(), kJumpForceMagnitude);
    }
}

// }

App::App(int argc, char **argv) : m_Window(nullptr, &SDL_DestroyWindow), m_gpuDevice(nullptr, &SDL_DestroyGPUDevice) {
}

SDL_AppResult App::Init() {
    SDL_SetAppMetadata("2DRenderer", "1.0.0", "com.cozyprogramming.renderer2d");

    SLog1("Initializing SDL library %llu ms...", SDL_GetTicks());
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Could not initialize SDL library: %s", SDL_GetError());
        return FAILURE;
    }

    SLog1("Initializing SDL Window %llu ms...", SDL_GetTicks());
    m_Window.reset(SDL_CreateWindow("SDL1", defaultScreenWidth, defaultScreenHeight, SDL_WINDOW_HIDDEN));

    if (m_Window == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Could not initialize SDL window: %s", SDL_GetError());
        return FAILURE;
    }

    SDL_SetWindowRelativeMouseMode(m_Window.get(), true); //Fullscreen mode

    //Get base path to source directionary
    //TODO: Add every texture to the build directory and fix this
    char *buildBasePath = const_cast<char *>(SDL_GetBasePath());
    std::string basePathStr(buildBasePath);
    SDL_free(buildBasePath);

    // Remove "build\" or "build/" from the end if it exists
    if (basePathStr.ends_with("build\\") || basePathStr.ends_with("build/")) {
        basePathStr.erase(basePathStr.length() - 6);
    } else if (basePathStr.ends_with("build")) {
        basePathStr.erase(basePathStr.length() - 5);
    }

    basePathStr += "src\\";

    this->basePath = static_cast<char *>(SDL_malloc(basePathStr.length() + 1));
    SDL_strlcpy(this->basePath, basePathStr.c_str(), basePathStr.length() + 1);

    SLog2("Base path: %s", this->basePath);

    //Choose driver based on preferred drivers
    const std::array<std::string, 2> preferredDrives
    {
        std::string{"vulkan"},
        std::string{"direct3d12"},
    };

    auto numGPUDrivers = SDL_GetNumGPUDrivers();
    std::vector<std::string> gpuDrivers;
    gpuDrivers.reserve(numGPUDrivers);

    SLog1("Initializing SDL GPU device %llu ms...", SDL_GetTicks());
    SLog1("Supported GPU drivers: ");
    for (int i = 0; i < numGPUDrivers; i += 1) {
        SLog1("\tDetected driver: %s", SDL_GetGPUDriver(i));
        gpuDrivers.emplace_back(SDL_GetGPUDriver(i));
    }

    std::string selectedDriver;
    for (const auto &driver: preferredDrives) {
        if (std::ranges::find(gpuDrivers, driver) != gpuDrivers.end()) {
            SLog1("Using preffered driver: %s", driver.c_str());
            selectedDriver = driver;
            break;
        }
    }

    SLog2("Creating GPU driver device %llu ms...", SDL_GetTicks());
    m_gpuDevice.reset(SDL_CreateGPUDevice(
        SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL, false,
        selectedDriver.empty() ? nullptr : selectedDriver.c_str()));

    if (m_gpuDevice == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create GPU device: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Selected GPU driver: %s", SDL_GetGPUDeviceDriver(m_gpuDevice.get()));
    SLog2("Claiming window for GPU device %llu ms...", SDL_GetTicks());
    if (!SDL_ClaimWindowForGPUDevice(m_gpuDevice.get(), m_Window.get())) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Could not claim SDL window to GPU device: %s", SDL_GetError());
        return FAILURE;
    }

    SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_VSYNC; //VSYNC is supported everywhere, but if mailbox is supported use it as its faster
    presentModeName = "VSYNC";
    if (SDL_WindowSupportsGPUPresentMode(m_gpuDevice.get(), m_Window.get(), SDL_GPU_PRESENTMODE_MAILBOX)) {
        presentMode = SDL_GPU_PRESENTMODE_MAILBOX;
        presentModeName = "MAILBOX";
    }

    SLog2("Setting GPU swapchain parameters %llu ms...", SDL_GetTicks());
    if (!SDL_SetGPUSwapchainParameters(m_gpuDevice.get(), m_Window.get(), SDL_GPU_SWAPCHAINCOMPOSITION_SDR, presentMode)) {
        SDL_LogWarn(APP_LOG_CATEGORY_GENERIC, "Failed to set swapchain present mode %s: %s", presentModeName, SDL_GetError());
        presentModeName = "unknown";
    }

    std::string vPath = std::string(basePath) + std::string(ShaderHelper::kVertexShaderPath);
    std::string fPath = std::string(basePath) + std::string(ShaderHelper::kFragmentShaderPath);
    std::string bPath = std::string(basePath) + std::string(ShaderHelper::kBlandColourShaderPath);

    size_t vertexShaderCodeSize;
    void *vertexShaderCode = SDL_LoadFile(vPath.c_str(), &vertexShaderCodeSize);

    if (vertexShaderCodeSize == 0) {
        SDL_free(vertexShaderCode);
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to load vertex shader: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Loaded vertex shader from %s, size: %zu", vPath.c_str(), vertexShaderCodeSize);
    SDL_GPUShaderCreateInfo vertexShaderInfo{
        .code_size = vertexShaderCodeSize,
        .code = static_cast<Uint8 *>(vertexShaderCode),
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_VERTEX,
        .num_samplers = 0,
        .num_storage_textures = 0,
        .num_storage_buffers = 0,
        .num_uniform_buffers = 1,
        .props = 0
    };

    SDL_GPUShader *vertexShader = SDL_CreateGPUShader(m_gpuDevice.get(), &vertexShaderInfo);

    if (vertexShader == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create vertex shader: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Vertex shader created: %p", vertexShader);
    SDL_free(vertexShaderCode);

    SLog2("Loading and creating fragment shaders %llu ms...", SDL_GetTicks());
    size_t fragmentShaderCodeSize;
    void *fragmentShaderCode = SDL_LoadFile(fPath.c_str(), &fragmentShaderCodeSize);
    if (fragmentShaderCodeSize == 0) {
        SDL_free(fragmentShaderCode);
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to load fragment shader: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Loaded fragment shader from %s, size: %zu", fPath.c_str(), fragmentShaderCodeSize);

    SDL_GPUShaderCreateInfo fragmentShaderInfo{
        .code_size = fragmentShaderCodeSize,
        .code = static_cast<Uint8 *>(fragmentShaderCode),
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 2,
        .num_storage_textures = 0,
        .num_storage_buffers = 0,
        .num_uniform_buffers = 1,
        .props = 0
    };

    size_t lineFragmentCodeSize;
    void *lineFragmentShaderCode = SDL_LoadFile(fPath.c_str(), &lineFragmentCodeSize);
    if (lineFragmentCodeSize == 0) {
        SDL_free(lineFragmentShaderCode);
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to load fragment shader: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Loaded line fragment shader from %s, size: %zu", fPath.c_str(), lineFragmentCodeSize);

    SDL_GPUShaderCreateInfo lineFragmentCreationInfo{
        .code_size = lineFragmentCodeSize,
        .code = static_cast<Uint8 *>(lineFragmentShaderCode),
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 2,
        .num_storage_textures = 0,
        .num_storage_buffers = 0,
        .num_uniform_buffers = 0,
        .props = 0
    };

    SDL_GPUShader *fragmentShader = SDL_CreateGPUShader(m_gpuDevice.get(), &fragmentShaderInfo);
    SDL_GPUShader *lineFragmentShader = SDL_CreateGPUShader(m_gpuDevice.get(), &lineFragmentCreationInfo);

    if (!fragmentShader) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create fragment shader: %s", SDL_GetError());
        SDL_free(fragmentShaderCode);
        SDL_free(lineFragmentShaderCode);
        return FAILURE;
    }

    SLog2("Fragment shader created: %p", fragmentShader);

    if (!lineFragmentShader) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create line fragment shader: %s", SDL_GetError());
        SDL_free(fragmentShaderCode);
        SDL_free(lineFragmentShaderCode);
        return FAILURE;
    }

    SLog2("Line fragment shader created: %p", lineFragmentShader);

    SDL_free(fragmentShaderCode);
    SDL_free(lineFragmentShaderCode);

    SLog2("Creating bland colour shader");
    size_t blandColourShaderSize;
    void *blandColourShaderCode = SDL_LoadFile(bPath.c_str(), &blandColourShaderSize);

    if (vertexShaderCodeSize == 0) {
        SDL_free(vertexShaderCode);
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to load vertex shader: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Loaded fragment shader from %s, size: %zu", bPath.c_str(), vertexShaderCodeSize);
    SDL_GPUShaderCreateInfo blandColourShaderInfo{
        .code_size = blandColourShaderSize,
        .code = static_cast<Uint8 *>(blandColourShaderCode),
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 0,
        .num_storage_textures = 0,
        .num_storage_buffers = 0,
        .num_uniform_buffers = 0,
        .props = 0
    };

    SDL_GPUShader *blandColourShader = SDL_CreateGPUShader(m_gpuDevice.get(), &blandColourShaderInfo);

    if (blandColourShader == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to create vertex shader: %s", SDL_GetError());
        return FAILURE;
    }

    SLog2("Bland fragment shader created: %p", blandColourShader);
    SDL_free(blandColourShaderCode);

    SLog2("Creating GPU pipelines infos %llu ms...", SDL_GetTicks());

    //Create the graphics pipeline info for the TRIANGLE LIST pipeline
    //Describe the vertex buffers
    SDL_GPUVertexBufferDescription vertexBufferDesctiptions[1];
    vertexBufferDesctiptions[0].slot = 0;
    vertexBufferDesctiptions[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    vertexBufferDesctiptions[0].instance_step_rate = 0;
    vertexBufferDesctiptions[0].pitch = sizeof(Vertex3D);

    // describe the vertex attribute
    SDL_GPUVertexAttribute vertexAttributes[5];

    //Vertex3D layout is:
    //vec3, vec4, vec3, vec2, vec3

    // a_position
    vertexAttributes[0].buffer_slot = 0;
    vertexAttributes[0].location = 0;
    vertexAttributes[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    vertexAttributes[0].offset = offsetof(Vertex3D, Position);

    // a_color
    vertexAttributes[1].buffer_slot = 0;
    vertexAttributes[1].location = 1;
    vertexAttributes[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    vertexAttributes[1].offset = offsetof(Vertex3D, Color);

    // a_normal
    vertexAttributes[2].buffer_slot = 0;
    vertexAttributes[2].location = 2;
    vertexAttributes[2].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    vertexAttributes[2].offset = offsetof(Vertex3D, Normal);

    // a_texcoord
    vertexAttributes[3].buffer_slot = 0;
    vertexAttributes[3].location = 3;
    vertexAttributes[3].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    vertexAttributes[3].offset = offsetof(Vertex3D, TexCoordU);

    // a_tangent
    vertexAttributes[4].buffer_slot = 0;
    vertexAttributes[4].location = 4;
    vertexAttributes[4].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    vertexAttributes[4].offset = offsetof(Vertex3D, Tangent);

    SDL_GPUColorTargetDescription colorTargetDescriptions{};
    colorTargetDescriptions.blend_state.enable_blend = true;
    colorTargetDescriptions.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    colorTargetDescriptions.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    colorTargetDescriptions.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    colorTargetDescriptions.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    colorTargetDescriptions.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    colorTargetDescriptions.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    colorTargetDescriptions.format = SDL_GetGPUSwapchainTextureFormat(m_gpuDevice.get(), m_Window.get());

    //Depth texture
    SDL_GPUTextureCreateInfo depthInfo = {};
    depthInfo.type = SDL_GPU_TEXTURETYPE_2D;
    depthInfo.width = defaultScreenWidth;
    depthInfo.height = defaultScreenHeight;
    depthInfo.layer_count_or_depth = 1;
    depthInfo.num_levels = 1;
    depthInfo.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    depthInfo.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depthInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

    depthTexture = SDL_CreateGPUTexture(m_gpuDevice.get(), &depthInfo);
    if (!depthTexture) {
        //Fallback to 24‑bit depth
        depthInfo.format = SDL_GPU_TEXTUREFORMAT_D24_UNORM;
        depthTexture = SDL_CreateGPUTexture(m_gpuDevice.get(), &depthInfo);
        if (!depthTexture) {
            SDL_LogError(APP_LOG_CATEGORY_VIDEO, "Couldn't generate depth texture.");
            return FAILURE;
        }
    }

    SDL_GPUGraphicsPipelineCreateInfo pipelineInfo{
        .vertex_shader = vertexShader,
        .fragment_shader = fragmentShader,
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST
    };

    //Create the pipeline for LINE LIST
    SDL_GPUGraphicsPipelineCreateInfo pipelineLineInfo{
        .vertex_shader = vertexShader,
        .fragment_shader = lineFragmentShader,
        .primitive_type = SDL_GPU_PRIMITIVETYPE_LINELIST
    };

    SDL_GPUGraphicsPipelineCreateInfo blandPipelineInfo{
        .vertex_shader = vertexShader, //still alive here — do this before you release it
        .fragment_shader = blandColourShader,
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST
    };

    pipelineInfo.vertex_input_state.num_vertex_buffers = 1;
    pipelineInfo.vertex_input_state.vertex_buffer_descriptions = vertexBufferDesctiptions;
    pipelineInfo.vertex_input_state.num_vertex_attributes = sizeof(vertexAttributes) / sizeof(SDL_GPUVertexAttribute); //2: position, color
    pipelineInfo.vertex_input_state.vertex_attributes = vertexAttributes;

    //reuse vertex buffer attributes, descriptions and color target
    pipelineLineInfo.vertex_input_state.num_vertex_buffers = 1;
    pipelineLineInfo.vertex_input_state.vertex_buffer_descriptions = vertexBufferDesctiptions;
    pipelineLineInfo.vertex_input_state.num_vertex_attributes = sizeof(vertexAttributes) / sizeof(SDL_GPUVertexAttribute);
    pipelineLineInfo.vertex_input_state.vertex_attributes = vertexAttributes;

    pipelineInfo.target_info.num_color_targets = 1;
    pipelineInfo.target_info.color_target_descriptions = &colorTargetDescriptions;
    pipelineInfo.target_info.has_depth_stencil_target = true;
    pipelineInfo.target_info.depth_stencil_format = depthInfo.format;

    pipelineLineInfo.target_info.num_color_targets = 1;
    pipelineLineInfo.target_info.color_target_descriptions = &colorTargetDescriptions;
    pipelineLineInfo.target_info.has_depth_stencil_target = true;
    pipelineLineInfo.target_info.depth_stencil_format = depthInfo.format;

    //enable depth testing
    pipelineInfo.depth_stencil_state.enable_depth_test = true;
    pipelineInfo.depth_stencil_state.enable_depth_write = true;
    pipelineInfo.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    pipelineInfo.depth_stencil_state.compare_mask = 0xFF;
    pipelineInfo.depth_stencil_state.write_mask = 0xFF;

    pipelineLineInfo.depth_stencil_state.enable_depth_test = true;
    pipelineLineInfo.depth_stencil_state.enable_depth_write = false;
    pipelineLineInfo.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    pipelineLineInfo.depth_stencil_state.compare_mask = 0xFF;
    pipelineLineInfo.depth_stencil_state.write_mask = 0xFF;

    //Culling modes (for now None)
    pipelineInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pipelineInfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;

    pipelineLineInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pipelineLineInfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;

    //for star pipeline just copy existing pipeline info
    blandPipelineInfo.vertex_input_state = pipelineInfo.vertex_input_state;
    blandPipelineInfo.target_info = pipelineInfo.target_info;
    blandPipelineInfo.depth_stencil_state = pipelineInfo.depth_stencil_state;
    blandPipelineInfo.rasterizer_state = pipelineInfo.rasterizer_state;

    SLog2("Creating GPU pipelines %llu ms...", SDL_GetTicks());
    graphicsPipeline = SDL_CreateGPUGraphicsPipeline(m_gpuDevice.get(), &pipelineInfo);
    lineGraphicsPipeline = SDL_CreateGPUGraphicsPipeline(m_gpuDevice.get(), &pipelineLineInfo);
    blandGraphicsPipeline = SDL_CreateGPUGraphicsPipeline(m_gpuDevice.get(), &blandPipelineInfo);
    SLog2("Graphics pipelines created %llu ms...", SDL_GetTicks());

    if (!graphicsPipeline || !lineGraphicsPipeline) {
        SDL_LogError(APP_LOG_CATEGORY_VIDEO, "Pipeline creation failed");
        return FAILURE;
    }

    //we don't need to store the shaders after creating the pipeline
    SDL_ReleaseGPUShader(m_gpuDevice.get(), vertexShader);
    SDL_ReleaseGPUShader(m_gpuDevice.get(), fragmentShader);
    SDL_ReleaseGPUShader(m_gpuDevice.get(), lineFragmentShader);

    SDL_WaitForGPUIdle(m_gpuDevice.get());

    BuildCameraFromState();
    sceneCamera->UpdateCameraFrustrumCorners();

    this->cubeMesh = std::make_unique<Mesh>(cubeVerticies, std::size(cubeVerticies), cubeTriangles, std::size(cubeTriangles));

    SLog2("Creating player...");
    this->player = std::make_unique<Player>();

    SLog2("Creating managers...");
    this->textureManager = std::make_unique<TextureManager>(this->basePath);
    this->environmentManager = std::make_unique<EnvironmentManager>(m_gpuDevice.get());

    //texture manager config - to be replaced with threaded loading system and caching
    this->textureManager->AddEntryForBlockType(TextureManager::Dirt, "img\\dirt\\");
    this->textureManager->AddEntryForBlockType(TextureManager::OakLog, "img\\oak_log\\");

    if (!UploadDirtTexturesToGPU()) {
        return FAILURE;
    }

    SLog2("Creating noise...");
    noise = new SimplexNoise(noiseFrequency, noiseAmplitude, 0, 0);

    //because, unless it takes long time, at most 8 chunks can be queued to create
    toBeConstructedChunkPositions.reserve(8);

    //Construct default chunk
    ConstructChunkLineAtPosition(Vector<int>(0, 0, 0));

    std::string captureList[]{"models/sekretysalepsze"};

    loadObjectsFromBlenderFIle(captureList, 1);
    //TODO: replace erase because it is during the for looping thr. loadedObjects, maybe create copy vector ?
    for (auto createdObject: loadedObjects) {
        if (createdObject) {
            createdObject->Position = Vector<float>(2, 5, 2);
            createdObject->debug = true;

            auto foundChunk = ObjectsManager::findChunk(ObjectsManager::chunkLookupFromBlockPosition(createdObject->Position));

            SDL_Log("Object at %f,%f,%f has chunk at %i,%i,%i", createdObject->Position.x, createdObject->Position.y, createdObject->Position.z, foundChunk->atPosition.x, foundChunk->atPosition.y, foundChunk->atPosition.z);
            if (foundChunk == nullptr) {
                SDL_LogWarn(APP_LOG_CATEGORY_GENERIC, "No chunk found for created object");
                delete[] createdObject->mesh->triangles;
                delete[] createdObject->mesh->verticies;

                createdObject->mesh->Dispose();
                delete createdObject->mesh;
                loadedObjects.erase(std::ranges::remove(loadedObjects, createdObject).begin(), loadedObjects.end());

                delete createdObject;
                createdObject = nullptr;
            } else {
                foundChunk->tryInsert({createdObject->Position}, *createdObject);
            }
        }
    }

    SLog2("Creating chunk construction jthread %llums...", SDL_GetTicks());
    chunkConstructionThread = std::jthread([this](const std::stop_token &st) {
        while (!st.stop_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            if (st.stop_requested()) break;

            const Int3 chunkLookup = ObjectsManager::chunkLookupFromBlockPosition(cameraPositionSnapshot.zeroY());

            std::scoped_lock<std::mutex> lock(chunkQueueMutex); //lock because toBeConstructedChunkPositions

            //normal
            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(-1, 0, 0) * ObjectsManager::chunkSizeXYZ).zeroY());
            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(1, 0, 0) * ObjectsManager::chunkSizeXYZ).zeroY());

            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(0, 0, 1) * ObjectsManager::chunkSizeXYZ).zeroY());
            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(0, 0, -1) * ObjectsManager::chunkSizeXYZ).zeroY());

            //diagnal
            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(-1, 0, -1) * ObjectsManager::chunkSizeXYZ).zeroY());
            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(1, 0, -1) * ObjectsManager::chunkSizeXYZ).zeroY());

            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(-1, 0, 1) * ObjectsManager::chunkSizeXYZ).zeroY());
            toBeConstructedChunkPositions.push_back(chunkLookup + (Int3(1, 0, 1) * ObjectsManager::chunkSizeXYZ).zeroY());
        }
    });

    SLog2("Creating 200ms jthread %llums...", SDL_GetTicks());
    ThreadManager::Initialize_200msThread({environmentManager->constructSkyMeshVertices});

    //SkyStarsParticleSystem<skyStarsMaxParticles> skyStarSystem(m_gpuDevice.get(), noise);
    //skyStarSystem.daytimeFade = 1;
    std::array<Vector<float>, skyStarsMaxParticles> particlePositions;

    const Vector<double> epsilon = Vector<double>(Epsilon, Epsilon, Epsilon);

    for (size_t i = 0; i < skyStarsMaxParticles; i += 1) {
        auto noiseCoords = Vector(1.24, 4.21, 2.41) * i + epsilon;

        float noiseA = SimplexNoise::noise(noiseCoords.x, noiseCoords.z); //Height
        float noiseB = SimplexNoise::noise(noiseCoords.z, noiseCoords.x); //Width

        noiseA += 0.85f;
        noiseA /= 2;
        noiseA *= M_PI;
        noiseB *= 2 * M_PI;

        particlePositions[i] = Vector(noiseA, 0.45f, noiseB);

        // noiseCoords += Vector(i * 1.33f, 0, i * 0.71f);
        // noiseA = SimplexNoise::noise(noiseCoords.x, noiseCoords.z);
        // noiseA = std::fmod(noiseA, 1) + 0.85;
        // noiseA -= 1.75f;
        // particleScaleMultipliers[i] = noiseA;
    }

    //skyStarSystem.InsertParticlesByArray(&particlePositions[0], skyStarsMaxParticles);
    //this->skyStarsParticleSystem = std::make_unique<SkyStarsParticleSystem<skyStarsMaxParticles> >(skyStarSystem);

    chunkMeshStore = std::make_unique<ChunkMeshStore>(m_gpuDevice.get());

    frameProfiler.StartWindow(kFreeModeProfilerWindowFrames, "free");
    LogProfilerHeader();

    SDL_WaitForGPUIdle(m_gpuDevice.get()); //Block rendering and showing window until gpu is idle

    SLog1("Showing the window %llu ms...", SDL_GetTicks());

    //Creating gpu device in swap chain takes long time, people would see empty or trashed window, so we show window after some time
    if (!SDL_ShowWindow(m_Window.get())) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Could not show SDL window: %s", SDL_GetError());
        return FAILURE;
    }

    currentMillisecondsSinceStart = SDL_GetTicks();

    SLog1("All done %llu ms...", SDL_GetTicks());
    return CONTINUE;
}

SDL_AppResult App::Iterate() {
    frameProfiler.BeginFrame();

    if (sceneCamera != nullptr && !benchmarkActive) {
        MoveCameraBasedOnStates();
    }

    if (const auto result = OnUpdate(); result != SDL_APP_CONTINUE) {
        return result;
    }

    if (const auto result = OnRender(); result != SDL_APP_CONTINUE) {
        return result;
    }

    return CONTINUE;
}

GenericParticleSystem<particleSystemMaxParticles> *App::SpawnGenericParticleSystem(Vector<float> position, Vector<float> normal, float angleAllowance) {
    constexpr size_t numBreakParticles = particleSystemMaxParticles;
    auto *genericParticleSystem = new GenericParticleSystem<numBreakParticles>{m_gpuDevice.get(), 4};

    return genericParticleSystem;
}

SDL_AppResult App::Event(const SDL_Event *event) {
    switch (event->type) {
        case SDL_EVENT_QUIT:
            return SUCCESS;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (SDL_GetWindowID(m_Window.get()) == event->window.windowID) //For multiple windows
                return SUCCESS;
            return CONTINUE;
        case SDL_EVENT_KEY_DOWN:
            if (event->key.key == SDLK_ESCAPE) {
                return SUCCESS;
            }
            if (event->key.key == SDLK_W) {
                sceneCamera->SetMoveState(Camera::Forward, true);
            }

            if (event->key.key == SDLK_S) {
                sceneCamera->SetMoveState(Camera::Backward, true);
            }

            if (event->key.key == SDLK_A) {
                sceneCamera->SetMoveState(Camera::Left, true);
            }

            if (event->key.key == SDLK_D) {
                sceneCamera->SetMoveState(Camera::Right, true);
            }

            if (false && event->key.key == SDLK_SPACE) {
                auto raycastHit = RaycastRay(sceneCamera->Position, GetGravityVector().Normalized(), kCameraHeightAboveGround);
                if (raycastHit.hit) {
                    sceneCamera->SetMoveState(Camera::Up, true);
                }
            }

            if (event->key.key == SDLK_F) {
                sceneCamera->UpdateCameraFrustrumCorners();
            }

            if (event->key.key == SDLK_B && !event->key.repeat) {
                ToggleBenchmark();
            }

            if (event->key.key == SDLK_E) {
                ConstructTrenches();
                break;
                Vector cameraLookVector = sceneCamera->forward;

                auto result = RaycastRay(sceneCamera->Position, cameraLookVector.Normalized(), 5);
                if (result.hit) {
                    //spawn ground shot particle system
                    const int numBreakParticles = particleSystemMaxParticles; //depending on materials

                    if (numBreakParticles) {
                        Vector particlesNormal;
                        Mesh *hitObjMesh = result.hitObject->mesh;

                        float maxDst{-1};
                        Vector maxFaceNormal{};
                        for (decltype(hitObjMesh->numTriangles) i = 0; i < hitObjMesh->numTriangles; i += 1) {
                            auto triangle = hitObjMesh->triangles[i];
                            Face face{hitObjMesh->verticies[triangle.a], hitObjMesh->verticies[triangle.b], hitObjMesh->verticies[triangle.c]};

                            Vector faceCenter{
                                hitObjMesh->verticies[triangle.a].x + hitObjMesh->verticies[triangle.b].x + hitObjMesh->verticies[triangle.c].x,
                                hitObjMesh->verticies[triangle.a].y + hitObjMesh->verticies[triangle.b].y + hitObjMesh->verticies[triangle.c].y,
                                hitObjMesh->verticies[triangle.a].z + hitObjMesh->verticies[triangle.b].z + hitObjMesh->verticies[triangle.c].z
                            };

                            float dstSquared = std::sqrt((faceCenter - result.hitPosition).Magnitude());
                            if (maxDst > dstSquared) {
                                maxDst = dstSquared;
                                maxFaceNormal = face.GetFaceNormal();
                            }
                        }

                        SpawnGenericParticleSystem(result.hitPosition, maxFaceNormal, 10);
                    }
                }
            }

            if (event->key.key == SDLK_LSHIFT || event->key.key == SDLK_RSHIFT) {
                kMoveSpeed = kRunSpeed;
            }

            if (event->button.type == SDL_BUTTON_RIGHT || event->button.down) {
                sceneCamera->fovY = 15;
            }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event->button.button == SDL_BUTTON_RIGHT && event->button.down) {
                sceneCamera->fovY = 15;
            }
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event->button.button == SDL_BUTTON_RIGHT && !event->button.down) {
                sceneCamera->fovY = 80;
            }

            break;
        case SDL_EVENT_KEY_UP:
            if (event->key.key == SDLK_W && !event->key.down) {
                //MoveCameraLocal(Vector(0.f, 0.f, 1.f), kCameraMoveStep);
                sceneCamera->SetMoveState(Camera::Forward, false);
            }

            if (event->key.key == SDLK_S && !event->key.down) {
                // MoveCameraLocal(Vector(0.f, 0.f, -1.f), kCameraMoveStep);
                sceneCamera->SetMoveState(Camera::Backward, false);
            }

            if (event->key.key == SDLK_A && !event->key.down) {
                // MoveCameraLocal(Vector(-1.f, 0.f, 0.f), kCameraMoveStep);
                sceneCamera->SetMoveState(Camera::Left, false);
            }

            if (event->key.key == SDLK_D && !event->key.down) {
                // MoveCameraLocal(Vector(1.f, 0.f, 0.f), kCameraMoveStep);
                sceneCamera->SetMoveState(Camera::Right, false);
            }

            if (event->key.key == SDLK_SPACE && !event->key.down) {
                // MoveCameraLocal(Vector(0.f, .2f, 0.f), kCameraMoveStep);
                sceneCamera->SetMoveState(Camera::Up, false);
            }

            if (event->key.key == SDLK_LSHIFT && !event->key.down) {
                // MoveCameraLocal(Vector(0.f, -.2f, 0.f), kCameraMoveStep);
                sceneCamera->SetMoveState(Camera::Down, false);
            }

            if (event->key.key == SDLK_LSHIFT || event->key.key == SDLK_RSHIFT) {
                kMoveSpeed = kWalkSpeed;
            }

            break;

        // case SDL_EVENT_MOUSE_BUTTON_DOWN:
        //     break;

        case SDL_EVENT_MOUSE_MOTION:
            if (benchmarkActive) break;

            degreesCameraEulerAngle.y += (event->motion.xrel) * kMouseLookSensitivity;
            degreesCameraEulerAngle.x -= (event->motion.yrel) * kMouseLookSensitivity;
            degreesCameraEulerAngle.x = std::clamp(degreesCameraEulerAngle.x, -89.0f, 89.0f);

            RotateCameraLocal(degreesCameraEulerAngle);

        default:
            return CONTINUE;
    }

    return
            CONTINUE;
}

void App::Quit(SDL_AppResult result) {
    chunkConstructionThread.request_stop();
    chunkConstructionThread.join();

    frameProfiler.Report();

    auto quitStartTicks = SDL_GetTicks();
    SLog1("Quit event, freeing memory");

    SDL_WaitForGPUIdle(m_gpuDevice.get()); //Block thread until GPU is idle

    for (auto &particleSystem: particleSystems) {
        particleSystem->Dispose();
    }

    if (this->skyStarsParticleSystem) {
        skyStarsParticleSystem->Dispose();
    }

    if (chunkMeshStore) {
        chunkMeshStore->ReleaseAll();
    }

    if (graphicsPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(m_gpuDevice.get(), graphicsPipeline);
    }

    if (lineGraphicsPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(m_gpuDevice.get(), lineGraphicsPipeline);
    }

    if (blandGraphicsPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(m_gpuDevice.get(), blandGraphicsPipeline);
    }

    if (depthTexture) {
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), depthTexture);
    }

    if (normalTexture) {
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);
    }

    if (normalSampler) {
        SDL_ReleaseGPUSampler(m_gpuDevice.get(), normalSampler);
    }

    if (colourTexture) {
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
    }

    if (colourSampler) {
        SDL_ReleaseGPUSampler(m_gpuDevice.get(), colourSampler);
    }

    if (basePath) {
        SDL_free(basePath);
    }

    for (const auto &loadedObject: loadedObjects) {
        if (loadedObject == nullptr) continue; //idk why it would be nullptr but should be checked

        if (loadedObject->mesh) {
            loadedObject->mesh->Dispose();
            delete loadedObject->mesh;
        }

        delete loadedObject;
    }

    if (noise) {
        delete noise;
        noise = nullptr;
    }

    cubeMesh.reset();
    textureManager.reset();

    auto endTickDuration = (SDL_GetTicks() - quitStartTicks);
    SDL_Log("Quit took %zi ms", endTickDuration);

    SDL_ReleaseWindowFromGPUDevice(m_gpuDevice.get(), m_Window.get()); //Destroys window's swapchain texture

    m_Window.reset();
    m_gpuDevice.reset();
}

App::~App() = default;

void App::BuildToBeConstructedChunks() {
    std::scoped_lock lock(chunkQueueMutex);

    for (const auto &chunkPosition: toBeConstructedChunkPositions) {
        if (ObjectsManager::findChunk(chunkPosition) == nullptr) {
            ConstructChunkLineAtPosition(toVector<int>(chunkPosition));

            auto lookup = ObjectsManager::chunkLookupFromBlockPosition(toVector<float>(chunkPosition));
            ObjectsManager::markNeighborDirty(lookup, 0, 1);
            ObjectsManager::markNeighborDirty(lookup, 0, -1);
            ObjectsManager::markNeighborDirty(lookup, 1, 1);
            ObjectsManager::markNeighborDirty(lookup, 1, -1);
            ObjectsManager::markNeighborDirty(lookup, 2, 1);
            ObjectsManager::markNeighborDirty(lookup, 2, -1);
        }
    }

    toBeConstructedChunkPositions.clear();
}

void App::ToggleBenchmark() {
    if (sceneCamera == nullptr) return;

    benchmarkActive = !benchmarkActive;

    if (benchmarkActive) {
        benchmarkSavedPosition = sceneCamera->Position;
        benchmarkFrame = 0;
        frameProfiler.StartWindow(kBenchmarkLoopFrames, "benchmark");
        LogProfilerHeader();
        return;
    }

    frameProfiler.Report();
    sceneCamera->Position = benchmarkSavedPosition;
    RotateCameraLocal(degreesCameraEulerAngle);
    sceneCamera->cameraVelocity = Vector(0.f, 0.f, 0.f);
    frameProfiler.StartWindow(kFreeModeProfilerWindowFrames, "free");
}

void App::ApplyBenchmarkPose() const {
    const BenchmarkPose pose = BenchmarkPoseForFrame(benchmarkFrame);
    sceneCamera->Position = pose.position;
    sceneCamera->pitch = pose.lookDegrees.x;
    sceneCamera->yaw = pose.lookDegrees.y;
    sceneCamera->roll = pose.lookDegrees.z;

    sceneCamera->UpdateDirectionVectors();
    // RotateCameraLocal(pose.lookDegrees);
}

void App::LogProfilerHeader() const {
#ifdef NDEBUG
    SDL_Log("[Profiler] header: mode=%s present=%s NDEBUG=%s compiler=%s debugLevel=%d worldChunks=%zu chunkMap=%zu",
            benchmarkActive ? "benchmark" : "free", presentModeName, kNdebugState, kCompilerVersion, debugLevel,
            objectsManager ? objectsManager->worldChunks.size() : 0, objectsManager ? objectsManager->chunkMap.size() : 0);
#else
    SDL_Log("[Profiler] header: mode=%s present=%s compiler=%s debugLevel=%d worldChunks=%zu chunkMap=%zu",
            benchmarkActive ? "benchmark" : "free", presentModeName, kCompilerVersion, debugLevel,
            ObjectsManager::worldChunks.size(), ObjectsManager::chunkMap.size());
#endif
}

void App::ConstructTrenches() {
    std::mt19937_64 generator(std::random_device{}());
    bool chunksTrenchExitNumbers[3][3][4]{}; ///4 bits = 15 exits > 10 exits

    //TODO: i admit this probably is not the best code i could do here. To be optimized

    auto getExitOn = [&](int x, int y) -> int {
        return (chunksTrenchExitNumbers[x][y][0] ? 1 : 0) +
               (chunksTrenchExitNumbers[x][y][1] ? 2 : 0) +
               (chunksTrenchExitNumbers[x][y][2] ? 4 : 0) +
               (chunksTrenchExitNumbers[x][y][3] ? 8 : 0);
    };

    auto setExitOn = [&](int x, int y, int exitNumber) {
        for (int b = 0; b < 4; ++b) {
            chunksTrenchExitNumbers[x][y][b] = ((exitNumber >> b) & 1) != 0;
        }
    };

    //first do corners
    for (int X = 0; X < 3; X += 2) {
        for (int Y = 0; Y < 3; Y += 2) {
            if ((X == 0 && Y == 0)
                || (X == 0 && Y == 2)
                || (X == 2 && Y == 2)
                || (X == 2 && Y == 0)) {
                unsigned int number = generator() % (maxTrenchExits - 4) + 5;
                SDL_Log("Doing corner %i, %i exit; %u", X, Y, number);

                setExitOn(X, Y, number);
                SDL_Log("Corner has value %i because %i,%i,%i,%i", getExitOn(X, Y),
                        chunksTrenchExitNumbers[X][Y][0] ? 1 : 0,
                        chunksTrenchExitNumbers[X][Y][1] ? 1 : 0,
                        chunksTrenchExitNumbers[X][Y][2] ? 1 : 0,
                        chunksTrenchExitNumbers[X][Y][3] ? 1 : 0);
            }
        }
    }

    int topLeftExits[]{1, 5, 6, 10};
    int topRightExits[]{2, 5, 7, 9};
    int bottomLeftExits[]{3, 6, 8, 9};
    int bottomRightExits[]{4, 7, 8, 10};

    auto containsExit = [&](int exit, int array[], int arraySize) {
        return std::find(array, array + arraySize, exit) != array + arraySize;
    };

    auto checkExit = [&](int exit, int array[]) {
        return exit != 0 && containsExit(exit, array, 4);
    };

    //then do borders
    for (int x = 0; x < 3; x++) {
        for (int y = 0; y < 3; y++) {
            if ((x == 0 && y == 0) || (x == 0 && y == 2) || (x == 2 && y == 2) || (x == 2 && y == 0)) {
                continue;
            };

            if (x == 0 || y == 0 || x == 2 || y == 2) {
                //border but not corner

                int exitOnBorderAbove{};
                int exitOnBorderRight{};
                if (y != 2 && y != 0) {
                    exitOnBorderAbove = getExitOn(x, y - 1);
                    if (exitOnBorderAbove == 0) {
                        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Emergency 1 at %i,%i", x, y);
                        return;
                    }
                }

                if (x != 2 && x != 0) {
                    exitOnBorderRight = getExitOn(x + 1, y);
                    if (exitOnBorderRight == 0) {
                        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Emergency 2 at %i,%i", x, y);
                        return;
                    }
                }

                std::vector<int> possibleExits;

                //since order goes -> and down but no symbol for that, just check top left verticies
                /*
                if (checkExit(exitOnBorderAbove, bottomLeftExits) || checkExit(exitOnBorderRight, topRightExits)) {
                    possibleExits.push_back(1);
                }

                if (checkExit(exitOnBorderAbove, bottomRightExits)) {
                    possibleExits.push_back(2);
                }

                if (checkExit(exitOnBorderRight, bottomRightExits)) {
                    possibleExits.push_back(3);
                }

                if (true) {
                    possibleExits.push_back(4);
                }
                */

                if (checkExit(exitOnBorderAbove, bottomLeftExits) || checkExit(exitOnBorderRight, topRightExits)) {
                    possibleExits.push_back(5);
                }

                if (checkExit(exitOnBorderRight, topRightExits) || checkExit(exitOnBorderRight, bottomRightExits) || checkExit(exitOnBorderAbove, bottomLeftExits)) {
                    possibleExits.push_back(6);
                }

                if (checkExit(exitOnBorderAbove, bottomRightExits)) {
                    possibleExits.push_back(7);
                }

                if (checkExit(exitOnBorderRight, bottomRightExits)) {
                    possibleExits.push_back(8);
                }

                if (checkExit(exitOnBorderAbove, bottomRightExits) || checkExit(exitOnBorderRight, bottomRightExits)) {
                    possibleExits.push_back(9);
                }

                if (checkExit(exitOnBorderAbove, bottomLeftExits) || checkExit(exitOnBorderRight, topRightExits)) {
                    possibleExits.push_back(10);
                }

                if (possibleExits.empty()) {
                    SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Empty posible exits");
                    return;
                }

                unsigned int number = generator();
                int randomExit = possibleExits[number % possibleExits.size()];

                SDL_Log("Doing border %i, %i exit; %i", x, y, randomExit);

                setExitOn(x, y, randomExit);
            }
        }
    }

    //then do inside
    for (int x = 1; x < 2; x++) {
        for (int y = 1; y < 2; y++) {
            int exitOnBorderAbove{};
            int exitOnBorderRight{};
            exitOnBorderAbove = getExitOn(x, y - 1);
            if (exitOnBorderAbove == 0) {
                SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Emergency 4 at %i,%i", x, y);
                return;
            }

            exitOnBorderRight = getExitOn(x + 1, y);
            if (exitOnBorderRight == 0) {
                SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Emergency 5 at %i,%i", x, y);
                return;
            }

            std::vector<int> possibleExits;

            //since order goes -> and down but no symbol for that, just check top left verticies
            /*if (checkExit(exitOnBorderAbove, bottomLeftExits) || checkExit(exitOnBorderRight, topRightExits)) {
                //possibleExits.push_back(1);
            }

            if (checkExit(exitOnBorderAbove, bottomRightExits)) {
                //possibleExits.push_back(2);
            }

            if (checkExit(exitOnBorderRight, bottomRightExits)) {
                //possibleExits.push_back(3);
            }

            if (true) {
                //possibleExits.push_back(4);
            }
            */

            if (checkExit(exitOnBorderAbove, bottomLeftExits) || checkExit(exitOnBorderRight, topRightExits)) {
                possibleExits.push_back(5);
            }

            if (checkExit(exitOnBorderRight, topRightExits) || checkExit(exitOnBorderRight, bottomRightExits) || checkExit(exitOnBorderAbove, bottomLeftExits)) {
                possibleExits.push_back(6);
            }

            if (checkExit(exitOnBorderAbove, bottomRightExits)) {
                possibleExits.push_back(7);
            }

            if (checkExit(exitOnBorderRight, bottomRightExits)) {
                possibleExits.push_back(8);
            }

            if (checkExit(exitOnBorderAbove, bottomRightExits) || checkExit(exitOnBorderRight, bottomRightExits)) {
                possibleExits.push_back(9);
            }

            if (checkExit(exitOnBorderAbove, bottomLeftExits) || checkExit(exitOnBorderRight, topRightExits)) {
                possibleExits.push_back(10);
            }

            if (possibleExits.empty()) {
                SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Empty posible exits");
                return;
            }

            unsigned int number = generator();
            int randomExit = possibleExits[number % possibleExits.size()];

            SDL_Log("Doing inside %i, %i exit; %i", x, y, randomExit);

            setExitOn(x, y, randomExit);
        }
    }

    //finally spawn. Atp everything should have a value
    for (int x = 0; x < 3; x++) {
        for (int y = 0; y < 3; y++) {
            auto chunksTrenchExitNumber = chunksTrenchExitNumbers[x][y];
            SDL_Log("Spawning trenches inside %i, %i have numbers %i,%i,%i,%i", x, y, chunksTrenchExitNumber[0], chunksTrenchExitNumber[1], chunksTrenchExitNumber[2], chunksTrenchExitNumber[3]);
            unsigned int number = generator();
            int randomExit = getExitOn(x, y);
            if (randomExit == 0) {
                SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Emergency 4");
                return;
            }

            SDL_Log("Chunk trench random number %u", number);

            //holy shit if not for auto type should be bool (*trenchMap)[16]
            auto trenchMap = ConstructTrenchInChunk(randomExit, number);

            Int3 chunkLookup{(x - 1) * ObjectsManager::chunkSizeXYZ, 0, (y - 1) * ObjectsManager::chunkSizeXYZ};
            Chunk<ObjectsManager::chunkSizeXYZ> *chunk = ObjectsManager::findChunk(chunkLookup);

            //All happens once during construction (presumebly) so it is not end of the world if its badly optimized
            if (chunk != nullptr) {
                for (int blockX = 0; blockX < ObjectsManager::chunkSizeXYZ; blockX++) {
                    for (int blockZ = 0; blockZ < ObjectsManager::chunkSizeXYZ; blockZ++) {
                        if (trenchMap[blockX][blockZ] == 1) {
                            int highestYAtXZ = -1;
                            for (int blockY = 0; blockY < ObjectsManager::chunkSizeXYZ; blockY++) {
                                if (chunk->returnObjectBasedOnPosition(ConvertFromTo<int, float>(Vector(blockX, blockY, blockZ))) != nullptr) {
                                    highestYAtXZ = blockY;
                                } else {
                                    break;
                                }
                            }

                            if (highestYAtXZ == -1) {
                                //no object in chunk there?
                                SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Emergency 5");
                                continue;
                            }

                            //blocks are made on stack so no delete
                            chunk->tryRemove(Vector(blockX, highestYAtXZ, blockZ));
                            chunk->tryRemove(Vector(blockX, highestYAtXZ - 1, blockZ));
                        }
                    }
                }
            }
            delete[] trenchMap;
        }
    }
}

bool App::UploadDirtTexturesToGPU() {
    if (this->textureManager == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "No texture manager.");
        return false;
    }

    SDL_Surface *convertedColourSurface = this->textureManager->loadSurfaceFromTexture(TextureManager::Dirt, TextureManager::Colour);
    SDL_Surface *convertedNormalSurface = this->textureManager->loadSurfaceFromTexture(TextureManager::Dirt, TextureManager::Normal);

    // Create the GPU texture
    SDL_GPUTextureCreateInfo colourTextureInfo = {};
    colourTextureInfo.type = SDL_GPU_TEXTURETYPE_2D;
    colourTextureInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    colourTextureInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    colourTextureInfo.width = (Uint32) convertedColourSurface->w;
    colourTextureInfo.height = (Uint32) convertedColourSurface->h;
    colourTextureInfo.layer_count_or_depth = 1;
    colourTextureInfo.num_levels = 1;
    colourTextureInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

    SDL_GPUTextureCreateInfo normalTextureInfo = {};
    normalTextureInfo.type = SDL_GPU_TEXTURETYPE_2D;
    normalTextureInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    normalTextureInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    normalTextureInfo.width = (Uint32) convertedNormalSurface->w;
    normalTextureInfo.height = (Uint32) convertedNormalSurface->h;
    normalTextureInfo.layer_count_or_depth = 1;
    normalTextureInfo.num_levels = 1;
    normalTextureInfo.sample_count = SDL_GPU_SAMPLECOUNT_1;

    colourTexture = SDL_CreateGPUTexture(m_gpuDevice.get(), &colourTextureInfo);
    normalTexture = SDL_CreateGPUTexture(m_gpuDevice.get(), &normalTextureInfo);

    SLog1(
        "colour=%ux%u | normal=%ux%u",
        colourTextureInfo.width,
        colourTextureInfo.height,
        normalTextureInfo.width,
        normalTextureInfo.height
    );

    if (colourTexture == nullptr || normalTexture == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "SDL_CreateGPUTexture failed");
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_DestroySurface(convertedColourSurface);
        SDL_DestroySurface(convertedNormalSurface);
        return false;
    }

    //Transfer buffer
    const Uint32 colourSizeInBytes = colourTextureInfo.height * colourTextureInfo.width * BytesPerPixel;
    const Uint32 normalSizeInBytes = normalTextureInfo.height * normalTextureInfo.width * BytesPerPixel;

    SDL_GPUTransferBufferCreateInfo colourTransferBufferInfo = {};
    colourTransferBufferInfo.size = colourSizeInBytes;
    colourTransferBufferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;

    SDL_GPUTransferBufferCreateInfo normalTransferBufferInfo = {};
    normalTransferBufferInfo.size = normalSizeInBytes;
    normalTransferBufferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;

    SDL_GPUTransferBuffer *colourTransferBuffer = SDL_CreateGPUTransferBuffer(m_gpuDevice.get(), &colourTransferBufferInfo);
    SDL_GPUTransferBuffer *normalTransferBuffer = SDL_CreateGPUTransferBuffer(m_gpuDevice.get(), &normalTransferBufferInfo);

    if (colourTransferBuffer == nullptr || normalTransferBuffer == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Transfer buffer creation failed: %s", SDL_GetError());

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_DestroySurface(convertedColourSurface);
        SDL_DestroySurface(convertedNormalSurface);
        return false;
    }

    //Map and copy row by row
    Uint8 *colourTransferMapped = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer, false));
    Uint8 *normalTransferMapped = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer, false));

    if (colourTransferMapped == nullptr || normalTransferMapped == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "SDL_MapGPUTransferBuffer failed: %s", SDL_GetError());

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);
        SDL_DestroySurface(convertedColourSurface);
        SDL_DestroySurface(convertedNormalSurface);
        return false;
    }

    Uint8 *colourSourcePixels, *normalSourcePixels;
    colourSourcePixels = static_cast<Uint8 *>(convertedColourSurface->pixels);
    normalSourcePixels = static_cast<Uint8 *>(convertedNormalSurface->pixels);

    const Uint32 normalBytesPerRow = normalTextureInfo.width * BytesPerPixel;
    const Uint32 colourBytesPerRow = colourTextureInfo.width * BytesPerPixel;

    for (Uint32 y = 0; y < colourTextureInfo.height; ++y) {
        SDL_memcpy(colourTransferMapped + (y * colourBytesPerRow),
                   colourSourcePixels + (y * convertedColourSurface->pitch),
                   colourBytesPerRow);
    }
    for (Uint32 y = 0; y < normalTextureInfo.height; ++y) {
        SDL_memcpy(normalTransferMapped + (y * normalBytesPerRow),
                   normalSourcePixels + (y * convertedNormalSurface->pitch),
                   normalBytesPerRow);
    }

    SDL_DestroySurface(convertedColourSurface);
    SDL_DestroySurface(convertedNormalSurface);

    SDL_UnmapGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
    SDL_UnmapGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

    //Upload
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_gpuDevice.get());

    if (cmd == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Acquire command buffer failed: %s", SDL_GetError());

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);
        return false;
    }

    SDL_GPUCopyPass *colourCopyPass = SDL_BeginGPUCopyPass(cmd);
    if (colourCopyPass == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Begin copy pass failed: %s", SDL_GetError());

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_SubmitGPUCommandBuffer(cmd);
        return false;
    }

    SDL_GPUTextureTransferInfo colourSourceInfo = {};
    colourSourceInfo.transfer_buffer = colourTransferBuffer;
    colourSourceInfo.offset = 0;
    colourSourceInfo.pixels_per_row = colourTextureInfo.width;
    colourSourceInfo.rows_per_layer = colourTextureInfo.height;

    SDL_GPUTextureRegion colourDestinationInfo = {};
    colourDestinationInfo.texture = colourTexture;
    colourDestinationInfo.layer = 0;
    colourDestinationInfo.x = 0;
    colourDestinationInfo.y = 0;
    colourDestinationInfo.z = 0;
    colourDestinationInfo.w = colourTextureInfo.width;
    colourDestinationInfo.h = colourTextureInfo.height;
    colourDestinationInfo.d = 1;

    SDL_UploadToGPUTexture(colourCopyPass, &colourSourceInfo, &colourDestinationInfo, false);
    SDL_EndGPUCopyPass(colourCopyPass);

    SDL_GPUCopyPass *normalCopyPass = SDL_BeginGPUCopyPass(cmd);
    if (normalCopyPass == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Begin copy pass failed: %s", SDL_GetError());

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_SubmitGPUCommandBuffer(cmd);
        return false;
    }

    SDL_GPUTextureTransferInfo normalSourceInfo = {};
    normalSourceInfo.transfer_buffer = normalTransferBuffer;
    normalSourceInfo.offset = 0;
    normalSourceInfo.pixels_per_row = normalTextureInfo.width;
    normalSourceInfo.rows_per_layer = normalTextureInfo.height;

    SDL_GPUTextureRegion normalDestinationInfo = {};
    normalDestinationInfo.texture = normalTexture;
    normalDestinationInfo.layer = 0;
    normalDestinationInfo.x = 0;
    normalDestinationInfo.y = 0;
    normalDestinationInfo.z = 0;
    normalDestinationInfo.w = normalTextureInfo.width;
    normalDestinationInfo.h = normalTextureInfo.height;
    normalDestinationInfo.d = 1;

    SDL_UploadToGPUTexture(normalCopyPass, &normalSourceInfo, &normalDestinationInfo, false);
    SDL_EndGPUCopyPass(normalCopyPass);

    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Submit command buffer failed: %s", SDL_GetError());
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), colourTexture);
        SDL_ReleaseGPUTexture(m_gpuDevice.get(), normalTexture);

        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
        SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

        SDL_DestroySurface(convertedColourSurface);
        SDL_DestroySurface(convertedNormalSurface);
        return false;
    }

    SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), colourTransferBuffer);
    SDL_ReleaseGPUTransferBuffer(m_gpuDevice.get(), normalTransferBuffer);

    SDL_DestroySurface(convertedColourSurface);
    SDL_DestroySurface(convertedNormalSurface);

    //Create sampler for the texture
    SDL_GPUSamplerCreateInfo samplerInfo = {};
    samplerInfo.min_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    samplerInfo.max_lod = 1.0f;

    colourSampler = SDL_CreateGPUSampler(m_gpuDevice.get(), &samplerInfo);
    normalSampler = SDL_CreateGPUSampler(m_gpuDevice.get(), &samplerInfo);

    if (colourSampler == nullptr || normalSampler == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Sampler creation failed: %s", SDL_GetError());
        return false;
    }

    SLog1("Texture loaded successfully: %dx%d and %dx%d", colourTextureInfo.width, colourTextureInfo.height, normalTextureInfo.width, normalTextureInfo.height);
    return true;
}

SDL_AppResult App::OnUpdate() {
    deltaTimeMS = SDL_GetTicks() - currentMillisecondsSinceStart;
    sceneCamera->deltaTimeMS = deltaTimeMS;

    for (auto &particleSystem: particleSystems) {
        if (particleSystem != nullptr) {
            particleSystem->TickParticleSystem(deltaTimeMS);
            if (!particleSystem->toBeDestroyed) {
                particleSystem->UpdateParticleSystem();
            }
        }
    }

    //keep reset of particlesystem outside of first loop
    for (auto &particleSystem: particleSystems) {
        if (particleSystem->toBeDestroyed) {
            particleSystem.reset();
        }
    }

    if (this->skyStarsParticleSystem) {
        this->skyStarsParticleSystem->TickParticleSystem(deltaTimeMS);
        if (!this->skyStarsParticleSystem->toBeDestroyed) {
            this->skyStarsParticleSystem->worldOffset = Vector<float>(sceneCamera->Position.x, 0, sceneCamera->Position.z);
            this->skyStarsParticleSystem->UpdateParticleSystem();
        } else {
            this->skyStarsParticleSystem.reset();
        }
    }

    if (environmentManager) {
        //update BOTH angles
        //environmentManager->sunBeta -= 15.f * DEG_2_RAD * static_cast<float>(deltaTimeMS) / 1000.0f;
        EnvironmentManager::sunAlpha += 30.f * DEG_2_RAD * static_cast<float>(deltaTimeMS) / 1000.0f;

        EnvironmentManager::skyMeshPosition = this->sceneCamera->Position;
        EnvironmentManager::dirty = true;
    }

    std::erase_if(particleSystems, [](const auto &ps) {
        return !ps;
    });

    currentMillisecondsSinceStart = SDL_GetTicks();

    // std::scoped_lock lock(chunkQueueMutex);
    cameraPositionSnapshot = sceneCamera->Position;
    BuildToBeConstructedChunks();

    if (benchmarkActive) {
        ApplyBenchmarkPose();
        benchmarkFrame += 1;
        return CONTINUE;
    }

    sceneCamera->MoveCameraBasedOnVelocity();

    auto hit = RaycastRay(sceneCamera->Position, GetGravityVector().Normalized(), kCameraHeightAboveGround);
    if (hit.hit) {
        sceneCamera->ResetVelocityAlongWorldAxis(GetGravityVector().Normalized());
        sceneCamera->Position.y = hit.hitPosition.y + kBlockHalfExtent + kCameraHeightAboveGround;
    } else {
        sceneCamera->AddForceThisTick((GetGravityVector() * ((float) deltaTimeMS / 1000.f * kGravityMultiplier)));
    }

    //temporary
    if (sceneCamera->Position.y < cameraMinYPosition) {
        sceneCamera->ResetVelocityAlongWorldAxis(GetGravityVector());
        sceneCamera->Position.y = cameraMinYPosition + kCameraHeightAboveGround;
    }

    return CONTINUE;
}

void App::ConstructChunkLineAtPosition(Vector<int> atPos, bool flat) const {
    std::vector<Chunk<ObjectsManager::chunkSizeXYZ> > yChunks;
    for (int x = 0; x < ObjectsManager::chunkSizeXYZ; x += 1) {
        for (int z = 0; z < ObjectsManager::chunkSizeXYZ; z += 1) {
            const float worldX = atPos.x + static_cast<float>(x);
            const float worldZ = atPos.z + static_cast<float>(z);

            float rawNoiseVal = SimplexNoise::noise((worldX * noise->mFrequency) + Epsilon, (worldZ * noise->mFrequency) + Epsilon); //[-1,1]
            int rawNoiseValInt{0};

            rawNoiseVal = rawNoiseVal + 1; //[0,1]
            rawNoiseVal = rawNoiseVal * 2; //[0,2]
            rawNoiseValInt = toInt<double>(pow(generationPowerBase, rawNoiseVal));

            int distToGroundZero = rawNoiseValInt - groundZeroYLevel;
            int firstChunkBlocks = distToGroundZero % 16;
            int numChunksOnY = static_cast<int>(ceil(distToGroundZero / 16.00)); //ceil rounds up

            Chunk<ObjectsManager::chunkSizeXYZ> *currentlyWorkingChunk = nullptr; //TODO: replace w index

            //Chunk at index 0 is the "highest chunk"
            for (int chunkI = 0; chunkI < numChunksOnY; chunkI += 1) {
                for (int chunkY = (chunkI == 0 ? firstChunkBlocks : 16) - 1; chunkY >= 0; chunkY--) {
                    auto value = SimplexNoise::noise(worldX, -chunkI * ObjectsManager::chunkSizeXYZ + chunkY, worldZ);
                    value = (value + 1) / 2; //[0,1]

                    //use density falloff function so blocks higher up have less chance of being populated
                    value /= generationDensityFalloff(-(chunkI * ObjectsManager::chunkSizeXYZ) + chunkY);

                    //clamp value to be in range [0,1]
                    value = std::clamp(value, 0.0f, 1.0f);

                    if (value < worldGenerationDensity) {
                        Vector currentPlacePos = Vector(atPos.x, atPos.y - (chunkI * ObjectsManager::chunkSizeXYZ), atPos.z);
                        for (const auto &chunk: yChunks) {
                            if (chunk.PositionInBounds(currentPlacePos)) {
                                currentlyWorkingChunk = const_cast<Chunk<ObjectsManager::chunkSizeXYZ> *>(&chunk);
                                //SLog2("Found chunk at %f,%f,%f", currentPlacePos.x, currentPlacePos.y, currentPlacePos.z);
                                break;
                            }
                        }

                        if (currentlyWorkingChunk == nullptr) {
                            Chunk<ObjectsManager::chunkSizeXYZ> newChunk(Vector<int>(atPos.x, atPos.y - (chunkI * ObjectsManager::chunkSizeXYZ), atPos.z));
                            yChunks.push_back(std::move(newChunk));
                            currentlyWorkingChunk = &yChunks.back();

                            SLog2("Creating new chunk at %f,%f,%f", currentPlacePos.x, currentPlacePos.y, currentPlacePos.z);
                        }

                        if (currentlyWorkingChunk == nullptr) {
                            throw std::runtime_error("Failed to create chunk");
                            return;
                        }

                        currentlyWorkingChunk->tryInsert(Vector(x, chunkY, z), {cubeMesh.get(), Vector<float>(x, -chunkI * ObjectsManager::chunkSizeXYZ + chunkY, z)});
                    }
                }
            }
        }
    }

    for (const auto &chunk: yChunks) {
        ObjectsManager::worldChunks.push_back(chunk);
        ObjectsManager::chunkMap.insert({toInt3(chunk.atPosition), ObjectsManager::worldChunks.size() - 1});
    }
}

auto App::ConstructTrenchInChunk(int firstPlace, unsigned int randomNumber) -> bool(*)[16] {
    auto atPos = [](unsigned int number, int pos) {
        return (int) pow(10, pos) % 10;
    };

    constexpr int maxIdx = ObjectsManager::chunkSizeXYZ - 1;
    auto trenchChunkMap = new bool [maxIdx + 1][maxIdx + 1]();

    int exit = firstPlace - 1;

    switch (exit) {
        case 0: {
            trenchChunkMap[0][0] = true;
            break;
        }
        case 1: {
            trenchChunkMap[maxIdx][0] = true;
            break;
        }
        case 2: {
            trenchChunkMap[0][maxIdx] = true;
            break;
        }
        case 3: {
            trenchChunkMap[maxIdx][maxIdx] = true;
            break;
        }

        case 4: {
            trenchChunkMap[0][0] = true;
            trenchChunkMap[maxIdx][0] = true;
            break;
        }

        case 5: {
            trenchChunkMap[0][0] = true;
            trenchChunkMap[0][maxIdx] = true;
            break;
        }

        case 6: {
            trenchChunkMap[maxIdx][0] = true;
            trenchChunkMap[maxIdx][maxIdx] = true;
            break;
        }

        case 7: {
            trenchChunkMap[0][maxIdx] = true;
            trenchChunkMap[maxIdx][maxIdx] = true;
            break;
        }

        case 8: {
            trenchChunkMap[0][maxIdx] = true;
            trenchChunkMap[maxIdx][0] = true;
            break;
        }

        case 9: {
            trenchChunkMap[0][0] = true;
            trenchChunkMap[maxIdx][maxIdx] = true;
            break;
        }

        default: break; //shouldn t trigger
    }

    //trench always has 2 exits/entrances
    int trenchExit1X = -1, trenchExit1Y = -1;
    int trenchExit2X = -1, trenchExit2Y = -1;
    switch (exit) {
        case 0: {
            trenchExit1X = trenchExit1Y = 0;
            break;
        }
        case 1: {
            trenchExit1X = maxIdx;
            trenchExit1Y = 0;
            break;
        }
        case 2: {
            trenchExit1X = 0;
            trenchExit1Y = maxIdx;
            break;
        }
        case 3: {
            trenchExit1X = maxIdx;
            trenchExit1Y = maxIdx;
            break;
        }

        case 4: {
            trenchExit1X = 0;
            trenchExit1Y = 0;

            trenchExit2X = maxIdx;
            trenchExit2Y = 0;
            break;
        }

        case 5: {
            trenchExit1X = 0;
            trenchExit1Y = 0;

            trenchExit2X = 0;
            trenchExit2Y = maxIdx;
            break;
        }

        case 6: {
            trenchExit1X = maxIdx;
            trenchExit1Y = 0;

            trenchExit2X = maxIdx;
            trenchExit2Y = maxIdx;
            break;
        }

        case 7: {
            trenchExit1X = 0;
            trenchExit1Y = maxIdx;

            trenchExit2X = maxIdx;
            trenchExit2Y = maxIdx;
            break;
        }

        case 8: {
            trenchExit1X = 0;
            trenchExit1Y = maxIdx;

            trenchExit2X = maxIdx;
            trenchExit2Y = 0;
            break;
        }

        case 9: {
            trenchExit1X = 0;
            trenchExit1Y = 0;

            trenchExit2X = maxIdx;
            trenchExit2Y = maxIdx;
            break;
        }

        default: break; //shouldn t trigger
    }

    //determine shape; 9 - most straight, 0 - most wiggly
    auto secondPlace = atPos(randomNumber, 1);
    double trenchStraightness = static_cast<double>(secondPlace) / 9; //[0,1]

    //determine structure of trench - should it end exactly at opposite side (0) or end halfway through (9)
    auto thirdPlace = atPos(randomNumber, 2);
    double trenchConnectiveness = static_cast<double>(thirdPlace) / 9;


    trenchChunkMap[trenchExit1X][trenchExit1Y] = true;
    if (trenchExit2X >= 0 && trenchExit2X < ObjectsManager::chunkSizeXYZ && trenchExit2Y >= 0 && trenchExit2Y < ObjectsManager::chunkSizeXYZ) {
        trenchChunkMap[trenchExit2X][trenchExit2Y] = true;

        //find connection vector
        double toExit2X = (trenchExit2X - trenchExit1X) * trenchConnectiveness;
        double toExit2Y = (trenchExit2Y - trenchExit1Y) * trenchConnectiveness;

        //maxIdx*2 is minimum steps
        int numSteps = maxIdx * 2; //std::ceil(std::sqrt((toExit2X * toExit2X) + (toExit2Y * toExit2Y)));
        numSteps = std::ceil(static_cast<float>(numSteps) * (1 + trenchStraightness));

        int x = trenchExit1X;
        int y = trenchExit1Y;

        for (int i = 0; i < numSteps; i += 1) {
            int xDiff = trenchExit2X - x;
            int yDiff = trenchExit2Y - y;

            int difference = xDiff > yDiff ? (xDiff - yDiff) : 1 - (xDiff - yDiff);
            int xLikeliness = difference / static_cast<float>(numSteps - i);
            int r = rand() % 100;
            r *= (xLikeliness + 1) / 2;

            if (r < 50) {
                x += 1;
            } else {
                y += 1;
            }

            if (std::abs(xDiff) >= std::abs(yDiff)) {
                if (xDiff != 0) x += (xDiff > 0 ? 1 : -1);
                else if (yDiff != 0) y += (yDiff > 0 ? 1 : -1);
            } else {
                if (yDiff != 0) y += (yDiff > 0 ? 1 : -1);
                else if (xDiff != 0) x += (xDiff > 0 ? 1 : -1);
            }

            if (x == trenchExit2X && y == trenchExit2Y) {
                break;
            }

            if (x >= 0 && x < ObjectsManager::chunkSizeXYZ && y >= 0 && y < ObjectsManager::chunkSizeXYZ) {
                trenchChunkMap[x][y] = true;
            }
        }
    }

    return trenchChunkMap;
}

RaycastHit App::CheckIsPointInsideAny(Vector<float> point) {
    const Vector<int> worldBlockPosition = ConvertFromTo<float, int>(BlockPositionFromPoint(point));
    const Int3 chunkLookup = ObjectsManager::chunkLookupFromBlockPosition(worldBlockPosition);

    auto iterator = ObjectsManager::chunkMap.find(chunkLookup); //std::make_pair(chunkX, chunkZ));
    if (iterator != ObjectsManager::chunkMap.end()) {
        auto &chunk = ObjectsManager::worldChunks[iterator->second];
        const Vector<int> blockPosition = worldBlockPosition - chunk.atPosition;

        const auto blockAt = chunk.tryGet<int>(blockPosition);
        if (blockAt != nullptr) {
            return RaycastHit{
                .hit = true,
                .blockType = blockAt->blockType,
                .hitPosition = blockAt->Position + ConvertFromTo<int, float>(chunk.atPosition)
            };
        }
    }

    return RaycastHit_NULL;
}

///3D implementation of DDA alg. from this source: https://aaaa.sh/creatures/dda-algorithm-interactive/
RaycastHit App::RaycastRay(Vector<float> pos, Vector<float> normDir, float maxDistance) {
    normDir = normDir.Normalized();
    if (normDir.Magnitude() == 0.f || maxDistance < 0.f) {
        return RaycastHit_NULL;
    }

    Vector<int> signVector = Vector<int>(signOf(normDir.x), signOf(normDir.y), signOf(normDir.z));
    Vector<float> mapCheck = BlockPositionFromPoint(pos);
    const float infinity = std::numeric_limits<float>::infinity();

    Vector<float> rayUnitStepSize(
        normDir.x == 0.f ? infinity : std::fabs(1.f / normDir.x),
        normDir.y == 0.f ? infinity : std::fabs(1.f / normDir.y),
        normDir.z == 0.f ? infinity : std::fabs(1.f / normDir.z)
    );

    Vector<float> rayLength(
        normDir.x > 0.f ? (mapCheck.x + kBlockHalfExtent - pos.x) * rayUnitStepSize.x : (pos.x - (mapCheck.x - kBlockHalfExtent)) * rayUnitStepSize.x,
        normDir.y > 0.f ? (mapCheck.y + kBlockHalfExtent - pos.y) * rayUnitStepSize.y : (pos.y - (mapCheck.y - kBlockHalfExtent)) * rayUnitStepSize.y,
        normDir.z > 0.f ? (mapCheck.z + kBlockHalfExtent - pos.z) * rayUnitStepSize.z : (pos.z - (mapCheck.z - kBlockHalfExtent)) * rayUnitStepSize.z
    );

    if (normDir.x == 0.f) rayLength.x = infinity;
    if (normDir.y == 0.f) rayLength.y = infinity;
    if (normDir.z == 0.f) rayLength.z = infinity;

    SLog2("Raycast debug:");
    SLog2("\tFrom %f,%f,%f", pos.x, pos.y, pos.z);
    SLog2("\tMap offset %f,%f,%f", mapCheck.x, mapCheck.y, mapCheck.z);
    SLog2("\tWith dir %f,%f,%f", normDir.x, normDir.y, normDir.z);
    SLog2("\tRay unit step size %f,%f,%f", rayUnitStepSize.x, rayUnitStepSize.y, rayUnitStepSize.z);
    SLog2("\tRay length %f,%f,%f", rayLength.x, rayLength.y, rayLength.z);

    float travelledDistance = 0.f;
    while (travelledDistance <= maxDistance) {
        SLog2("Checking position %f,%f,%f", mapCheck.x, mapCheck.y, mapCheck.z);

        RaycastHit result = CheckIsPointInsideAny(mapCheck);
        if (result.hit) {
            SLog2("Hit! At %f, %f, %f", mapCheck.x, mapCheck.y, mapCheck.z);
            return result;
        }

        if (rayLength.x <= rayLength.y && rayLength.x <= rayLength.z) {
            travelledDistance = rayLength.x;
            if (travelledDistance > maxDistance) break;
            mapCheck.x += signVector.x;
            rayLength.x += rayUnitStepSize.x;
        } else if (rayLength.y <= rayLength.z) {
            travelledDistance = rayLength.y;
            if (travelledDistance > maxDistance) break;
            mapCheck.y += signVector.y;
            rayLength.y += rayUnitStepSize.y;
        } else {
            travelledDistance = rayLength.z;
            if (travelledDistance > maxDistance) break;
            mapCheck.z += signVector.z;
            rayLength.z += rayUnitStepSize.z;
        }
    }

    return RaycastHit_NULL;
}

size_t split(const std::string &txt, std::vector<std::string> &strs, char ch) {
    size_t pos = txt.find(ch);
    size_t initialPos = 0;
    strs.clear();

    while (pos != std::string::npos) {
        strs.push_back(txt.substr(initialPos, pos - initialPos));
        initialPos = pos + 1;
        pos = txt.find(ch, initialPos);
    }

    if (initialPos < txt.size()) {
        strs.push_back(txt.substr(initialPos));
    } else if (initialPos == txt.size() && !strs.empty()) {
        strs.emplace_back("");
    }

    return strs.size();
}

void App::loadObjectsFromBlenderFIle(const std::string *paths, const size_t &numPaths) {
    for (size_t i = 0; i < numPaths; i += 1) {
        SLog2("Loading objects from %s", paths[i].c_str());
        auto newObject = loadObjectsFromBlenderFIle(*(paths + i));
        this->loadedObjects.push_back(newObject);
    }
}

Object *App::loadObjectsFromBlenderFIle(const std::string &path) const {
    std::string fullPath = std::string(basePath) + path + ".obj";
    SDL_IOStream *objectStream = SDL_IOFromFile(fullPath.c_str(), "rb");
    if (objectStream == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to open file %s: %s", fullPath.c_str(), SDL_GetError());
        return nullptr;
    }

    size_t numBytes = 0;
    auto data = SDL_LoadFile_IO(objectStream, &numBytes, true);
    auto textData = std::string{static_cast<char *>(data)};

    std::regex delim(R"(\bo\b)", std::regex_constants::icase);

    std::smatch m;
    std::vector<std::string> sections;

    if (std::regex_search(textData, m, delim)) {
        // m.suffix() = everything AFTER the first 'o'
        std::string tail = m.suffix().str();

        // Split the tail on the same delimiter
        std::sregex_token_iterator it(tail.begin(), tail.end(), delim, -1);
        std::sregex_token_iterator end;
        for (; it != end; ++it)
            sections.push_back(it->str());
    }

    ObjTextFileStage stage = PreObject;
    //stage = static_cast<ObjTextFileStage>(static_cast<int>(stage) + 1);
    std::string objectName; //unused for now

    std::vector<char> currentLine;
    std::vector<std::string> splitLine;

    std::vector<float> verticiesPositions; //in groups of 3 should be
    std::vector<float> verticiesNormals;
    std::vector<float> verticiesTangents;
    std::vector<Int3> objectTriangles;

    //sizeof(char) = 1 (byte) so can be used as index
    for (size_t index = 0; index <= numBytes; index += sizeof(char)) {
        char c = textData[index];

        //cariage returns - older windows versions used this as \n ?
        if (c == '\r') continue;

        if (c == '\n') {
            std::string str(currentLine.begin(), currentLine.end());
            if (!currentLine.empty()) {
                //whole line parsed
                std::string lineStr(currentLine.data(), currentLine.size());
                split(lineStr, splitLine, ' ');

                if (splitLine.empty()) continue;
                if (splitLine[0] == "o") {
                    stage = ObjectInit;
                }
                if (splitLine[0] == "v") {
                    stage = ObjectVerticies;
                }
                if (splitLine[0] == "vn") {
                    stage = ObjectVerticieNormals;
                }
                if (splitLine[0] == "vt") {
                    stage = ObjectVerticiesTangents;
                }
                if (splitLine[0] == "s") {
                    stage = ObjectMaterial;
                }
                if (splitLine[0] == "f") {
                    stage = ObjectFaces;
                }

                for (int i = 1; i < splitLine.size(); i += 1) {
                    if (stage == PreObject) {
                        //do nothing
                    } else if (stage == ObjectInit) {
                        //get name
                    } else if (stage == ObjectVerticies) {
                        //get verticies
                        float verticiePoint = std::stof(splitLine[i]);
                        verticiesPositions.push_back(verticiePoint);
                    } else if (stage == ObjectVerticieNormals) {
                        //get normals
                        float verticieNormal = std::stof(splitLine[i]);
                        verticiesNormals.push_back(verticieNormal);
                    } else if (stage == ObjectVerticiesTangents) {
                        //get tangents
                        float verticieTangent = std::stof(splitLine[i]);
                        verticiesTangents.push_back(verticieTangent);
                    } else if (stage == ObjectMaterial) {
                        //do nothnig
                    } else if (stage == ObjectFaces) {
                        //f vertex_idx/uv_idx/normal_idx vertex_idx/uv_idx/normal_idx vertex_idx/uv_idx/normal_idx
                        //f is NOT limited to 3 verticies

                        //face is first but we add one since first element is f
                        size_t numVerticies = splitLine.size() - 1; //exclude the first 'f' of course

                        assert(numVerticies % 3 == 0); //i am not dealing with bs quads and pentagons so make sure there is 3 verticies
                        int triangleFloats[3];
                        size_t triangleIndex = 0;

                        std::string a{};
                        for (const auto &x: splitLine) {
                            a += x + ' ';
                        }
                        a += '\n';

                        //SDL_Log("%s with size %i", a.c_str(), numVerticies);
                        for (size_t vert = 0; vert < numVerticies; vert += 1) {
                            const std::string &vertIndexes = splitLine[vert + 1];
                            std::vector<std::string> splitVertIndexes;
                            split(vertIndexes, splitVertIndexes, '/');

                            int triangleVertIndex = std::stoi(splitVertIndexes[0]) - 1;
                            //SDL_Log("Triangle vert index: %d from %s", triangleVertIndex, vertIndexes.c_str());

                            triangleFloats[triangleIndex++] = triangleVertIndex;

                            if (triangleIndex >= 3) {
                                objectTriangles.emplace_back(triangleFloats[0], triangleFloats[1], triangleFloats[2]);
                                //SDL_Log("Emplacing %i,%i,%i cuz of %i", triangleFloats[0], triangleFloats[1], triangleFloats[2], triangleIndex);
                                triangleIndex = 0;
                            }
                        }
                    }
                }

                currentLine.clear();
            }
            continue;
        }
        currentLine.push_back(c);
    }

    //free data
    SDL_free(data);

    auto *obj = new Object();
    auto *mesh = new Mesh();

    size_t numVerticies = verticiesPositions.size() / 3;
    size_t numTriangles = objectTriangles.size();

    auto *triangles = new Int3[numTriangles];
    std::copy(objectTriangles.begin(), objectTriangles.end(), triangles);

    mesh->numVerticies = numVerticies;
    mesh->numTriangles = numTriangles;

    auto *vPositions = new Vector<float>[numVerticies];

    for (size_t index = 0; index < verticiesPositions.size(); index += 3) {
        Vector verticiePosition = Vector(verticiesPositions[index], verticiesPositions[index + 1], verticiesPositions[index + 2]);
        vPositions[index / 3] = verticiePosition;
    }

    mesh->verticies = vPositions;
    mesh->triangles = triangles;

    obj->mesh = mesh;
    return obj;
}

SDL_AppResult App::OnRender() {
    SLog2("Starting the frame render %llums...", SDL_GetTicks());

    SDL_GPUCommandBuffer *commandBuffer = SDL_AcquireGPUCommandBuffer(m_gpuDevice.get());
    if (commandBuffer == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to acquire command buffer: %s", SDL_GetError());
        return FAILURE;
    }

    sceneCamera->UpdateCameraFrustrumCorners();

    Matrix4D viewMatrix = sceneCamera->GetViewMatrix();
    Matrix4D projectionMatrix = sceneCamera->GetProjectionMatrix();

    ChunkUniforms uniforms{};
    (projectionMatrix * viewMatrix).toOutFloat16Array(uniforms.viewProjection);

    std::optional<FrameProfiler::StageScope> stageScope;
    stageScope.emplace(frameProfiler, FrameProfiler::Stage::Build);

    SLog2("Uploading chunk meshes %llums...", SDL_GetTicks());
    std::vector<ChunkMeshStore::MeshUpdate> meshUpdates;
    Uint64 bytesToUpload = 0;
    for (auto &chunk: ObjectsManager::worldChunks) {
        if (!chunk.meshDirty) continue;
        std::vector<Vertex3D> vertices = buildChunkMesh(chunk);
        bytesToUpload += vertices.size() * sizeof(Vertex3D);
        meshUpdates.push_back({toInt3(chunk.atPosition), std::move(vertices)});
        chunk.meshDirty = false;
    }
    frameProfiler.AddCount(FrameProfiler::Counter::ChunksRemeshed, meshUpdates.size());

    stageScope.emplace(frameProfiler, FrameProfiler::Stage::Upload);
    if (!meshUpdates.empty()) {
        if (!chunkMeshStore->Upload(commandBuffer, meshUpdates)) {
            SDL_SubmitGPUCommandBuffer(commandBuffer);
            return FAILURE;
        }
        frameProfiler.AddCount(FrameProfiler::Counter::BytesUploaded, bytesToUpload);
    }

    SLog2("Uploading all generic particle systems %llums...", SDL_GetTicks());
    if (!particleSystems.empty()) {
        SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commandBuffer);
        for (auto &ParticleSystem: particleSystems) {
            if (ParticleSystem == nullptr) {
                continue;
            }
            if (ParticleSystem->nParticles == 0) continue;

            ParticleSystem->Upload();

            const SDL_GPUTransferBufferLocation source = {ParticleSystem->transferBuffer, static_cast<Uint32>(0)};
            const SDL_GPUBufferRegion destination = {ParticleSystem->buffer, 0, std::bit_ceil(static_cast<Uint32>(sizeof(Vertex3D) * ParticleSystem->numVerticies()))};
            SDL_UploadToGPUBuffer(copyPass, &source, &destination, true);
        }
        SDL_EndGPUCopyPass(copyPass);
    }

    SLog2("Uploading sky stars particle systems %llums...", SDL_GetTicks());
    if (this->skyStarsParticleSystem && skyStarsParticleSystem->nParticles > 0) {
        SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commandBuffer);

        skyStarsParticleSystem->Upload();

        const SDL_GPUTransferBufferLocation source = {skyStarsParticleSystem->transferBuffer, static_cast<Uint32>(0)};
        const SDL_GPUBufferRegion destination = {skyStarsParticleSystem->buffer, 0, static_cast<Uint32>(std::bit_ceil(sizeof(Vertex3D) * skyStarsParticleSystem->numVerticies()))};

        SDL_UploadToGPUBuffer(copyPass, &source, &destination, false);

        SDL_EndGPUCopyPass(copyPass);
    }

    SLog2("Uploading enviroment manager dome %llums...", SDL_GetTicks());
    if (this->environmentManager) {
        SDL_GPUCopyPass *copyPass = SDL_BeginGPUCopyPass(commandBuffer);

        this->environmentManager->Upload();
        const SDL_GPUTransferBufferLocation source = {this->environmentManager->transferBuffer, static_cast<Uint32>(0)};
        const SDL_GPUBufferRegion destination = {this->environmentManager->buffer, 0, std::bit_ceil(static_cast<Uint32>(sizeof(Vertex3D) * this->environmentManager->skyMeshVerticiesCount()))};
        SDL_UploadToGPUBuffer(copyPass, &source, &destination, true);

        SDL_EndGPUCopyPass(copyPass);
    }

    stageScope.emplace(frameProfiler, FrameProfiler::Stage::Acquire);

    //Acquire the swapchain texture for rendering
    SDL_GPUTexture *swapchainTexture;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(commandBuffer, m_Window.get(), &swapchainTexture, nullptr, nullptr)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Could not acquire swapchain texture: %s", SDL_GetError());
        SDL_SubmitGPUCommandBuffer(commandBuffer);
        return FAILURE;
    }

    if (swapchainTexture == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Swapchain texture is null");
        SDL_SubmitGPUCommandBuffer(commandBuffer);
        return FAILURE;
    }

    stageScope.emplace(frameProfiler, FrameProfiler::Stage::Record);

    //Set up the colour target info for the render pass
    SDL_GPUColorTargetInfo colorTargetInfo = {};
    colorTargetInfo.texture = swapchainTexture;
    colorTargetInfo.clear_color = SDL_FColor{}; //later sky d be replaced with env. manager dome mesh

    colorTargetInfo.load_op = SDL_GPU_LOADOP_CLEAR;
    colorTargetInfo.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPUDepthStencilTargetInfo depthTarget = {};
    depthTarget.texture = this->depthTexture;
    depthTarget.clear_depth = 1.0f; //far plane value
    depthTarget.load_op = SDL_GPU_LOADOP_CLEAR;
    depthTarget.store_op = SDL_GPU_STOREOP_STORE;
    depthTarget.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depthTarget.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

    SLog2("Creating render pass %llums...", SDL_GetTicks());

    //Begin render pass
    SDL_GPURenderPass *renderPass = SDL_BeginGPURenderPass(commandBuffer, &colorTargetInfo, 1, &depthTarget);
    if (renderPass == nullptr) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to begin render pass");
        SDL_SubmitGPUCommandBuffer(commandBuffer);
        return FAILURE;
    }

    SDL_GPUTextureSamplerBinding bindings[2] =
    {
        {colourTexture, colourSampler},
        {normalTexture, normalSampler},
    };

    SDL_BindGPUFragmentSamplers(renderPass, 0, bindings, 2);

    VectorF uboData = environmentManager ? environmentManager->getSunPosition().Normalized() : VectorF{0, 1, 0};

    //std140: vec3 must be 16-bit aligned

    Uint16 verticesDrawn{}, chunksDrawn{}, particleVerticesDrawn{};
    SDL_PushGPUFragmentUniformData(
        commandBuffer,
        0, //slot_index, must match fragment shader ubo binding = 0
        &uboData,
        sizeof(uboData)
    );

    SLog2("Pushing enviroment sky mesh dome %llums...", SDL_GetTicks());
    if (environmentManager && EnvironmentManager::skyMeshVerticiesCount() > 0) {
        SDL_BindGPUGraphicsPipeline(renderPass, blandGraphicsPipeline);

        const SDL_GPUBufferBinding vertexBinding = {environmentManager->buffer, 0};
        SDL_BindGPUVertexBuffers(renderPass, 0, &vertexBinding, 1);
        SDL_DrawGPUPrimitives(renderPass, EnvironmentManager::skyMeshVerticiesCount(), 1, 0, 0);
        SDL_PushGPUVertexUniformData(commandBuffer, 0, &uniforms, sizeof(uniforms));

        particleVerticesDrawn += EnvironmentManager::skyMeshVerticiesCount();
    }

    SDL_BindGPUGraphicsPipeline(renderPass, graphicsPipeline);
    SLog2("Pushing stored chunk meshes %llums...", SDL_GetTicks());
    for (const auto &[chunkLookup, mesh]: chunkMeshStore->Meshes()) {
        if (mesh.vertexCount == 0 || !IsChunkInFrustum(*sceneCamera, chunkLookup)) continue;

        uniforms.chunkOffset[0] = static_cast<float>(chunkLookup.a);
        uniforms.chunkOffset[1] = static_cast<float>(chunkLookup.b);
        uniforms.chunkOffset[2] = static_cast<float>(chunkLookup.c);
        SDL_PushGPUVertexUniformData(commandBuffer, 0, &uniforms, sizeof(uniforms));

        const SDL_GPUBufferBinding vertexBinding = {mesh.buffer, 0};
        SDL_BindGPUVertexBuffers(renderPass, 0, &vertexBinding, 1);
        SDL_DrawGPUPrimitives(renderPass, mesh.vertexCount, 1, 0, 0);

        verticesDrawn += mesh.vertexCount;
        chunksDrawn += 1;
    }

    uniforms.chunkOffset[0] = 0;
    uniforms.chunkOffset[1] = 0;
    uniforms.chunkOffset[2] = 0;

    SDL_PushGPUVertexUniformData(commandBuffer, 0, &uniforms, sizeof(uniforms));

    SLog2("Pushing all generic particle systems %llums...", SDL_GetTicks());
    for (const auto &ParticleSystem: particleSystems) {
        if (ParticleSystem->nParticles == 0) continue;

        const SDL_GPUBufferBinding vertexBinding = {ParticleSystem->buffer, 0};
        SDL_BindGPUVertexBuffers(renderPass, 0, &vertexBinding, 1);
        SDL_DrawGPUPrimitives(renderPass, ParticleSystem->numVerticies(), 1, 0, 0);

        particleVerticesDrawn += ParticleSystem->numVerticies();
    }

    SLog2("Pushing sky stars particle system %llums...", SDL_GetTicks());
    if (this->skyStarsParticleSystem && this->skyStarsParticleSystem->nParticles > 0) {
        SDL_BindGPUGraphicsPipeline(renderPass, blandGraphicsPipeline); //bind star graphics pipeline

        const SDL_GPUBufferBinding vertexBinding = {this->skyStarsParticleSystem->buffer, 0};
        SDL_BindGPUVertexBuffers(renderPass, 0, &vertexBinding, 1);
        SDL_DrawGPUPrimitives(renderPass, skyStarsParticleSystem->numVerticies(), 1, 0, 0);

        SDL_BindGPUGraphicsPipeline(renderPass, graphicsPipeline); //unbind star graphics pipeline

        particleVerticesDrawn += skyStarsParticleSystem->numVerticies();
    }

    frameProfiler.AddCount(FrameProfiler::Counter::VerticesDrawn, verticesDrawn);
    frameProfiler.AddCount(FrameProfiler::Counter::ChunksDrawn, chunksDrawn);
    frameProfiler.AddCount(FrameProfiler::Counter::ParticleVerticiesDrawn, particleVerticesDrawn);

    SDL_EndGPURenderPass(renderPass);

    stageScope.emplace(frameProfiler, FrameProfiler::Stage::Submit);
    if (!SDL_SubmitGPUCommandBuffer(commandBuffer)) {
        SDL_LogError(APP_LOG_CATEGORY_GENERIC, "Failed to submit command buffer: %s", SDL_GetError());
        return FAILURE;
    }

    return CONTINUE;
}

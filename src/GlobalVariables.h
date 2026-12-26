#pragma once

#include "core/Ray.h"
#include <SDL3/SDL.h>
#include <mutex>
#include <thread>
#include <vector>

/**
 *@file GlobalVariables.h
 *@brief File holding global variables, functions and macros
 */

#define CONTINUE SDL_APP_CONTINUE
#define SUCCESS SDL_APP_SUCCESS
#define FAILURE SDL_APP_FAILURE

#define F2STRING(Value) #Value

inline constexpr int debugLevel = 0; //switch to 0/-1 for Release, adds around 7 FPS for small scene

#define SLog1(...) do { if (debugLevel >= 1) SDL_Log(__VA_ARGS__); } while (0) //__VA_ARGS__ forwards every argument
#define SLog2(...) do { if (debugLevel >= 2) SDL_Log(__VA_ARGS__); } while (0) //__VA_ARGS__ forwards every argument

template<typename N> requires std::is_arithmetic_v<N>
[[nodiscard]] static constexpr int toInt(N f) { return static_cast<int>(std::lround(f)); }

template<typename N> requires std::is_arithmetic_v<N>
Int3 toInt3(Vector<N> vector) {
    if constexpr (std::same_as<N, int>) {
        return Int3{vector.x, vector.y, vector.z};
    }

    return Int3(toInt(vector.x), toInt(vector.y), toInt(vector.z));
}

template<typename N> requires std::is_arithmetic_v<N>
Vector<N> toVector(Int3 int3) {
    if constexpr (std::same_as<N, int>) {
        return Vector{int3.a, int3.b, int3.c};
    }

    return Vector<N>(static_cast<N>(int3.a),
                     static_cast<N>(int3.b),
                     static_cast<N>(int3.c));
}

///Returns a downwards vector / opposite to world up
template<typename N = float> requires std::is_arithmetic_v<N>
inline constexpr Vector<N> GetGravityVector() {
    return Vector<N>(0, -1, 0) * 9.81f;
}

/**
 * Returns a sign of the integer
 * @tparam N Must be compatible with concept std::integral
 * @param value Value to check sign of
 * @return 1 if value > 0, -1 if value < 0, and 0 if value == 0
 */
template<std::integral N>
[[nodiscard]] int signOf(N value) noexcept {
    return (value > 0) - (value < 0); //b - b
}

/**
 * Returns a sign of the floating number
 * @tparam N Must be compatible with concept std::floating_point
 * @param value Value to check sign of
 * @return 1 if value > 0, -1 if value < 0, and 0 if value == 0
 */
template<std::floating_point N>
[[nodiscard]] int signOf(N value) noexcept {
    if (std::isnan(value)) {
        return 0;
    }
    return (value > 0) - (value < 0);
}

[[nodiscard]] inline float generationDensityFalloff(float y) {
    constexpr float value = 1.f;
    return value * std::pow(y, 2);
}

template<typename N, typename N2> requires std::is_arithmetic_v<N> and std::is_arithmetic_v<N2>
[[nodiscard]] static constexpr Vector<N2> ConvertFromTo(Vector<N> vector) {
    if constexpr (std::same_as<N, N2>) {
        return vector;
    }

    return Vector<N2>(static_cast<N2>(vector.x), static_cast<N2>(vector.y), static_cast<N2>(vector.z));
}

/**
 *@enum AppLogCategory
 *@brief Describes custom error log categories
*/
enum AppLogCategory {
    APP_LOG_CATEGORY_GENERIC = SDL_LOG_CATEGORY_APPLICATION,
    APP_LOG_CATEGORY_VIDEO = SDL_LOG_CATEGORY_VIDEO
};

/**
 * @enum ObjTextFileStage
 * @brief Describes stages of an .obj file
 */
enum ObjTextFileStage {
    PreObject = 0,
    ObjectInit = 1,
    ObjectVerticies = 2,
    ObjectVerticieNormals = 3,
    ObjectVerticiesTangents = 4,
    ObjectMaterial = 5,
    ObjectFaces = 6
};

inline float kMoveSpeed = 1.75f;
inline constexpr float kWalkSpeed = 1.75f;
inline constexpr float kRunSpeed = 4.f;

inline extern constexpr RaycastHit RaycastHit_NULL = {};
inline const VectorF worldUp = Vector<float>(0.f, 1.f, 0.f);

inline constexpr int numPlayerSlots = 2;

inline constexpr size_t particleSystemMaxParticles = 20;
inline constexpr size_t skyStarsMaxParticles = 100; //300; //3x less heavy than normal particles

inline constexpr float noiseFrequency = 0.03f;
inline constexpr float noiseAmplitude = 2.f;
inline constexpr double generationPowerBase = 1.64;
inline constexpr float worldGenerationDensity = 1.5f;
inline constexpr int maxTrenchExits = 10; //10 exits. 0 is reserved for error/no value, so first one stars at 1

inline constexpr float defaultScreenWidth = 1920;
inline constexpr float defaultScreenHeight = 1080;
inline constexpr float defaultAspectRatio = defaultScreenWidth / defaultScreenHeight;

inline constexpr float kMouseLookSensitivity = 0.2f;
inline constexpr float kJumpForceMagnitude = 0.3f;
inline constexpr float kBlockHalfExtent = 0.5f;
inline constexpr float kCameraHeightAboveGround = 1.5f;
inline constexpr float kGravityMultiplier = 1;

inline constexpr float DEG_2_RAD = M_PI / 180.0f;

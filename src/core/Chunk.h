#ifndef SDL1_CHUNK_H
#define SDL1_CHUNK_H
#include <array>
#include <optional>

#include "GlobalVariables.h"
#include "Object.h"
#include "Vector.h"

/**
 *@class Chunk
 *@brief Class representing 1 chunk, storing its blocks
**/
template<int N>
class Chunk {
public:
    ///Chunk global offset
    Vector atPosition = Vector(0, 0, 0);
    ///Map of all objects with local offset to chunk root
    std::array<std::optional<Object>, N * N * N> blocks; //ai says it can be faster (10x-100x)
    ///True when blocks changed since the mesh was last built
    bool meshDirty = true;

    Chunk() = default;

    Chunk(Vector position)
        : atPosition(position) {
    };

    [[nodiscard]] bool isPosInBounds(int x, int y, int z) const {
        return x >= 0 && x < N && y >= 0 && y < N && z >= 0 && z < N;
    }


    [[nodiscard]] int blockIndex(int x, int y, int z) const {
        return (y * N + z) * N + x;
    }

    void tryInsert(const Vector &p, Object object) {
        const int x = toInt(p.x), y = toInt(p.y), z = toInt(p.z);
        if (!isPosInBounds(x, y, z)) return;

        if (blocks[blockIndex(x, y, z)].has_value()) {
            blocks[blockIndex(x, y, z)].reset();
            SDL_LogWarn(APP_LOG_CATEGORY_GENERIC, "Override; Trying to insert at %f,%f,%f, but there is already a block there.", x, y, z);
        }

        blocks[blockIndex(x, y, z)] = object;
        meshDirty = true;
    }

    ///Removes the block at relative position in the chunk, returns whether a block was removed
    bool tryRemove(const Vector &p) {
        const int x = toInt(p.x), y = toInt(p.y), z = toInt(p.z);
        if (!isPosInBounds(x, y, z)) return false;
        auto &block = blocks[blockIndex(x, y, z)];
        if (!block.has_value()) return false;
        block.reset();
        meshDirty = true;
        return true;
    }

    ///Returns optional Object at relative position in the chunk
    [[nodiscard]] const std::optional<Object> *tryGet(const Vector &p) const {
        const int x = toInt(p.x);
        const int y = toInt(p.y);
        const int z = toInt(p.z);
        if (!isPosInBounds(x, y, z)) return nullptr;
        return &blocks[blockIndex(x, y, z)];
    }

    ///Returns optional Object at relative position in the chunk, without checking, theoritcally faster
    [[nodiscard]] const std::optional<Object> *Get(const Vector &p) const {
        const int x = toInt(p.x);
        const int y = toInt(p.y);
        const int z = toInt(p.z);
        return &blocks[blockIndex(x, y, z)];
    }

    ///Returns optional Object at relative position in the chunk
    [[nodiscard]] const std::optional<Object> *tryGet(const Int3 &p) const {
        if (!isPosInBounds(p.a, p.b, p.c)) return nullptr;
        return &blocks[blockIndex(p.a, p.b, p.c)];
    }

    ///Returns optional Object from world position.
    [[nodiscard]] const std::optional<Object> *tryGetWorld(const Vector &p) const {
        const int x = toInt(p.x) - toInt(atPosition.x);
        const int y = toInt(p.y) - toInt(atPosition.y);
        const int z = toInt(p.z) - toInt(atPosition.z);
        if (!isPosInBounds(x, y, z)) return nullptr;
        return &blocks[blockIndex(x, y, z)];
    }

    ///Returns optional Object from world position.
    [[nodiscard]] const std::optional<Object> *tryGetWorld(const Int3 &p) const {
        const int x = p.a - toInt(atPosition.x);
        const int y = p.b - toInt(atPosition.y);
        const int z = p.c - toInt(atPosition.z);
        if (!isPosInBounds(x, y, z)) return nullptr;
        return &blocks[blockIndex(x, y, z)];
    }

    [[nodiscard]] bool PositionInBounds(Vector vector) const {
        return vector.x >= atPosition.x && vector.x < atPosition.x + N && vector.y >= atPosition.y && vector.y < atPosition.y + N && vector.z >= atPosition.z && vector.z < atPosition.z + N;
    };
};

#endif //SDL1_CHUNK_H

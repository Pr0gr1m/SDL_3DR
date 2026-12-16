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
    Vector<int> atPosition{0, 0, 0};

    ///Map of all objects with local offset to chunk root
    std::vector<Object> objects;

    ///True when blocks changed since the mesh was last built
    bool meshDirty = true;

    Chunk() = default;

    Chunk(Vector<int> position)
        : atPosition(position) {
    };

    ///Checks whether object's origin is in bounds of the chunk
    template<typename N2= float> requires std::is_arithmetic_v<N2>
    [[nodiscard]] bool isPosInBounds(N2 x, N2 y, N2 z) const {
        return x >= 0 && x < N && y >= 0 && y < N && z >= 0 && z < N;
    }

    ///Returns object at relative position in the chunk.. BTW since Vector has now template == op. works only with that argument = float
    [[nodiscard]] const Object *returnObjectBasedOnPosition(const Vector<float> &p) const {
        for (const auto &block: objects) {
            if (block.Position == p) {
                return &block;
            }
        }

        return nullptr;
    }

    ///Inserts object at relative position in the chunk.
    template<typename N2 = float> requires std::is_arithmetic_v<N2>
    void tryInsert(const Vector<N2> &p, Object object) {
        const int x = toInt(p.x), y = toInt(p.y), z = toInt(p.z);
        if (!isPosInBounds(x, y, z)) return;

        objects.emplace_back(object);
        meshDirty = true;
    }

    ///Removes the objects at relative position in the chunk. Does NOT delete the object
    template<typename N2 = float> requires std::is_arithmetic_v<N2>
    Object *tryRemove(const Vector<N2> &p) {
        Vector<float> convertedP = ConvertFromTo<decltype(p.x), float>(p);
        const Object *object = returnObjectBasedOnPosition(convertedP);
        if (object == nullptr) return nullptr;

        meshDirty = true;
        objects.erase(std::remove(objects.begin(), objects.end(), *object), objects.end());
        return const_cast<Object *>(object);
    }

    ///It is more recommended to use <c>returnObjectBasedOnPosition</c> if you know the position is in bounds. Returns Object at relative position in the chunk.
    template<typename N2> requires std::is_arithmetic_v<N2>
    [[nodiscard]] const Object *tryGet(const Vector<N2> &p) const {
        const int x = toInt(p.x);
        const int y = toInt(p.y);
        const int z = toInt(p.z);
        if (!isPosInBounds(x, y, z)) return nullptr;

        return returnObjectBasedOnPosition(ConvertFromTo<N2, float>(p));
    }

    ///Checks whether vector is in global bounds of the chunk
    template<typename N2> requires std::is_arithmetic_v<N2>
    [[nodiscard]] bool PositionInBounds(Vector<N2> vector) const {
        return vector.x >= atPosition.x && vector.x < atPosition.x + N && vector.y >= atPosition.y && vector.y < atPosition.y + N && vector.z >= atPosition.z && vector.z < atPosition.z + N;
    };
};

#endif //SDL1_CHUNK_H

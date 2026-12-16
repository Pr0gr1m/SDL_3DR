#ifndef SDL1_VECTOR_H
#define SDL1_VECTOR_H

#include <cmath>

//about int3 it is lowkey useless
class Int3;

/**
 *@class Vector
 *@brief Trivial vector class containing 3 floats
 */
template<typename N = float> requires std::is_arithmetic_v<N>
class Vector {
public:
    Vector() = default;

    N x = 0, y = 0, z = 0;

    Vector(float x) : x(x), y(0), z(0) {
    }

    Vector(float x, float y) : x(x), y(y), z(0) {
    }

    Vector(N x, N y, N z) : x(x), y(y), z(z) {
    }


    ///Returns floored version of the vector
    [[nodiscard]] Vector floored() const;

    ///Returns magnitude of the vector
    [[nodiscard]] float Magnitude() const;

    ///Returns new vector with the same fields divided by magnitude
    [[nodiscard]] Vector Normalized() const;

    ///Negates every field
    [[nodiscard]] Vector Negated() const;

    ///Returns a cross vector from this and the parameter vector
    [[nodiscard]] Vector Cross(const Vector &) const;

    ///Returns a dot product from this and the parameter vector
    [[nodiscard]] float Dot(const Vector &) const;

    // ///Simply converts the values, also checks if the N2 type is the same.
    // template<typename N2> requires (std::is_arithmetic_v<N2>)
    // [[nodiscard]] Vector<N2> Converted() const {
    //     if constexpr (std::same_as<N, N2>) {
    //         return this;
    //     }
    //
    //     return {static_cast<N2>(x), static_cast<N2>(y), static_cast<N2>(z)};
    // }

    bool operator==(const Vector &vector) const {
        return x == vector.x && y == vector.y && z == vector.z;
    }

    Vector &operator+=(const Vector &vector) {
        x += vector.x;
        y += vector.y;
        z += vector.z;
        return *this;
    }

    Vector operator*(float a) const {
        return Vector(x * a, y * a, z * a);
    }

    Vector operator*(int a) const {
        return Vector(x * a, y * a, z * a);
    }

    template<typename N2> requires (std::is_integral_v<N2>)
    Vector operator*(N2 a) const {
        return Vector(x * a, y * a, z * a);
    }

    template<typename N2> requires (std::is_arithmetic_v<N2>)
    Vector operator*(N2 a) {
        return Vector(x * a, y * a, z * a);
    }

    Vector operator*(Vector a) const {
        return Vector(x * a.x, y * a.y, z * a.z);
    }

    template<typename N2> requires (std::is_arithmetic_v<N2>)
    Vector operator/(N2 a) const {
        if (a == 0) {
            return Vector(0, 0, 0);
        }
        return Vector(x / a, y / a, z / a);
    }

    Vector operator+(const Vector &other) const {
        return Vector(x + other.x, y + other.y, z + other.z);
    }

    bool operator<(const Vector &other) const {
        if (x != other.x) return x < other.x;
        if (y != other.y) return y < other.y;
        return z < other.z;
    }

    Vector operator-(const Vector &vector) const {
        return Vector(x - vector.x, y - vector.y, z - vector.z);
    }

    Vector &operator*=(const Vector &vector) {
        this->x *= vector.x;
        this->y *= vector.y;
        this->z *= vector.z;
        return *this;
    }

    Vector &zeroY() {
        this->y = 0;
        return *this;
    }
};

///Maybe it is better to use smth like, but idk
typedef Vector<float> VectorF;

template<typename N> requires std::is_arithmetic_v<N>
Vector<N> Vector<N>::floored() const {
    return Vector(std::floor(x), std::floor(y), std::floor(z));
}

template<typename N> requires std::is_arithmetic_v<N>
float Vector<N>::Magnitude() const {
    return std::sqrt(x * x + y * y + z * z);
}

template<typename N> requires std::is_arithmetic_v<N>
inline Vector<N> Vector<N>::Normalized() const {
    const float magnitude = Magnitude();
    if (magnitude == 0.f) {
        return Vector(0, 0, 0);
    }

    return Vector(x, y, z) / magnitude;
}

template<typename N> requires std::is_arithmetic_v<N>
inline Vector<N> Vector<N>::Negated() const {
    return Vector(-x, -y, -z);
}

template<typename N> requires std::is_arithmetic_v<N>
inline Vector<N> Vector<N>::Cross(const Vector &other) const {
    return Vector(
        y * other.z - z * other.y,
        z * other.x - x * other.z,
        x * other.y - y * other.x
    );
}

template<typename N> requires std::is_arithmetic_v<N>
inline float Vector<N>::Dot(const Vector &other) const {
    return x * other.x + y * other.y + z * other.z;
}

#endif //SDL1_VECTOR_H

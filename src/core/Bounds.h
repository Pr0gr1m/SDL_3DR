#ifndef SDL1_BOUNDS_H
#define SDL1_BOUNDS_H
#include "Vector.h"

//Box bounds
template<typename N = float> requires std::is_arithmetic_v<N>
struct Bounds {
    Vector<float> topLeftForwardCorner; //+X +Y +Z
};
#endif //SDL1_BOUNDS_H

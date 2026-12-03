#pragma once

#include <vector>
#include "ShapeVertex.h"

class Cube {
public:
    static std::vector<ShapeVertex> generateShape(int param1, int param2);
};
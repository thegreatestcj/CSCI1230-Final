#pragma once

#include "utils/scenedata.h"
#include "Cube.h"
#include "Cone.h"
#include "Cylinder.h"
#include "Sphere.h"

inline std::vector<ShapeVertex> generatePrimitiveMesh(PrimitiveType type, int param1, int param2) {
    switch (type) {
    case PrimitiveType::PRIMITIVE_CUBE: return Cube::generateShape(param1, param2);
    case PrimitiveType::PRIMITIVE_CONE: return Cone::generateShape(param1, param2);
    case PrimitiveType::PRIMITIVE_CYLINDER: return Cylinder::generateShape(param1, param2);
    case PrimitiveType::PRIMITIVE_SPHERE: return Sphere::generateShape(param1, param2);
    default: return {};
    }
}
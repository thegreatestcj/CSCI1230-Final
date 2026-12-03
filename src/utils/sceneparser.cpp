#include "sceneparser.h"
#include "scenefilereader.h"

#include <glm/gtc/matrix_transform.hpp>
#include <iostream>

// Reused Lab 3 scene graph traversal
//only adapted the namespace,
void traverseSceneGraph(SceneNode* node, glm::mat4 ctm, RenderData& renderData) {
    if (!node) return;

    // Apply node transformations in order
    for (SceneTransformation* transform : node->transformations) {
        glm::mat4 next(1.f);

        switch (transform->type) {
        case TransformationType::TRANSFORMATION_TRANSLATE:
            next = glm::translate(glm::mat4(1.f), transform->translate);
            break;

        case TransformationType::TRANSFORMATION_SCALE:
            next = glm::scale(glm::mat4(1.f), transform->scale);
            break;

        case TransformationType::TRANSFORMATION_ROTATE:
            next = glm::rotate(glm::mat4(1.f), transform->angle, transform->rotate);
            break;

        case TransformationType::TRANSFORMATION_MATRIX:
            next = transform->matrix;
            break;
        }

        ctm = ctm * next;
    }

    // Add primitives with accumulated CTM
    for (ScenePrimitive* primitive : node->primitives) {
        RenderShapeData shapeData;
        shapeData.primitive = *primitive;
        shapeData.ctm = ctm;
        renderData.shapes.push_back(shapeData);
    }

    // Transform lights to world space
    for (SceneLight* light : node->lights) {
        SceneLightData lightData{};

        lightData.id = light->id;
        lightData.type = light->type;
        lightData.color = light->color;
        lightData.function = light->function;
        lightData.penumbra = light->penumbra;
        lightData.angle = light->angle;
        lightData.width = light->width;
        lightData.height = light->height;

        // Position uses w=1; direction uses w=0
        lightData.pos = ctm * glm::vec4(0.f, 0.f, 0.f, 1.f);
        lightData.dir = ctm * glm::vec4(glm::vec3(light->dir), 0.f);

        renderData.lights.push_back(lightData);
    }

    // Recurse into child nodes
    for (SceneNode* child : node->children) {
        traverseSceneGraph(child, ctm, renderData);
    }
}

bool SceneParser::parse(std::string filepath, RenderData& renderData) {
    ScenefileReader fileReader(filepath);

    if (!fileReader.readJSON()) {
        return false;
    }

    // Read global data and camera
    renderData.globalData = fileReader.getGlobalData();
    renderData.cameraData = fileReader.getCameraData();

    // Clear previous scene data
    renderData.lights.clear();
    renderData.shapes.clear();

    // Traverse scene graph
    traverseSceneGraph(fileReader.getRootNode(), glm::mat4(1.f), renderData);

    return true;
}
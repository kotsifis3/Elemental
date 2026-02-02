// Volcano.h
#pragma once

#include <GL/glew.h>  
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include "common/texture.h"







class Volcano {
public:
    Volcano();
    ~Volcano();

    void init(int rows, int cols, float heightScale);
    void draw(GLuint modelMatrixLocation);
    void cleanup();

    void setModelMatrix(const glm::mat4& m) { modelMatrix_ = m; }
    void setTileOffset(int tileX, int tileZ);
    void Volcano::initCraterLava(float lavaLevel);
    void updateLava(float dt);
    void Volcano::initLavaMesh();
    void Volcano::updateLavaMesh();
    void Volcano::drawLava(GLuint modelMatrixLocation);
    
    bool isVolcanoTile() const { return isVolcanoTile_; }
    void enableLava(bool enabled = true) { hasLava_ = enabled; }
    // --- Lava spill interface ---
   
    void setDisplacementMap(const Image& img);
    Volcano* neighborPosX = nullptr;
    // Tile position (in tile units)
    int tileX_ = 0;
    int tileZ_ = 0;
    std::vector<float> incomingLava_;
    std::vector<glm::vec2> lavaFlowDir_;
    std::vector<float> riverMask_;   // 0.0 = not river, 1.0 = river






private:
    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec2 uv;
        glm::vec2 flow;
        float lava;

    };

    int rows_;
    int cols_;
    float heightScale_;

    float volcanoRadius_;
    float volcanoHeight_;
    float craterRadius_;

    float riverStartRadius_;
    float riverHalfWidth_;
    float riverDepth_;

    

    bool isVolcanoTile_ = false;
    bool hasLava_ = false;




    std::vector<float> heights_;
    std::vector<Vertex> vertices_;
    std::vector<unsigned int> indices_;

    GLuint vao_;
    GLuint vbo_;
    GLuint ebo_;

    // -------- Lava rendering mesh --------
    GLuint lavaVAO_ = 0;
    GLuint lavaVBO_ = 0;
    GLuint lavaEBO_ = 0;

    std::vector<Vertex> lavaVertices_;
    std::vector<unsigned int> lavaIndices_;


    glm::mat4 modelMatrix_;

    void generateHeights();
    void buildMesh();
    void computeNormals();

    float getHeight(int r, int c) const;
    void setHeight(int r, int c, float h);

    // Lava shallow-water state
    std::vector<float> lavaH_; // lava height
    float lavaSourceRate_ = 0.8f;
    float lavaFlowRate_ = 0.9f;
    float lavaMaxHeight_ = 1.2f;


    inline float& lavaH(int r, int c) {
        return lavaH_[r * cols_ + c];
    }

    float lavaSpill_ = 0.0f;

    Image rockDisplacement_;
    bool hasDisplacement_ = false;
    float displacementStrength_ = 0.0f; // meters
    glm::vec2 computeSlope(int r, int c);


};

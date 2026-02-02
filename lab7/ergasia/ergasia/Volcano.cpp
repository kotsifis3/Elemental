// Volcano.cpp
#include "Volcano.h"
#include <cmath>
#include <algorithm>
#include <iostream>
#include "common/texture.h"
static constexpr float PI = 3.14159265358979323846f;


// Each terrain tile is TILE_SIZE x TILE_SIZE in world units.
// Tile (0,0) is centered at the origin. Tile (1,0) is immediately
// to the right, etc.
static const float TILE_SIZE = 80.0f;
// River world parameters
static const float RIVER_START_X = 5.0f;     // near volcano base
static const float RIVER_MAX_WIDTH = 12.0f;  // wide river
static const float RIVER_MAX_DEPTH = 0.5f; // deep cut
static const float RIVER_NOISE = 0.3f;
// ---------------- Lava simulation parameters ----------------
static const float LAVA_GRAVITY = 9.0f;   // downhill acceleration
static const float LAVA_VISCOSITY = 2.5f;   // higher = thicker lava
static const float LAVA_MAX_SPEED = 5.0f;   // clamp for stability

void Volcano::setDisplacementMap(const Image& img)
{
    rockDisplacement_ = img;
    hasDisplacement_ = true;
}


// ----------------- small helpers -----------------
inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : (v > hi) ? hi : v;
}

inline int clampi(int v, int lo, int hi)
{
    return (v < lo) ? lo : (v > hi) ? hi : v;
}


void Volcano::setTileOffset(int tileX, int tileZ) {
    tileX_ = tileX;
    tileZ_ = tileZ;
    isVolcanoTile_ = (tileX_ == 0 && tileZ_ == 0);
}


// Cheap hash-based noise (deterministic)
static float hashf(int x, int y) {
    int h = x * 374761393 + y * 668265263;
    h = (h ^ (h >> 13)) * 1274126177;
    return (h & 0x00FFFFFF) / float(0x01000000);
}

static float valueNoise(float x, float y) {
    int xi = (int)floorf(x);
    int yi = (int)floorf(y);
    float xf = x - xi;
    float yf = y - yi;

    float v00 = hashf(xi, yi);
    float v10 = hashf(xi + 1, yi);
    float v01 = hashf(xi, yi + 1);
    float v11 = hashf(xi + 1, yi + 1);

    float u = xf * xf * (3.0f - 2.0f * xf);
    float v = yf * yf * (3.0f - 2.0f * yf);

    float ix0 = lerp(v00, v10, u);
    float ix1 = lerp(v01, v11, u);
    return lerp(ix0, ix1, v);
}

static float fbm(float x, float y) {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;

    for (int i = 0; i < 5; ++i) {
        sum += amp * valueNoise(x * freq, y * freq);
        freq *= 2.0f;
        amp *= 0.5f;
    }
    return sum;
}


// -------------------------------------------------------
// Constructor / destructor
// -------------------------------------------------------

Volcano::Volcano()
    : rows_(0),
    cols_(0),
    heightScale_(1.0f),
    vao_(0),
    vbo_(0),
    ebo_(0),
    modelMatrix_(1.0f),

    // Volcano parameters (interpreted as normalized fraction of tile)
    volcanoRadius_(0.75f),    // fraction of half-tile
    volcanoHeight_(2.5f),     // base volcano height before heightScale_
    craterRadius_(0.10f),     // fraction of half-tile

    // River (if you re-enable it)
    riverStartRadius_(0.36f),
    riverHalfWidth_(0.05f),
    riverDepth_(0.3f),

    tileX_(0),
    tileZ_(0)
{
}

Volcano::~Volcano() {
    cleanup();
}

void Volcano::cleanup() {
    if (ebo_) { glDeleteBuffers(1, &ebo_); ebo_ = 0; }
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
}

// -------------------------------------------------------
// Initialization
// -------------------------------------------------------

void Volcano::init(int rows, int cols, float heightScale) {
    rows_ = std::max(2, rows);
    cols_ = std::max(2, cols);
    heightScale_ = heightScale;   // used later to scale Y

    lavaH_.assign(rows_ * cols_, 0.0f);
    incomingLava_.assign(rows_ * cols_, 0.0f);
    lavaFlowDir_.assign(rows_ * cols_, glm::vec2(0.0f));



    heights_.assign(rows_ * cols_, 0.0f);
    riverMask_.assign(rows_ * cols_, 0.0f);

    vertices_.clear();
    indices_.clear();

    initLavaMesh();

    generateHeights();
    buildMesh();

}

// -------------------------------------------------------
// Height access helpers
// -------------------------------------------------------

inline float Volcano::getHeight(int r, int c) const {
    int rr = r;
    int cc = c;
    if (rr < 0) rr = 0;
    if (rr > rows_ - 1) rr = rows_ - 1;
    if (cc < 0) cc = 0;
    if (cc > cols_ - 1) cc = cols_ - 1;

    return heights_[rr * cols_ + cc];
}

inline void Volcano::setHeight(int r, int c, float h) {
    if (r < 0 || r >= rows_ || c < 0 || c >= cols_) return;
    heights_[r * cols_ + c] = h;
}

// -------------------------------------------------------
// Heightmap generation (hybrid volcano + plane + river)
// -------------------------------------------------------

void Volcano::generateHeights() {
    float halfTile = TILE_SIZE * 0.5f;

    // Convert normalized volcano radius/crater radius into world-space meters
    float volcanoRadiusWorld = volcanoRadius_ * halfTile; // 0.75 * 40 = 30
    float craterRadiusWorld = craterRadius_ * halfTile;
    float riverStartWorld = volcanoRadiusWorld - 12.0f ;
    float riverHalfWidthWorld = riverHalfWidth_ * halfTile;

    for (int r = 0; r < rows_; ++r) {
        for (int c = 0; c < cols_; ++c) {

            float u = c / float(cols_ - 1); // [0,1]
            float v = r / float(rows_ - 1); // [0,1]

            // World-space position of this grid point, accounting for tile index.
            // Tile (0,0) is centered at origin. Tile (1,0) is immediately to the right, etc.
            float localX = (u - 0.5f) * TILE_SIZE;  // [-halfTile, +halfTile]
            float localZ = (v - 0.5f) * TILE_SIZE;  // [-halfTile, +halfTile]

            float worldX = localX + tileX_ * TILE_SIZE;
            float worldZ = localZ + tileZ_ * TILE_SIZE;

            float dist = std::sqrt(worldX * worldX + worldZ * worldZ);

            // --- BASE TERRAIN (large hills + bumps) ---
            // frequencies tuned to give nice bumps in world units
            float terrain =
                0.5f * fbm(worldX * 0.05f, worldZ * 0.05f) +   // large hills
                0.3f * fbm(worldX * 0.15f, worldZ * 0.15f) +   // mid bumps
                0.2f * fbm(worldX * 0.45f, worldZ * 0.45f);    // rocks

            // Slightly sharpen terrain
            terrain = terrain * terrain * 0.8f;

            // --- VOLCANO ---
            float volcano = 0.0f;
            if (dist < volcanoRadiusWorld) {
                float t = 1.0f - dist / volcanoRadiusWorld;
                volcano = std::pow(t, 3.0f) * volcanoHeight_;

                // crater
                if (dist < craterRadiusWorld) {
                    float tc = dist / craterRadiusWorld;
                    volcano *= lerp(0.4f, 1.0f, tc);
                }
            }

            float h = terrain + volcano;

            // --------------------------------------------------
// RIVER: S-shaped, shallow near source, natural growth
// --------------------------------------------------
            float riverStartWorld = volcanoRadiusWorld - 12.0f; // just beyond volcano base

            if (worldX > riverStartWorld) {

                float riverProgress = worldX - riverStartWorld;

                // ---------- S-SHAPED MEANDERS ----------
                float wavelength = 200.0f;   // distance between S bends
                float amplitude = 10.0f;    // lateral swing width

                // Fade-in bends downstream
                float bendStrength = clampf(riverProgress / 80.0f, 0.0f, 1.0f);

                float sCurve =
                    bendStrength * amplitude *
                    sin(riverProgress * (2.0f * PI / wavelength));

                // Slight imperfection (avoids too-mathy curves)
                sCurve += 2.0f * fbm(worldX * 0.02f, 0.0f);

                float dz = fabs(worldZ - sCurve);

                // ---------- WIDTH VARIATION ----------
                float baseWidth = lerp(
                    3.0f,
                    RIVER_MAX_WIDTH,
                    clampf(riverProgress / 140.0f, 0.0f, 1.0f)
                );

                float widthNoise =
                    1.0f + 0.25f * fbm(worldX * 0.1f, worldZ * 0.1f);

                float riverWidth = baseWidth * widthNoise;

                if (dz < riverWidth) {

                    riverMask_[r * cols_ + c] = 1.0f;

                    // ---------- CROSS-SECTION SHAPE ----------
                    float t = dz / riverWidth;
                    float riverShape = 1.0f - t * t; // parabolic bed

                    // ---------- DEPTH (SHALLOW SOURCE , DEEPER) ----------
                    float depth = lerp(
                        0.2f,                // very shallow near volcano
                        RIVER_MAX_DEPTH,
                        clampf(riverProgress / 250.0f, 0.0f, 1.0f)
                    );

                    // ---------- EROSION VARIATION ----------
                    float erosion =
                        1.0f +
                        0.35f * (
                            fbm(worldX * 0.25f, worldZ * 0.25f) +
                            0.5f * fbm(worldX * 0.6f, worldZ * 0.6f)
                            );

                    // Apply erosion
                    h -= riverShape * depth * erosion;
                }
            }
            if (hasDisplacement_) {
                // World-space UVs (continuous across tiles)
                float dispU = (worldX * 0.05f);
                float dispV = (worldZ * 0.05f);

                // wrap
                dispU = dispU - floorf(dispU);
                dispV = dispV - floorf(dispV);

                int x = int(dispU * (rockDisplacement_.width - 1));
                int y = int(dispV * (rockDisplacement_.height - 1));

                int idx = y * rockDisplacement_.width + x;
                float disp = rockDisplacement_.data[idx] / 255.0f;

                // center around zero
                disp = disp * 2.0f - 1.0f;

                h += disp * displacementStrength_;
            }



            setHeight(r, c, h);
        }
    }
}

// -------------------------------------------------------
// Mesh building from heightmap
// -------------------------------------------------------

void Volcano::buildMesh() {
    vertices_.resize(rows_ * cols_);
    indices_.clear();

    // Fill vertices
    for (int r = 0; r < rows_; ++r) {
        for (int c = 0; c < cols_; ++c) {
            int idx = r * cols_ + c;

            float u = c / float(cols_ - 1);
            float v = r / float(rows_ - 1);

            // Same world-space mapping as in generateHeights
            float localX = (u - 0.5f) * TILE_SIZE;
            float localZ = (v - 0.5f) * TILE_SIZE;

            float x = localX + tileX_ * TILE_SIZE;
            float z = localZ + tileZ_ * TILE_SIZE;

            float h = getHeight(r, c) * heightScale_;

            vertices_[idx].pos = glm::vec3(x, h, z);
            vertices_[idx].normal = glm::vec3(0.0f, 1.0f, 0.0f);  // will be updated
            vertices_[idx].uv = glm::vec2(u, v);
        }
    }

    // Build index buffer for triangle grid
    for (int r = 0; r < rows_ - 1; ++r) {
        for (int c = 0; c < cols_ - 1; ++c) {
            int i0 = r * cols_ + c;
            int i1 = i0 + 1;
            int i2 = (r + 1) * cols_ + c;
            int i3 = i2 + 1;

            // Two triangles: (i0, i2, i1) and (i1, i2, i3)
            indices_.push_back(i0);
            indices_.push_back(i2);
            indices_.push_back(i1);

            indices_.push_back(i1);
            indices_.push_back(i2);
            indices_.push_back(i3);
        }
    }

    // Compute normals from geometry
    computeNormals();

    // Upload to GPU
    if (vao_ == 0) glGenVertexArrays(1, &vao_);
    if (vbo_ == 0) glGenBuffers(1, &vbo_);
    if (ebo_ == 0) glGenBuffers(1, &ebo_);

    glBindVertexArray(vao_);

    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER,
        vertices_.size() * sizeof(Vertex),
        vertices_.data(),
        GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
        indices_.size() * sizeof(unsigned int),
        indices_.data(),
        GL_STATIC_DRAW);

    // Attribute layout: 0 = position, 1 = normal, 2 = uv
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, pos));

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, normal));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, uv));

    // flow direction (NOT USED for terrain -> set to zero)
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(
        3,
        2,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, flow)
    );

    // lava amount (NOT USED for terrain -> must be zero)
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(
        4,
        1,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, lava)
    );


    glBindVertexArray(0);

}

// -------------------------------------------------------
// Normal computation (from triangles)
// -------------------------------------------------------

void Volcano::computeNormals() {
    // Reset normals
    for (auto& v : vertices_) {
        v.normal = glm::vec3(0.0f);
    }

    // Accumulate face normals
    for (size_t i = 0; i + 2 < indices_.size(); i += 3) {
        unsigned int ia = indices_[i + 0];
        unsigned int ib = indices_[i + 1];
        unsigned int ic = indices_[i + 2];

        const glm::vec3& a = vertices_[ia].pos;
        const glm::vec3& b = vertices_[ib].pos;
        const glm::vec3& c = vertices_[ic].pos;

        glm::vec3 n = glm::normalize(glm::cross(b - a, c - a));

        vertices_[ia].normal += n;
        vertices_[ib].normal += n;
        vertices_[ic].normal += n;
    }

    // Normalize accumulated normals
    for (auto& v : vertices_) {
        v.normal = glm::normalize(v.normal);
    }
}

// -------------------------------------------------------
// Draw
// -------------------------------------------------------

void Volcano::draw(GLuint modelMatrixLocation) {
    if (vao_ == 0) return;

    glBindVertexArray(vao_);

    // Upload model matrix to your shader's 'M' uniform
    if (modelMatrixLocation != GLuint(-1)) {
        glUniformMatrix4fv((GLint)modelMatrixLocation,
            1,
            GL_FALSE,
            &modelMatrix_[0][0]);
    }

    glDrawElements(GL_TRIANGLES,
        static_cast<GLsizei>(indices_.size()),
        GL_UNSIGNED_INT,
        nullptr);

    glBindVertexArray(0);
}
void Volcano::initCraterLava(float lavaLevel)
{
    float halfTile = TILE_SIZE * 0.5f;
    float craterRadiusWorld = craterRadius_ * halfTile;

    for (int r = 0; r < rows_; ++r) {
        for (int c = 0; c < cols_; ++c) {

            float u = c / float(cols_ - 1);
            float v = r / float(rows_ - 1);

            float localX = (u - 0.5f) * TILE_SIZE;
            float localZ = (v - 0.5f) * TILE_SIZE;

            float worldX = localX + tileX_ * TILE_SIZE;
            float worldZ = localZ + tileZ_ * TILE_SIZE;

            float dist = std::sqrt(worldX * worldX + worldZ * worldZ);

            if (dist < craterRadiusWorld) {
                int i = r * cols_ + c;

                float terrainH = getHeight(r, c) * heightScale_;
                float lavaDepth = lavaLevel - terrainH;

                lavaH_[i] = std::max(0.0f, lavaDepth);
            }
        }
    }
}

glm::vec2 Volcano::computeSlope(int r, int c)
{
    static const float LAVA_SLOPE_WEIGHT = 0.3f;
    auto sample = [&](int rr, int cc) -> float {

        // inside this tile
        if (rr >= 0 && rr < rows_ && cc >= 0 && cc < cols_) {
            return getHeight(rr, cc) * heightScale_ +
                lavaH_[rr * cols_ + cc] * LAVA_SLOPE_WEIGHT;;
        }

        // +X neighbor tile
        if (cc >= cols_ && neighborPosX) {
            int ncc = cc - cols_;
            ncc = clampi(ncc, 0, neighborPosX->cols_ - 1);
            rr = clampi(rr, 0, neighborPosX->rows_ - 1);

            return neighborPosX->getHeight(rr, ncc) *
                neighborPosX->heightScale_ +
                neighborPosX->lavaH_[rr * neighborPosX->cols_ + ncc];
        }

        // fallback (solid wall)
        rr = clampi(rr, 0, rows_ - 1);
        cc = clampi(cc, 0, cols_ - 1);
        return getHeight(rr, cc) * heightScale_ +
            lavaH_[rr * cols_ + cc];
        };

    float hL = sample(r, c - 1);
    float hR = sample(r, c + 1);
    float hD = sample(r - 1, c);
    float hU = sample(r + 1, c);

    return glm::vec2(hL - hR, hD - hU);
}




void Volcano::updateLava(float dt)
{
    if (!hasLava_) return;

    float halfTile = TILE_SIZE * 0.5f;
    float craterRadiusWorld = craterRadius_ * halfTile;
    static const float MAX_LAVA_THICKNESS = 1.8f; // meters


    for (int r = 0; r < rows_; ++r) {
        for (int c = 0; c < cols_; ++c) {

            float u = c / float(cols_ - 1);
            float v = r / float(rows_ - 1);

            float localX = (u - 0.5f) * TILE_SIZE;
            float localZ = (v - 0.5f) * TILE_SIZE;

            float worldX = localX + tileX_ * TILE_SIZE;
            float worldZ = localZ + tileZ_ * TILE_SIZE;

            float dist = std::sqrt(worldX * worldX + worldZ * worldZ);

            if (dist < craterRadiusWorld) {
                float t = 1.0f - dist / craterRadiusWorld; // center hotter
                int i = r * cols_ + c;

                lavaH_[i] += lavaSourceRate_ * t * dt;
                lavaH_[i] = std::min(lavaH_[i], lavaMaxHeight_);
            }
        }
    }


    // ---- 2) DOWNHILL FLOW ----
    std::vector<float> newLava = lavaH_;

    for (int r = 1; r < rows_ - 1; ++r) {
        for (int c = 1; c < cols_; ++c) {



            int i = r * cols_ + c;
            float h = lavaH_[i];
            if (h <= 0.001f) continue;

            // -------------------------------------------------
            // EDGE SPILL INTO +X NEIGHBOR TILE (KEEP THIS)
            // -------------------------------------------------
            

            float thickness = lavaH_[i];
            if (thickness > MAX_LAVA_THICKNESS) {

                float excess = thickness - MAX_LAVA_THICKNESS;

                glm::vec2 slope = computeSlope(r, c);
                float sx = slope.x;
                float sy = slope.y;

                float sum = fabs(sx) + fabs(sy) + 1e-6f;

                float fx = excess * fabs(sx) / sum;
                float fz = excess * fabs(sy) / sum;

                // ---- X direction ----
                if (sx > 0) {
                    if (c == cols_ - 1 && neighborPosX) {
                        int nr = clampi(r, 0, neighborPosX->rows_ - 1);
                        int nc = 0;
                        neighborPosX->incomingLava_[nr * neighborPosX->cols_ + nc] += fx;
                    }
                    else if (c < cols_ - 1) {
                        newLava[r * cols_ + (c + 1)] += fx;
                    }
                }
                else if (sx < 0) {
                    newLava[r * cols_ + (c - 1)] += fx;
                }

                // ---- Z direction ----
                if (sy > 0) {
                    newLava[(r + 1) * cols_ + c] += fz;
                }
                else if (sy < 0) {
                    newLava[(r - 1) * cols_ + c] += fz;
                }

                newLava[i] -= (fx + fz);

                lavaFlowDir_[i] = glm::normalize(glm::vec2(sx, sy) + 1e-6f);
                continue;
            }





            // -------------------------------------------------
            // SLOPE-BASED FLOW (ANTI-SPIKE VERSION)
            // -------------------------------------------------
            glm::vec2 slope = computeSlope(r, c);
            float slopeLen = glm::length(slope);

            if (slopeLen < 1e-4f) {
                lavaFlowDir_[i] = glm::vec2(0.0f);
                continue;
            }

            glm::vec2 dir = slope / slopeLen;
            lavaFlowDir_[i] = dir;

            float slopeFactor = glm::clamp(slopeLen, 0.0f, 1.0f);
            float totalFlow = lavaFlowRate_ * slopeFactor * lavaH_[i] * dt;

            // ---- SAFETY CLAMP (optional but recommended) ----
            totalFlow = std::min(totalFlow, 0.5f);   // max lava moved per frame

            totalFlow = std::min(totalFlow, lavaH_[i]);

            bool atRightEdge = (c == cols_ - 1) && neighborPosX;



            int dc = (dir.x > 0.2f) - (dir.x < -0.2f);
            int ccRaw = c + dc;

            float fx = 0.0f;

            // ---- X FLOW ----
            if (dir.x > 0.2f) {
                fx = dir.x * totalFlow;

                if (c == cols_ - 1 && neighborPosX) {
                    // seam crossing
                    int nr = clampi(r, 0, neighborPosX->rows_ - 1);
                    int nc = 0;
                    int idx = nr * neighborPosX->cols_ + nc;
                    neighborPosX->incomingLava_[nr * neighborPosX->cols_ + nc] += fx;

                    neighborPosX->lavaFlowDir_[idx] += glm::vec2(1.0f, 0.0f);

                }
                else if (c < cols_ - 1) {
                    // normal in-tile flow
                    newLava[r * cols_ + (c + 1)] += fx;
                }
            }
            else if (dir.x < -0.2f) {
                fx = -dir.x * totalFlow;
                newLava[r * cols_ + (c - 1)] += fx;
            }



            // ----- Z split -----
            int dr = (dir.y > 0.2f) - (dir.y < -0.2f);
            int rr = clampi(r + dr, 0, rows_ - 1);
            int jz = rr * cols_ + c;

            float fz = std::abs(dir.y) * totalFlow;
            newLava[jz] += fz;


            // ----- remove only what actually moved -----
            float movedSum = fx + fz;
            newLava[i] -= movedSum;

        }
    }

    // -------------------------------------------------
    // APPLY INCOMING LAVA FROM NEIGHBOR TILES
    // -------------------------------------------------
    for (size_t i = 0; i < lavaH_.size(); ++i) {
        newLava[i] += incomingLava_[i];
        incomingLava_[i] = 0.0f;
    }

    lavaH_.swap(newLava);

    static const float MAX_RELATIVE_LAVA_HEIGHT = 3.0f; // meters

    for (size_t i = 0; i < lavaH_.size(); ++i) {
        lavaH_[i] = std::min(lavaH_[i], MAX_RELATIVE_LAVA_HEIGHT);
    }


   
}


void Volcano::initLavaMesh()
{
    lavaVertices_.resize(rows_ * cols_);
    lavaIndices_.clear();

    for (int r = 0; r < rows_ - 1; ++r) {
        for (int c = 0; c < cols_ - 1; ++c) {

            int i0 = r * cols_ + c;
            int i1 = i0 + 1;
            int i2 = (r + 1) * cols_ + c;
            int i3 = i2 + 1;

            lavaIndices_.push_back(i0);
            lavaIndices_.push_back(i2);
            lavaIndices_.push_back(i1);

            lavaIndices_.push_back(i1);
            lavaIndices_.push_back(i2);
            lavaIndices_.push_back(i3);
        }
    }

    glGenVertexArrays(1, &lavaVAO_);
    glGenBuffers(1, &lavaVBO_);
    glGenBuffers(1, &lavaEBO_);

    glBindVertexArray(lavaVAO_);

    glBindBuffer(GL_ARRAY_BUFFER, lavaVBO_);
    glBufferData(GL_ARRAY_BUFFER,
        lavaVertices_.size() * sizeof(Vertex),
        nullptr,
        GL_DYNAMIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, lavaEBO_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
        lavaIndices_.size() * sizeof(unsigned int),
        lavaIndices_.data(),
        GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex), (void*)offsetof(Vertex, pos));

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex), (void*)offsetof(Vertex, normal));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE,
        sizeof(Vertex), (void*)offsetof(Vertex, uv));

    glBindVertexArray(lavaVAO_);

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(
        3,
        2,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, flow)
    );

    glEnableVertexAttribArray(4);
    glVertexAttribPointer(
        4,
        1,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        (void*)offsetof(Vertex, lava)
    );

    glBindVertexArray(0);


}

void Volcano::updateLavaMesh()
{
    if (!hasLava_) return;

    for (int r = 0; r < rows_; ++r) {
        for (int c = 0; c < cols_; ++c) {

            int i = r * cols_ + c;

            float lava = lavaH_[i];

            float u = c / float(cols_ - 1);
            float v = r / float(rows_ - 1);

            float localX = (u - 0.5f) * TILE_SIZE;
            float localZ = (v - 0.5f) * TILE_SIZE;

            float x = localX + tileX_ * TILE_SIZE;
            float z = localZ + tileZ_ * TILE_SIZE;

            float terrainY = getHeight(r, c) * heightScale_;
            // Simple 4-neighbor smoothing
            float hL = (c > 0) ? lavaH_[r * cols_ + (c - 1)] : lava;
            float hR = (c < cols_ - 1) ? lavaH_[r * cols_ + (c + 1)] : lava;
            float hU = (r < rows_ - 1) ? lavaH_[(r + 1) * cols_ + c] : lava;
            float hD = (r > 0) ? lavaH_[(r - 1) * cols_ + c] : lava;

            float smoothLava = (lava + hL + hR + hU + hD) * 0.2f; // average
            float lavaY = terrainY + lerp(lava, smoothLava, 0.6f);
           

            // ---------- CONDITIONAL VISUAL RIVER FILL ----------
            if (riverMask_[i] > 0.5f && lava > 0.02f) {

                float riverVisualHeight = 1.6f;   // how full the river looks
                float t = glm::clamp(lava / 0.4f, 0.0f, 1.0f);

                // Blend from real lava height -> visually full river
                lavaY = terrainY + lerp(lava, riverVisualHeight, t);
            }
            // -----------------------------------------------


            float y = lavaY;


            lavaVertices_[i].pos = glm::vec3(x, y, z);
            lavaVertices_[i].uv = glm::vec2(x * 0.05f, z * 0.05f);
            lavaVertices_[i].normal = glm::vec3(0, 1, 0);
            lavaVertices_[i].lava = lava;


        }
    }

    glBindBuffer(GL_ARRAY_BUFFER, lavaVBO_);
    glBufferSubData(GL_ARRAY_BUFFER,
        0,
        lavaVertices_.size() * sizeof(Vertex),
        lavaVertices_.data());
}

void Volcano::drawLava(GLuint modelMatrixLocation)
{
    if (!hasLava_) return;

    if (lavaVAO_ == 0)
        return;

    glBindVertexArray(lavaVAO_);

    if (modelMatrixLocation != GLuint(-1)) {
        glUniformMatrix4fv(
            (GLint)modelMatrixLocation,
            1,
            GL_FALSE,
            &modelMatrix_[0][0]
        );
    }

    glDrawElements(GL_TRIANGLES,
        (GLsizei)lavaIndices_.size(),
        GL_UNSIGNED_INT,
        nullptr);

    glBindVertexArray(0);
}













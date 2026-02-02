// Include C++ headers
#include <iostream>
#include <string>

// Include GLEW
#include <GL/glew.h>

// Include GLFW
#include <glfw3.h>

// Include GLM
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

// Shader loading utilities and other
#include <common/shader.h>
#include <common/util.h>
#include <common/camera.h>

#include "Cube.h"
#include "Sphere.h"
#include "Box.h"
#include "MassSpringDamper.h"
#include "Collision.h"
#include "Volcano.h"
#include "common/texture.h"



using namespace std;
using namespace glm;

// Function prototypes
void initialize();
void createContext();
void mainLoop();
void free();
struct Light; struct Material;
void uploadMaterial(const Material& mtl);
void uploadLight(const Light& light);
void initShadowMap();

#define W_WIDTH 1024
#define W_HEIGHT 768
#define TITLE "Lab 07"
#define MATERIALS

// Global variables
GLFWwindow* window;
Camera* camera;
GLuint shaderProgram, depthShaderProgram;
GLuint projectionMatrixLocation, viewMatrixLocation, modelMatrixLocation;

GLuint LaLocation, LdLocation, LsLocation, lightPositionLocation, lightPowerLocation;
GLuint KdLocation, KsLocation, KaLocation, NsLocation;
GLuint KdLocation2, KsLocation2, KaLocation2, NsLocation2;
GLuint KdLocation3, KsLocation3, KaLocation3, NsLocation3;

// Skybox globals
GLuint skyboxVAO = 0;
GLuint skyboxVBO = 0;
GLuint skyboxProgram = 0;
GLuint cubemapTexture = 0;
GLuint rockTexture = 0;
GLuint lavaTexture = 0;
GLuint useTextureLoc;
GLuint diffuseSamplerLoc;

GLuint lavaDuDvTexture = 0;
GLuint dudvSamplerLoc;
GLuint timeLoc;

// Shadow Map Resolution (Higher = sharper shadows, Lower = faster)
const unsigned int SHADOW_WIDTH = 1024, SHADOW_HEIGHT = 1024;

GLuint depthMapFBO;
GLuint depthMapTexture;




std::vector<Volcano*> terrains;

Volcano* volcanoTile = nullptr;
Volcano* riverTile = nullptr;



struct Light {
    vec4 La;
    vec4 Ld;
    vec4 Ls;
    vec3 lightPosition_worldspace;
    float power;
};

struct Material {
    vec4 Ka;
    vec4 Kd;
    vec4 Ks;
    float Ns;
};

const Material defaultMaterial{
    vec4{0.1, 0.1, 0.1, 1},
    vec4{1.0, 0.8, 0.0, 1},
    vec4{0.3, 0.3, 0.3, 1},
    20.0f
};
// ---------- MATERIALS ----------

// Volcanic rock (terrain, volcano body)
const Material rockMaterial{
    glm::vec4(0.15f, 0.15f, 0.15f, 1.0f), // Ka
    glm::vec4(0.45f, 0.45f, 0.45f, 1.0f), // Kd
    glm::vec4(0.0f,  0.0f,  0.0f,  1.0f), // Ks (off for now)
    1.0f                                 // Ns
};

// Lava (bright, no specular yet)
const Material lavaMaterial{
    glm::vec4(0.35f, 0.15f, 0.05f, 1.0f), // Ka
    glm::vec4(0.95f, 0.45f, 0.15f, 1.0f), // Kd
    glm::vec4(0.0f,  0.0f,  0.0f,  1.0f), // Ks (off for now)
    1.0f
};


Light light{
    vec4{ 1, 1, 1, 1},
    vec4{ 1, 1, 1, 1},
    vec4{ 1, 1, 1, 1},
    vec3(20, 40, 8),
    1000.0f
};

Cube* cube;
Sphere* sphere;
Sphere* sphere2;
Sphere* sphere3;
Box* box;
MassSpringDamper* msd;

// Standard acceleration due to gravity
const float g = 9.80665f;

GLuint loadCubemapBMP(const vector<string>& faces)
{
    GLuint textureID;
    glGenTextures(1, &textureID);
    glBindTexture(GL_TEXTURE_CUBE_MAP, textureID);

    for (unsigned int i = 0; i < faces.size(); i++)
    {
        cout << "Reading cubemap face: " << faces[i] << endl;

        FILE* file = fopen(faces[i].c_str(), "rb");
        if (!file)
            throw runtime_error("Could not open BMP file: " + faces[i]);

        unsigned char header[54];
        fread(header, 1, 54, file);

        if (header[0] != 'B' || header[1] != 'M')
        {
            fclose(file);
            throw runtime_error("Not a BMP file: " + faces[i]);
        }

        unsigned int dataPos = *(int*)&(header[0x0A]);
        unsigned int imageSize = *(int*)&(header[0x22]);
        unsigned int width = *(int*)&(header[0x12]);
        unsigned int height = *(int*)&(header[0x16]);

        if (imageSize == 0)
            imageSize = width * height * 3;
        if (dataPos == 0)
            dataPos = 54;

        unsigned char* data = new unsigned char[imageSize];
        fread(data, 1, imageSize, file);
        fclose(file);

        glTexImage2D(
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + i,
            0,
            GL_RGB,
            width,
            height,
            0,
            GL_BGR,
            GL_UNSIGNED_BYTE,
            data
        );

        delete[] data;
    }

    // -------- ADD THESE LINES --------
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,
        GL_TEXTURE_MIN_FILTER,
        GL_LINEAR_MIPMAP_LINEAR);
    // --------------------------------

    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    return textureID;
}




void createContext() {
    shaderProgram = loadShaders(
        "shaders/StandardShading.vertexshader",
        "shaders/StandardShading.fragmentshader");

    projectionMatrixLocation = glGetUniformLocation(shaderProgram, "P");
    viewMatrixLocation = glGetUniformLocation(shaderProgram, "V");
    modelMatrixLocation = glGetUniformLocation(shaderProgram, "M");
    
    KaLocation = glGetUniformLocation(shaderProgram, "mtl.Ka");
    KdLocation = glGetUniformLocation(shaderProgram, "mtl.Kd");
    KsLocation = glGetUniformLocation(shaderProgram, "mtl.Ks");
    NsLocation = glGetUniformLocation(shaderProgram, "mtl.Ns");
    LaLocation = glGetUniformLocation(shaderProgram, "light.La");
    LdLocation = glGetUniformLocation(shaderProgram, "light.Ld");
    LsLocation = glGetUniformLocation(shaderProgram, "light.Ls");
    lightPositionLocation = glGetUniformLocation(shaderProgram, "light.lightPosition_worldspace");
    lightPowerLocation = glGetUniformLocation(shaderProgram, "light.power");

    box = new Box(8);
    // Task 1a: change the parameters of the cube
    cube = new Cube(vec3(4, 5, 4), vec3(0, 0, 0), vec3(1, 0, 1), 0.5, 1);
    // Task 2a: change the initial velocity and position, mass and radius
    sphere = new Sphere(vec3(5, 4, 4), vec3(2, 3, 4), 0.4, 10);
    sphere2 = new Sphere(vec3(3, 4, 4), vec3(1, 0, 0), 2.0, 30);
    sphere3 = new Sphere(vec3(1, 4, 4), vec3(0, 3, 0), 1.0, 23);
    // Task 3a: change the initial parameters of the system
   msd = new MassSpringDamper(vec3(4, 0, 4), vec3(0, 4, 0), 0.5, 1,
                               vec3(4, 4, 4), 50, 10, 2);

    // create volcano
    // Create tiled terrain around the volcano
    const int TILES_X = 3;   // left, center, right
    const int TILES_Z = 2;   // forward/back
    const int RES = 300;
    Image rockDisp = loadImageCPU("plastered_stone_wall_disp.bmp");


    for (int tz = -1; tz <= 1; ++tz) {
        for (int tx = -1; tx <= 4; ++tx) {

            Volcano* t = new Volcano();
            t->setTileOffset(tx, tz);

            // Set displacement BEFORE init()
            t->setDisplacementMap(rockDisp);

            t->init(RES, RES, 20.0f);

            if (tx == 0 && tz == 0) {
                t->initCraterLava(2.0f);
                t->enableLava(true);
                volcanoTile = t;
            }
            if (tx == 1 && tz == 0) {
                t->enableLava(true);
                riverTile = t;
            }
            if (volcanoTile && riverTile) {
                volcanoTile->neighborPosX = riverTile;
            }


            terrains.push_back(t);
        }
    }

    // -------------------------------------------------
// CONNECT TERRAIN TILES (lava can flow across)
// -------------------------------------------------
    for (Volcano* a : terrains) {
        for (Volcano* b : terrains) {
            if (!a || !b) continue;

            // +X neighbor (river direction)
            if (b->tileX_ == a->tileX_ + 1 &&
                b->tileZ_ == a->tileZ_) {
                a->neighborPosX = b;
            }
        }
    }




    cubemapTexture = loadCubemapBMP({
    "px.bmp",
    "nx.bmp",
    "py.bmp",
    "ny.bmp",
    "pz.bmp",
    "nz.bmp"
        });


    // -------- SKYBOX GEOMETRY --------
    float skyboxVertices[] = {
        -1,  1, -1, -1, -1, -1,  1, -1, -1,
         1, -1, -1,  1,  1, -1, -1,  1, -1,

        -1, -1,  1, -1, -1, -1, -1,  1, -1,
        -1,  1, -1, -1,  1,  1, -1, -1,  1,

         1, -1, -1,  1, -1,  1,  1,  1,  1,
         1,  1,  1,  1,  1, -1,  1, -1, -1,

        -1, -1,  1, -1,  1,  1,  1,  1,  1,
         1,  1,  1,  1, -1,  1, -1, -1,  1,

        -1,  1, -1,  1,  1, -1,  1,  1,  1,
         1,  1,  1, -1,  1,  1, -1,  1, -1,

        -1, -1, -1, -1, -1,  1,  1, -1, -1,
         1, -1, -1, -1, -1,  1,  1, -1,  1
    };

    glGenVertexArrays(1, &skyboxVAO);
    glGenBuffers(1, &skyboxVBO);
    glBindVertexArray(skyboxVAO);
    glBindBuffer(GL_ARRAY_BUFFER, skyboxVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(skyboxVertices), skyboxVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);

    // Load skybox shader
    skyboxProgram = loadShaders(
        "shaders/Skybox.vertexshader",
        "shaders/Skybox.fragmentshader"
    );

    rockTexture = loadSOIL("plastered_stone_wall_diff.bmp");
    if (rockTexture == 0) {
        throw std::runtime_error("rockTexture failed to load (SOIL returned 0). Check path/format.");
    }
    std::cout << "Rock texture ID = " << rockTexture << std::endl;

    lavaTexture = loadSOIL("lava.bmp");
    if (lavaTexture == 0) {
        throw std::runtime_error("lavaTexture failed to load (SOIL returned 0). Check path/format.");
    }
    std::cout << "Lava texture ID = " << lavaTexture << std::endl;

    useTextureLoc = glGetUniformLocation(shaderProgram, "useTexture");
    diffuseSamplerLoc = glGetUniformLocation(shaderProgram, "diffuseColorSampler");

    lavaDuDvTexture = loadSOIL("DuDv_map.bmp");
    if (lavaDuDvTexture == 0)
        throw std::runtime_error("Failed to load lava DuDv map");

    dudvSamplerLoc = glGetUniformLocation(shaderProgram, "dudvSampler");
    timeLoc = glGetUniformLocation(shaderProgram, "time");

    initShadowMap();


}

void free() {
    delete cube;
    delete sphere;
    delete sphere2;
    delete sphere3;
    delete box;
    delete msd;
    for (Volcano* t : terrains) {
        delete t;
    }
    terrains.clear();

    glDeleteProgram(shaderProgram);
    glfwTerminate();
}

void mainLoop() {
    float t = glfwGetTime();

    do {
        // --- 1. UPDATE SIMULATION ---
        float currentTime = glfwGetTime();
        float dt = currentTime - t;
        t = currentTime; // Update t for next frame

        // Update Physics (Lava Flow)
        for (Volcano* tile : terrains) {
            if (tile) tile->updateLava(dt);
        }
        for (Volcano* tile : terrains) {
            if (tile) tile->updateLavaMesh();
        }

        // =========================================================
        // STEP 1: CALCULATE LIGHT MATRICES
        // =========================================================
        float near_plane = 1.0f, far_plane = 150.0f;
        glm::mat4 lightProjection = glm::ortho(-60.0f, 60.0f, -60.0f, 60.0f, near_plane, far_plane);

        glm::mat4 lightView = glm::lookAt(glm::vec3(light.lightPosition_worldspace),
            glm::vec3(0.0f),
            glm::vec3(0.0f, 1.0f, 0.0f));

        glm::mat4 lightSpaceMatrix = lightProjection * lightView;


        // =========================================================
        // STEP 2: SHADOW PASS (Render Depth to Texture)
        // =========================================================
        glViewport(0, 0, SHADOW_WIDTH, SHADOW_HEIGHT);
        glBindFramebuffer(GL_FRAMEBUFFER, depthMapFBO);
        glClear(GL_DEPTH_BUFFER_BIT);

        glUseProgram(depthShaderProgram);
        glUniformMatrix4fv(glGetUniformLocation(depthShaderProgram, "lightVP"), 1, GL_FALSE, &lightSpaceMatrix[0][0]);

        // Draw ONLY geometry (Volcanoes) for the shadow map
        for (Volcano* vol : terrains) {
            // "draw" here just draws the mesh triangles, which is all we need for depth
            vol->draw(glGetUniformLocation(depthShaderProgram, "M"));
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);


        // =========================================================
        // STEP 3: RENDER PASS (Draw the Scene to Screen)
        // =========================================================
        // 1. Reset Viewport & Clear
        glViewport(0, 0, W_WIDTH, W_HEIGHT);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        // --- DRAW SKYBOX FIRST (Optional, keeps your original order) ---
        glDepthMask(GL_FALSE);
        glUseProgram(skyboxProgram);
        glm::mat4 view = glm::mat4(glm::mat3(camera->viewMatrix));
        glUniformMatrix4fv(glGetUniformLocation(skyboxProgram, "V"), 1, GL_FALSE, &view[0][0]);
        glUniformMatrix4fv(glGetUniformLocation(skyboxProgram, "P"), 1, GL_FALSE, &camera->projectionMatrix[0][0]);
        glBindVertexArray(skyboxVAO);
        glBindTexture(GL_TEXTURE_CUBE_MAP, cubemapTexture);
        glDrawArrays(GL_TRIANGLES, 0, 36);
        glDepthMask(GL_TRUE);

        // --- START MAIN SHADER ---
        glUseProgram(shaderProgram);

        // 2. Upload Camera & Light Matrices
        camera->update();
        glUniformMatrix4fv(viewMatrixLocation, 1, GL_FALSE, &camera->viewMatrix[0][0]);
        glUniformMatrix4fv(projectionMatrixLocation, 1, GL_FALSE, &camera->projectionMatrix[0][0]);

        // IMPORTANT: Send the Light Matrix so we know where shadows are
        glUniformMatrix4fv(glGetUniformLocation(shaderProgram, "lightVP"), 1, GL_FALSE, &lightSpaceMatrix[0][0]);

        // 3. Bind Shadow Map to Slot 2
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, depthMapTexture);
        glUniform1i(glGetUniformLocation(shaderProgram, "shadowMapSampler"), 2);

        // 4. Upload Standard Uniforms (Light, Time)
        uploadLight(light);
        glUniform1f(timeLoc, (float)glfwGetTime());

        // =========================================================
        // THIS IS WHERE YOUR "EXISTING DRAW LOOP" GOES
        // =========================================================

        // A. Draw Static Terrain (Rocks)
        
        // Tell shader: "This is ROCK (not lava)"
        glUniform1i(glGetUniformLocation(shaderProgram, "isLava"), 0);

        glUniform1i(useTextureLoc, 1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, rockTexture);
        glUniform1i(diffuseSamplerLoc, 0);

        uploadMaterial(rockMaterial);

        

        for (Volcano* t : terrains) {
            t->draw(modelMatrixLocation);
        }

        // B. Draw Lava (Magma)

        // Tell shader: "This IS LAVA" (activates flow & glow)
        glUniform1i(glGetUniformLocation(shaderProgram, "isLava"), 1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, lavaTexture);
        glUniform1i(diffuseSamplerLoc, 0);

        glActiveTexture(GL_TEXTURE1); // DuDv Map
        glBindTexture(GL_TEXTURE_2D, lavaDuDvTexture);
        glUniform1i(dudvSamplerLoc, 1);

        uploadMaterial(lavaMaterial);

        

        // ---- PUSH LAVA TOWARDS CAMERA IN DEPTH BUFFER ----
        glDisable(GL_CULL_FACE);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-0.5f, -0.5f);

        for (Volcano* t : terrains) {
            t->drawLava(modelMatrixLocation);
        }

        glDisable(GL_POLYGON_OFFSET_FILL);
        glEnable(GL_CULL_FACE);



        // =========================================================

        glfwSwapBuffers(window);
        glfwPollEvents();

    } while (glfwGetKey(window, GLFW_KEY_ESCAPE) != GLFW_PRESS &&
        glfwWindowShouldClose(window) == 0);
}

void initialize() {
    // Initialize GLFW
    if (!glfwInit()) {
        throw runtime_error("Failed to initialize GLFW\n");
    }

    glfwWindowHint(GLFW_SAMPLES, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // To make MacOS happy
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    // Open a window and create its OpenGL context
    window = glfwCreateWindow(W_WIDTH, W_HEIGHT, TITLE, NULL, NULL);
    if (window == NULL) {
        glfwTerminate();
        throw runtime_error(string(string("Failed to open GLFW window.") +
                            " If you have an Intel GPU, they are not 3.3 compatible." +
                            "Try the 2.1 version.\n"));
    }
    glfwMakeContextCurrent(window);

    // Start GLEW extension handler
    glewExperimental = GL_TRUE;

    // Initialize GLEW
    if (glewInit() != GLEW_OK) {
        glfwTerminate();
        throw runtime_error("Failed to initialize GLEW\n");
    }

    // Ensure we can capture the escape key being pressed below
    glfwSetInputMode(window, GLFW_STICKY_KEYS, GL_TRUE);

    // Hide the mouse and enable unlimited movement
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    // Set the mouse at the center of the screen
    glfwPollEvents();
    glfwSetCursorPos(window, W_WIDTH / 2, W_HEIGHT / 2);

    // Gray background color
    glClearColor(0.5f, 0.5f, 0.5f, 0.0f);

    // Enable depth test
    glEnable(GL_DEPTH_TEST);
    // Accept fragment if it closer to the camera than the former one
    glDepthFunc(GL_LESS);

    // Cull triangles which normal is not towards the camera
    glEnable(GL_CULL_FACE);
    // glFrontFace(GL_CW);
    // glFrontFace(GL_CCW);

    // enable point size when drawing points
    glEnable(GL_PROGRAM_POINT_SIZE);

    // Log
    logGLParameters();

    // Create camera
    camera = new Camera(window);


}

void uploadMaterial(const Material& mtl) {
    glUniform4f(KaLocation, mtl.Ka.r, mtl.Ka.g, mtl.Ka.b, mtl.Ka.a);
    glUniform4f(KdLocation, mtl.Kd.r, mtl.Kd.g, mtl.Kd.b, mtl.Kd.a);
    glUniform4f(KsLocation, mtl.Ks.r, mtl.Ks.g, mtl.Ks.b, mtl.Ks.a);
    glUniform1f(NsLocation, mtl.Ns);
}

void uploadLight(const Light& light) {
    glUniform4f(LaLocation, light.La.r, light.La.g, light.La.b, light.La.a);
    glUniform4f(LdLocation, light.Ld.r, light.Ld.g, light.Ld.b, light.Ld.a);
    glUniform4f(LsLocation, light.Ls.r, light.Ls.g, light.Ls.b, light.Ls.a);
    glUniform3f(lightPositionLocation, light.lightPosition_worldspace.x,
        light.lightPosition_worldspace.y, light.lightPosition_worldspace.z);
    glUniform1f(lightPowerLocation, light.power);
}

void initShadowMap() {
    // 1. Create Framebuffer Object (FBO)
    glGenFramebuffers(1, &depthMapFBO);

    // 2. Create the Depth Texture
    glGenTextures(1, &depthMapTexture);
    glBindTexture(GL_TEXTURE_2D, depthMapTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT,
        SHADOW_WIDTH, SHADOW_HEIGHT, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);

    // Texture Parameters (Crucial for shadows)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    float borderColor[] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);

    // 3. Attach texture to FBO
    glBindFramebuffer(GL_FRAMEBUFFER, depthMapFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthMapTexture, 0);

    // Tell OpenGL we don't need color for this framebuffer (Depth only!)
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    depthShaderProgram = loadShaders("shaders/ShadowMapping.vertexshader", "shaders/Depth.fragmentshader");
}

int main(void) {
    try {
        initialize();
        createContext();
        mainLoop();
        free();
    } catch (exception& ex) {
        cout << ex.what() << endl;
        getchar();
        free();
        return -1;
    }

    return 0;
}
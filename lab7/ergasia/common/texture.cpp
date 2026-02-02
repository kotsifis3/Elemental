#include "texture.h"

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <SOIL.h>

#include <iostream>
#include <stdexcept>
#include <cstring>

using namespace std;

// ============================================================
// CPU IMAGE LOADER (for displacement maps)
// ============================================================

Image loadImageCPU(const char* path)
{
    Image img;
    int channels;

    unsigned char* pixels = SOIL_load_image(
        path,
        &img.width,
        &img.height,
        &channels,
        SOIL_LOAD_L   // grayscale
    );

    if (!pixels) {
        throw runtime_error(
            string("Failed to load displacement map: ") + path
        );
    }

    img.data.assign(pixels, pixels + img.width * img.height);
    SOIL_free_image_data(pixels);

    return img;
}

// ============================================================
// GPU TEXTURE LOADERS
// ============================================================

GLuint loadSOIL(const char* imagePath)
{
    cout << "Reading image: " << imagePath << endl;

    GLuint texture = SOIL_load_OGL_texture(
        imagePath,
        SOIL_LOAD_RGB,
        SOIL_CREATE_NEW_ID,
        SOIL_FLAG_TEXTURE_REPEATS | SOIL_FLAG_POWER_OF_TWO
    );

    if (texture == 0) {
        cout << "SOIL loading error: "
            << SOIL_last_result() << endl;
    }

    return texture;
}

// ------------------------------------------------------------

GLuint loadBMP(const char* imagePath)
{
    cout << "Reading image: " << imagePath << endl;

    unsigned char header[54];
    unsigned int dataPos;
    unsigned int imageSize;
    unsigned int width, height;
    unsigned char* data;

    FILE* file = fopen(imagePath, "rb");
    if (!file)
        throw runtime_error(string("Image could not be opened: ") + imagePath);

    if (fread(header, 1, 54, file) != 54) {
        fclose(file);
        throw runtime_error("Not a correct BMP file");
    }

    if (header[0] != 'B' || header[1] != 'M') {
        fclose(file);
        throw runtime_error("Not a correct BMP file");
    }

    if (*(int*)&(header[0x1E]) != 0 ||
        *(int*)&(header[0x1C]) != 24) {
        fclose(file);
        throw runtime_error("Not a correct BMP file");
    }

    dataPos = *(int*)&(header[0x0A]);
    imageSize = *(int*)&(header[0x22]);
    width = *(int*)&(header[0x12]);
    height = *(int*)&(header[0x16]);

    if (imageSize == 0) imageSize = width * height * 3;
    if (dataPos == 0) dataPos = 54;

    data = new unsigned char[imageSize];
    fread(data, 1, imageSize, file);
    fclose(file);

    GLuint textureID;
    glGenTextures(1, &textureID);
    glBindTexture(GL_TEXTURE_2D, textureID);

    glTexImage2D(
        GL_TEXTURE_2D, 0, GL_RGB,
        width, height, 0,
        GL_BGR, GL_UNSIGNED_BYTE, data
    );

    delete[] data;

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);

    return textureID;
}

// ------------------------------------------------------------

#define FOURCC_DXT1 0x31545844
#define FOURCC_DXT3 0x33545844
#define FOURCC_DXT5 0x35545844

GLuint loadDDS(const char* imagePath)
{
    unsigned char header[124];
    FILE* fp = fopen(imagePath, "rb");

    if (!fp)
        throw runtime_error(string("Image could not be opened: ") + imagePath);

    char filecode[4];
    fread(filecode, 1, 4, fp);
    if (strncmp(filecode, "DDS ", 4) != 0) {
        fclose(fp);
        throw runtime_error("DDS error");
    }

    fread(&header, 124, 1, fp);

    unsigned int height = *(unsigned int*)&(header[8]);
    unsigned int width = *(unsigned int*)&(header[12]);
    unsigned int linearSize = *(unsigned int*)&(header[16]);
    unsigned int mipMapCount = *(unsigned int*)&(header[24]);
    unsigned int fourCC = *(unsigned int*)&(header[80]);

    unsigned char* buffer;
    unsigned int bufsize =
        mipMapCount > 1 ? linearSize * 2 : linearSize;

    buffer = (unsigned char*)malloc(bufsize);
    fread(buffer, 1, bufsize, fp);
    fclose(fp);

    unsigned int format;
    switch (fourCC) {
    case FOURCC_DXT1: format = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT; break;
    case FOURCC_DXT3: format = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT; break;
    case FOURCC_DXT5: format = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT; break;
    default: free(buffer); return 0;
    }

    GLuint textureID;
    glGenTextures(1, &textureID);
    glBindTexture(GL_TEXTURE_2D, textureID);

    unsigned int blockSize =
        (format == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT) ? 8 : 16;

    unsigned int offset = 0;
    for (unsigned int level = 0;
        level < mipMapCount && (width || height);
        ++level)
    {
        unsigned int size =
            ((width + 3) / 4) *
            ((height + 3) / 4) *
            blockSize;

        glCompressedTexImage2D(
            GL_TEXTURE_2D, level, format,
            width, height, 0, size, buffer + offset
        );

        offset += size;
        width = max(1u, width / 2);
        height = max(1u, height / 2);
    }

    free(buffer);
    return textureID;
}

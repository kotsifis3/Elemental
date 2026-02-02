#include "Collision.h"
#include "Box.h"
#include "Sphere.h"
using namespace glm;

void handleBoxSphereCollision(Box& box, Sphere& sphere);
void handleSphereSphereCollision(Sphere& a, Sphere& b);
bool checkForBoxSphereCollision(glm::vec3 &pos, const float& r,
                                const float& size, glm::vec3& n);
bool checkForSphereSphereCollision(vec3& pos1, float r1,
    vec3& pos2, float r2, vec3& n);

void handleBoxSphereCollision(Box& box, Sphere& sphere) {
    vec3 n;
    if (checkForBoxSphereCollision(sphere.x, sphere.r, box.size, n)) {
        // Task 2b: define the velocity of the sphere after the collision
        sphere.v = sphere.v - 2.0f * dot(sphere.v, n) * n;
            sphere.P = sphere.v * sphere.m;
    }
}

void handleSphereSphereCollision(Sphere& a, Sphere& b)
{
    vec3 n;
    if (checkForSphereSphereCollision(a.x, a.r, b.x, b.r, n)) {

        // relative velocity
        vec3 relV = a.v - b.v;

        float velAlongNormal = dot(relV, n);
        if (velAlongNormal > 0) return; // spheres separating

        // assuming equal masses and elastic collision
        vec3 impulse = -2.0f * velAlongNormal * n * 0.5f;

        a.v += impulse;
        b.v -= impulse;

        a.P = a.v * a.m;
        b.P = b.v * b.m;
    }
}


bool checkForBoxSphereCollision(vec3 &pos, const float& r,
                                const float& size, vec3& n) {
    if (pos.x - r <= 0) {
        //correction
        float dis = -(pos.x - r);
        pos = pos + vec3(dis, 0, 0);

        n = vec3(-1, 0, 0);
    } else if (pos.x + r >= size) {
        //correction
        float dis = size - (pos.x + r);
        pos = pos + vec3(dis, 0, 0);

        n = vec3(1, 0, 0);
    } else if (pos.y - r <= 0) {
        //correction
        float dis = -(pos.y - r);
        pos = pos + vec3(0, dis, 0);

        n = vec3(0, -1, 0);
    } else if (pos.y + r >= size) {
        //correction
        float dis = size - (pos.y + r);
        pos = pos + vec3(0, dis, 0);

        n = vec3(0, 1, 0);
    } else if (pos.z - r <= 0) {
        //correction
        float dis = -(pos.z - r);
        pos = pos + vec3(0, 0, dis);

        n = vec3(0, 0, -1);
    } else if (pos.z + r >= size) {
        //correction
        float dis = size - (pos.z + r);
        pos = pos + vec3(0, 0, dis);

        n = vec3(0, 0, 1);
    } else {
        return false;
    }

    return true;
}

bool checkForSphereSphereCollision(vec3& pos1, float r1,
    vec3& pos2, float r2, vec3& n)
{
    vec3 diff = pos2 - pos1;
    float dist = length(diff);
    float minDist = r1 + r2;

    if (dist < minDist) {
        // normal of collision
        n = normalize(diff);

        // push spheres apart equally
        float penetration = minDist - dist;
        pos1 -= n * (penetration * 0.5f);
        pos2 += n * (penetration * 0.5f);

        return true;
    }
    return false;
}

#include "gl_utils.hpp"
#include "scene.hpp"

#include <GLFW/glfw3.h>
#include "glm/gtc/matrix_access.hpp"

#include <array>
#include <glm/ext/matrix_transform.hpp>

constexpr bool useSampleFrustrum = false;
constexpr bool debugLight = false;

constexpr size_t Nx = 16;
constexpr size_t Ny = 9;
constexpr size_t Nz = 24;
constexpr size_t N = Nx * Ny * Nz;
constexpr size_t MAX_LIGHTS_PER_CLUSTER = 16;

struct Cluster
{
  glm::vec4 minXYZ;
  glm::vec4 maxXYZ;
};

void cullLights(GLuint visSSBO, GLuint shader)
{
  clearSSBO(visSSBO, 0);
  
  const uint32_t num_light = (uint32_t)lights().size();
  
  std::array<glm::vec4, 6> planes;

  glm::mat4 vp;
  
  if constexpr (useSampleFrustrum)
  {
    constexpr float yaw = 0.0f;
    constexpr float pitch = -0.15f;
    const glm::vec3 look(std::cos(pitch) * std::sin(yaw), std::sin(pitch), -std::cos(pitch) * std::cos(yaw));
    constexpr glm::vec3 eye(32.f, 8.f, 42.f);
    const glm::mat4 view = glm::lookAt(eye, eye+look, glm::vec3(0.f, 1.f, 0.f));
    vp = projMatrix() * view;
  }
  else
  {
    vp = projMatrix() * viewMatrix();
  }
  
  const glm::vec4 r1 = glm::row(vp, 0);
  const glm::vec4 r2 = glm::row(vp, 1);
  const glm::vec4 r3 = glm::row(vp, 2);
  const glm::vec4 r4 = glm::row(vp, 3);
  
  planes[0] = r4 + r1;
  planes[1] = r4 - r1;
  planes[2] = r4 + r2;
  planes[3] = r4 - r2;
  planes[4] = r4 + r3;
  planes[5] = r4 - r3;
  
  for (auto& plane : planes)
  {
    const float len = glm::length(glm::vec3(plane));
    plane /= len;
  }

  const float plane[6*4] = {
    planes[0].x, planes[0].y, planes[0].z, planes[0].w,
    planes[1].x, planes[1].y, planes[1].z, planes[1].w,
    planes[2].x, planes[2].y, planes[2].z, planes[2].w,
    planes[3].x, planes[3].y, planes[3].z, planes[3].w,
    planes[4].x, planes[4].y, planes[4].z, planes[4].w,
    planes[5].x, planes[5].y, planes[5].z, planes[5].w
  };
  
  glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
  glUseProgram(shader);
  
  glUniform1ui(glGetUniformLocation(shader, "numLights"), num_light);
  glUniform4fv(glGetUniformLocation(shader, "planes"), 6, plane);
  glDispatchCompute(ceilDiv(num_light, 256), 1, 1);
}

void clustering(GLuint clusterSSBO, GLuint shader)
{
  clearSSBO(clusterSSBO, 0);
  
  glUseProgram(shader);
  glUniform3ui(glGetUniformLocation(shader, "N"), Nx, Ny, Nz);
  glUniform2ui(glGetUniformLocation(shader, "screenSize"), windowWidth(), windowHeight());
  glUniform2f(glGetUniformLocation(shader, "screenPanes"), NearPane(), FarPane());
  glUniformMatrix4fv(glGetUniformLocation(shader, "InvProj"), 1, false, &glm::inverse(projMatrix())[0][0]);
  glUniformMatrix4fv(glGetUniformLocation(shader, "InvView"), 1, false, &glm::inverse(viewMatrix())[0][0]);
  
  glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
  glDispatchCompute(Nx, Ny, Nz);
}

void assignation(const GLuint lightCountSSBO, const GLuint overflowSSBO, GLuint shader)
{
  clearSSBO(lightCountSSBO, 0);
  clearSSBO(overflowSSBO, 0);
  
  glUseProgram(shader);
  glUniform1ui(glGetUniformLocation(shader, "numLights"), nLights());
  glUniform1ui(glGetUniformLocation(shader, "numCluster"), N);
  glUniform1ui(glGetUniformLocation(shader, "maxPerCluster"), MAX_LIGHTS_PER_CLUSTER);
  
  glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
  glDispatchCompute(ceilDiv(N, 64), ceilDiv(nLights(), 8), 1);
}

int main(int argc, char** argv) {
  const char* map = "map/1smallmap.pk3";
  
  if (!initWindow(1280, 720, "Compute shaders")) {
    return 1;
  }
  if (!loadMap(map)) {
    return 1;
  }

  const GLuint cullShader = loadComputeProgram("lightCulling.comp");
  const GLuint clusterShader = loadComputeProgram("clustering.comp");
  const GLuint assignationShader = loadComputeProgram("assignation.comp");

  GLuint lightSSBO = makeSSBO(0, (GLsizeiptr)(nLights() * 8 * sizeof(float)), lights().data());
  GLuint visibility = makeSSBO(1, (GLsizeiptr)(nLights() * sizeof(GLuint)), nullptr);
  GLuint clusterSSBO = makeSSBO(2, N * sizeof(Cluster), nullptr);
  GLuint clusterLightCountSSBO = makeSSBO(3, N * sizeof(GLuint), nullptr);
  GLuint clusterLightsSSBO = makeSSBO(4, N * sizeof(GLuint) * MAX_LIGHTS_PER_CLUSTER, nullptr);
  GLuint overflowSSBO = makeSSBO(5, N * sizeof(GLuint), nullptr);
  
  while (!windowShouldClose()) {
    updateLights(static_cast<float>(glfwGetTime()));
    
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, lightSSBO);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)(nLights() * 8 * sizeof(float)), lights().data());
    
    cullLights(visibility, cullShader);
    clustering(clusterSSBO, clusterShader);
    assignation(clusterLightCountSSBO, overflowSSBO, assignationShader);
    
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    renderGBuffer(debugLight ? lightSSBO : 0);
    displayDebugLight(MAX_LIGHTS_PER_CLUSTER);
    pollAndSwap();
  }
  
  glDeleteBuffers(1, &visibility);
  glDeleteBuffers(1, &lightSSBO);
  glDeleteBuffers(1, &clusterSSBO);
  glDeleteBuffers(1, &clusterLightCountSSBO);
  glDeleteBuffers(1, &clusterLightsSSBO);
  glDeleteBuffers(1, &overflowSSBO);
  
  glDeleteProgram(cullShader);
  glDeleteProgram(clusterShader);
  glDeleteProgram(assignationShader);
  
  shutdownWindow();
  return 0;
}

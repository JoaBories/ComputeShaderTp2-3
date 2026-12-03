#version 430 core
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D posTex;
uniform sampler2D nrmTex;
uniform sampler2D albTex;

struct PointLight {
  vec4 positionRadius; // xyz : position (repere MONDE), w : rayon
  vec4 colorIntensity; // rgb : couleur, w : intensite
};

layout(std430, binding = 0) readonly buffer Lights {
  PointLight lights[];
};

layout(std430, binding = 1) readonly buffer Vis {
  uint visibleCount; // compte les lumieres retenues
  uint visible[]; // indices des lumieres retenues
};

layout(std430, binding = 3) buffer LightCount {
  uint lightCount[]; // par cluster
};
layout(std430, binding = 4) readonly buffer LightIndices {
  uint lightIndices[]; // cluster * MAX_PER_CLUSTER + slot
};

void main() {
  vec3 n = texture(nrmTex, vUv).xyz;
  vec3 alb = texture(albTex, vUv).rgb;
  
  vec3 P = texture(posTex, vUv).rgb;

  vec3 Lo = alb * 0.1; // ambient faible

  vec3 light = vec3(0.0f);
  for (int i = 0; i < visibleCount; i++)
  {
    vec3 lpos = lights[visible[i]].positionRadius.xyz;
    float lrad = lights[visible[i]].positionRadius.w;

    float dist = dot(lpos - P, lpos - P);
    if (dist < lrad*lrad)
    {
      float d = sqrt(dist);
      vec3 lDir = (lpos - P) / d;

      vec3 lcolor = lights[visible[i]].colorIntensity.rgb;
      float intensity = lights[visible[i]].colorIntensity.w;
      float attenuation = 1-d/lrad;
      light += lcolor * intensity * max(dot(lDir, n), 0.0f) * attenuation * attenuation;
    }
  }

  fragColor = vec4(Lo+alb*light, 1.0);
}

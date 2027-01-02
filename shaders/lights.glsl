// Le calcul des lumières directes : le soleil et les lampes
// Ce fichier n'est pas compilé seul : shader.frag et terrain.frag l'incluent

const int MAX_LIGHTS = 32;      // DOIT rester identique à UniformBufferObject.hpp

// une lampe, rangée comme le GpuLight du C++
struct GpuLight {
    vec4 positionRange;         // xyz = sa place dans le monde, w = sa portée
    vec4 colorIntensity;        // rgb = sa couleur, w = son intensité
};

// Ce qu'une surface renvoie vers la caméra quand une lumière blanche l'éclaire
// N = où regarde la surface, V = vers la caméra, L = vers la lumière
vec3 directLight(vec3 N, vec3 V, vec3 L, vec3 baseColor, float metallic, float roughness) {
    vec3  H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);          // 1 = bien en face de la lumière, 0 = de côté ou de dos
    float NdotV = max(dot(N, V), 0.0001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    // le reflet : petit et vif si c'est lisse, large et doux si c'est rugueux
    float a2 = roughness * roughness * roughness * roughness;
    float d  = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D  = a2 / (3.14159265 * d * d);
    float k  = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    float G  = (NdotV / (NdotV * (1.0 - k) + k)) * (NdotL / (NdotL * (1.0 - k) + k));
    vec3  F0 = mix(vec3(0.04), baseColor, metallic);
    vec3  F  = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);
    vec3  specular = (D * G * F) / (4.0 * NdotV * NdotL + 0.0001);

    // la couleur de la surface ; un métal n'a que des reflets
    vec3 diffuse = (vec3(1.0) - F) * (1.0 - metallic) * baseColor / 3.14159265;

    return (diffuse + specular) * NdotL;
}

// La lumière d'une lampe sur un point du monde
vec3 lampLight(GpuLight lamp, vec3 worldPos, vec3 N, vec3 V, vec3 baseColor, float metallic, float roughness) {
    vec3  toLamp = lamp.positionRange.xyz - worldPos;
    float dist   = length(toLamp);
    float range  = lamp.positionRange.w;
    if (dist >= range || dist < 0.0001) return vec3(0.0);      // trop loin : rien à calculer

    // de moins en moins fort avec la distance, et exactement zéro au bout de la portée
    // x = 0 à côté de la lampe, 1 au bout : une portée deux fois plus grande éclaire deux fois plus loin
    float x    = dist / range;
    float edge = 1.0 - x * x;
    float fade = edge * edge / (1.0 + 25.0 * x * x);

    vec3 light = lamp.colorIntensity.rgb * lamp.colorIntensity.w * fade;
    return directLight(N, V, toLamp / dist, baseColor, metallic, roughness) * light;
}
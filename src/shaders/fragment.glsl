#version 460
layout (location = 0) in vec4 v_color;
layout (location = 1) in vec3 v_normal;
layout (location = 2) in vec2 v_texcoord;
layout (location = 3) in vec3 v_tangent;
layout (location = 4) in vec3 v_pos;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2D colourMap;
layout(set = 2, binding = 1) uniform sampler2D normalMap;

//Vertex shaders: Set 0 for samplers/storage, Set 1 for uniform data!
//Fragment shaders: Set 2 for samplers/storage, Set 3 for uniform data!

layout (row_major, set = 3, binding = 0) uniform Uniforms {
    vec3 sunPosition;
} ubo;

void main()
{
    //very fun shi
    //vec3 a = v_pos.xyz * 0.075f;
    //a.x *= 2.5f;
    //FragColor = vec4(a + ubo.sunPosition.xyz, 1);
    //return;

    // sunDir.y is the vertical component: -1=below horizon, 0=horizon, 1=zenith
    float elevation = ubo.sunPosition.y;

    // Sample albedo
    vec3 albedo = v_color.xyz * texture(colourMap, v_texcoord).rgb;

    // Sample tangent-space normal
    vec3 sampledNormal = texture(normalMap, v_texcoord).rgb;
    sampledNormal = sampledNormal * 2.0 - 1.0;

    vec3 N = normalize(v_normal);
    vec3 T = normalize(v_tangent - N * dot(v_tangent, N));
    vec3 B = normalize(cross(N, T));

    mat3 TBN = mat3(T, B, N);

    // Transform normal from tangent space to world/view space
    vec3 normal = normalize(TBN * sampledNormal);

    // Directional light
    vec3 lightDir = normalize(ubo.sunPosition.xyz);

    vec3 sunColor = mix(vec3(1.0, 0.4, 0.1), vec3(1.0, 0.95, 0.85), clamp(elevation * 3.0, 0.0, 1.0));
    
    float ambient = mix(0.02, 0.25, clamp(elevation * 2.0, 0.0, 1.0));

    float diffuse = max(dot(normal, lightDir), 0.0);
    float sunStrength = clamp(elevation * 4.0, 0.0, 1.0);
    vec3 lighting = vec3(ambient) + sunColor * diffuse * 0.75 * sunStrength;

    FragColor = vec4(albedo * lighting, v_color.a);
}
/*
// Construct TBN (Tangent bitangent normal) matrix
vec3 N = normalize(v_normal);
vec3 T = normalize(v_tangent - N * dot(v_tangent, N));
vec3 B = normalize(cross(N, T));

mat3 TBN = mat3(T, B, N);

// Transform normal from tangent space to world/view space
vec3 normal = normalize(TBN * sampledNormal);

// Directional light
vec3 lightDir = normalize(ubo.sunPosition.xyz);

// Sun fully above horizon at elevation ~0.125, smooth fade
float sunAboveHorizon = clamp(elevation * 8.0, 0.0, 1.0);

// Sunrise/sunset = orange-red, noon = slightly warm white
float sunAngle = clamp(elevation * 2.0, 0.0, 1.0);
vec3 sunsetColor = vec3(1.0, 1.0, 1.0);
vec3 noonColor = vec3(1.0, 0.97, 0.90);
vec3 sunColor = mix(sunsetColor, noonColor, sunAngle);

// Day ambient = blue sky bounce, night = dark blue moonlight
//vec3 dayAmbient = vec3(0.15, 0.20, 0.30);
//vec3 nightAmbient = vec3(0.01, 0.01, 0.03);
//vec3 ambientColor = mix(nightAmbient, dayAmbient, sunAboveHorizon);
vec3 ambientColor = vec3(0, 0, 0);

//[-1,1] -> [0,1]
float diffuse = dot(normal, lightDir) * 0.5 + 0.5;
diffuse = diffuse * diffuse; //quad. curve for realistic falloff around edges

vec3 lighting = ambientColor + sunColor * diffuse * 0.85 * sunAboveHorizon;

FragColor = vec4(albedo * lighting, v_color.a);
}*/
#version 460
layout (location = 0) in vec4 v_color;
layout (location = 1) in vec3 v_normal;
layout (location = 2) in vec2 v_texcoord;
layout (location = 3) in vec3 v_tangent;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2D colourMap;
layout(set = 2, binding = 1) uniform sampler2D normalMap;

void main()
{
    // sunDir.y is the vertical component: -1=below horizon, 0=horizon, 1=zenith
    float elevation = 1; //sundir.y -1 to 1

    vec3 nightColor = vec3(0.01, 0.01, 0.05);  // deep blue-black
    vec3 sunsetColor = vec3(1.0, 0.35, 0.05);  // orange-red
    vec3 dayColor = vec3(0.3, 0.6, 1.0);   // sky blue
    vec3 zenithColor = vec3(0.1, 0.3, 0.9);   // darker blue at zenith

    // t goes 0→1 from horizon to zenith
    float t = smoothstep(0.0, 1.0, elevation);

    vec3 skyColor = mix(sunsetColor, mix(dayColor, zenithColor, t), clamp(elevation, 0.0, 1.0));
    // Below horizon: blend to night
    skyColor = mix(nightColor, skyColor, clamp(elevation + 0.1, 0.0, 1.0));

    // Sample albedo
    vec3 albedo = v_color.xyz * texture(colourMap, v_texcoord).rgb;

    // Sample tangent-space normal
    vec3 sampledNormal = texture(normalMap, v_texcoord).rgb;
    sampledNormal = sampledNormal * 2.0 - 1.0;

    // Construct TBN (Tangent bitangent normal) matrix
    vec3 N = normalize(v_normal);
    vec3 T = normalize(v_tangent - N * dot(v_tangent, N));
    vec3 B = normalize(cross(N, T));

    mat3 TBN = mat3(T, B, N);

    // Transform normal from tangent space to world/view space
    vec3 normal = normalize(TBN * sampledNormal);

    // Directional light
    vec3 lightDir = normalize(vec3(-0.35, 0.85, 0.45));

    //    float ambient = 0.25f; //TODO: Calculate ambient from screen AO?

    vec3 sunColor = mix(vec3(1.0, 0.4, 0.1), vec3(1.0, 0.95, 0.85), clamp(elevation * 3.0, 0.0, 1.0));

    float ambient = mix(0.02, 0.25, clamp(elevation * 2.0, 0.0, 1.0));

    float diffuse = max(dot(normal, lightDir), 0.0);
    float sunStrength = clamp(elevation * 4.0, 0.0, 1.0);
    vec3 lighting = vec3(ambient) + sunColor * diffuse * 0.75 * sunStrength;

    FragColor = vec4(albedo * lighting, v_color.a);
}
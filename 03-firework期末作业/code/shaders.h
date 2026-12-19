#pragma once

// All GLSL sources live here as string literals, so the executable has no
// runtime asset dependencies.

const char* kFullscreenVert = R"(
#version 330 core
out vec2 vUV;
void main() {
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0,
                  gl_VertexID == 2 ? 3.0 : -1.0);
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

const char* kSkyFrag = R"(
#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform samplerCube uSky;
uniform mat4 uInvViewProj;
uniform vec3 uCam;
void main() {
    vec4 p = uInvViewProj * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec3 dir = normalize(p.xyz / p.w - uCam);

    vec3 color = mix(vec3(0.014, 0.020, 0.042), vec3(0.002, 0.005, 0.014),
                     clamp(dir.y, 0.0, 1.0));
    color += vec3(0.082, 0.031, 0.040) * exp(-abs(dir.y) * 12.0);
    color += 0.29 * texture(uSky, dir).rgb; // procedural stars
    FragColor = vec4(color, 1.0);
}
)";

const char* kGroundVert = R"(
#version 330 core
layout(location = 0) in vec3 aPos;
out vec3 vWorld;
uniform mat4 uViewProj;
void main() {
    vWorld = aPos;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kGroundFrag = R"(
#version 330 core
in vec3 vWorld;
out vec4 FragColor;
uniform vec3 uCam;
uniform float uRadius;
uniform int uLightCount;
uniform vec3 uLightPos[8];
uniform vec3 uLightColor[8];

void main() {
    vec3 N = normalize(vWorld - vec3(0.0, -uRadius, 0.0));
    vec3 V = normalize(uCam - vWorld);
    vec3 base = vec3(0.025, 0.032, 0.048);
    vec3 color = base * 0.45;

    for (int i = 0; i < uLightCount; ++i) {
        vec3 toLight = uLightPos[i] - vWorld;
        float d = length(toLight);
        vec3 L = toLight / max(d, 1e-3);
        float atten = 1.0 / (1.0 + 0.05 * d + 0.004 * d * d);
        float diffuse = max(dot(N, L), 0.0);
        vec3 H = normalize(L + V);
        float specular = pow(max(dot(N, H), 0.0), 64.0);
        color += uLightColor[i] * (base * diffuse + specular * 0.03) * atten;
    }

    float dist = length(uCam - vWorld);
    color = mix(color, vec3(0.025, 0.025, 0.045), smoothstep(250.0, 1400.0, dist));
    FragColor = vec4(color * 0.28, 0.0); // zero alpha marks water for the composite pass
}
)";

const char* kCityVert = R"(
#version 330 core
uniform mat4 uViewProj;
uniform float uBlocksPerRing;
out vec3 vWorld;
out vec2 vUV;
flat out vec3 vBlock; // building id, width, material (-1 roof, 0 wall, 1 glass)

void main() {
    const vec2 corners[6] = vec2[](vec2(0,0), vec2(1,0), vec2(1,1),
                                   vec2(0,0), vec2(1,1), vec2(0,1));
    const vec2 sides[4] = vec2[](vec2(1,0), vec2(0,1), vec2(-1,0), vec2(0,-1));
    int face = (gl_VertexID / 6) % 5;
    vec2 uv = corners[gl_VertexID % 6];

    float id = float(gl_InstanceID);
    float row = floor(id / uBlocksPerRing);
    float angle = (id + row * 0.37) * 6.2831853 / uBlocksPerRing;
    vec2 radial = vec2(sin(angle), -cos(angle));
    vec3 seed = fract(sin((id + 1.0) * vec3(78.6, 12.3, 56.8)) * 4375.5);
    float radius = 185.0 + row * 46.0 + seed.x * 12.0;
    float width = (0.048 + seed.y * 0.020) * radius;
    float height = 7.0 + row * 10.0 + seed.z * seed.z * (15.0 + 12.0 * row);
    float glass = step(0.68, seed.y);
    if (row == 1.0 && gl_InstanceID % 9 == 3) {
        height = 68.0 + seed.x * 20.0;
        glass = 1.0;
    }

    // Keep the centre of the opening shot clear for the fireworks.
    height *= mix(0.52, 1.0, smoothstep(0.1, 0.75, abs(radial.x)));
    float base = -8.0;
    if (gl_VertexID >= 30) {
        base = height;
        height += width * (0.10 + 0.36 * seed.x);
        width *= 0.3 + 0.5 * seed.z;
    }
    vec2 n = sides[face % 4];
    vec2 local = face == 4 ? uv - 0.5 : 0.5 * n + vec2(-n.y, n.x) * (uv.x - 0.5);
    vec2 pos = radial * (radius + local.y * width) + vec2(-radial.y, radial.x) * local.x * width;
    vWorld = vec3(pos.x, face == 4 ? height : mix(base, height, uv.y), pos.y);
    vUV = vec2(uv.x * width, height - vWorld.y);
    vBlock = vec3(id, width, face == 4 ? -1.0 : glass);
    gl_Position = uViewProj * vec4(vWorld, 1.0);
}
)";

const char* kCityFrag = R"(
#version 330 core
in vec3 vWorld;
in vec2 vUV;
flat in vec3 vBlock;
out vec4 FragColor;
uniform vec3 uCam;
uniform samplerCube uSky;
uniform sampler2D uSparks;
uniform mat4 uSparkVP;
uniform int uLightCount;
uniform vec3 uLightPos[8];
uniform vec3 uLightColor[8];

float hash(vec2 p) {
    vec3 q = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

vec3 glassReflection(vec3 ray) {
    vec3 light = vec3(0.009, 0.024, 0.048) + 0.25 * texture(uSky, ray).rgb;
    // Intersect the reflected ray with the central plane of the fireworks.
    float denom = dot(ray.xz, uCam.xz);
    if (denom > 0.01) {
        float t = -dot(vWorld.xz, uCam.xz) / denom;
        vec2 uv = (uSparkVP * vec4(vWorld + ray * t, 1.0)).xy * 0.5 + 0.5;
        if (t > 0.0 && all(lessThan(abs(uv - 0.5), vec2(0.5)))) {
            light += 0.75 * texture(uSparks, uv).rgb;
        }
    }
    for (int i = 0; i < uLightCount; ++i) {
        vec3 L = normalize(uLightPos[i] - vWorld);
        light += 0.002 * uLightColor[i] * pow(max(dot(ray, L), 0.0), 240.0);
    }
    return light;
}

void main() {
    vec3 N = normalize(cross(dFdx(vWorld), dFdy(vWorld)));
    vec3 color = vec3(0.002, 0.004, 0.010) * (0.55 + abs(N.z));
    if (vBlock.z >= 0.0) {
        vec2 grid = vUV / vec2(1.10, 1.62);
        vec2 edge = abs(fract(grid) - 0.5);
        vec2 pane = 1.0 - smoothstep(vec2(0.30, 0.20), vec2(0.45, 0.38), edge);
        float lit = hash(floor(grid) + vBlock.x * 11.0);
        vec3 tint = mix(vec3(1.0, 0.51, 0.19), vec3(0.32, 0.68, 1.0), hash(vBlock.xx));
        color += tint * pane.x * pane.y * smoothstep(0.60, 1.0, lit) * 0.29;
        if (vBlock.z > 0.0) {
            vec3 ray = reflect(normalize(vWorld - uCam), N);
            color = color * 0.36 + glassReflection(ray) * (0.30 + 0.70 * pane.x * pane.y);
            float rim = min(vUV.y, min(vUV.x, vBlock.y - vUV.x));
            color += tint * (1.0 - smoothstep(0.06, 0.38, rim)) * 0.35;
        }
    }
    float fog = smoothstep(270.0, 470.0, length(uCam - vWorld));
    FragColor = vec4(mix(color, vec3(0.034, 0.040, 0.080), 0.65 * fog), 1.0);
}
)";

const char* kSmokeVert = R"(
#version 330 core
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec4 aCenterRadius;
layout(location = 2) in vec4 aTintOpacity;
layout(location = 3) in vec3 aAngleOffset;
uniform mat4 uView;
uniform mat4 uProj;
out vec3 vWorld;
out vec2 vCorner;
out vec2 vUV;
out vec4 vTintOpacity;

void main() {
    float c = cos(aAngleOffset.x), s = sin(aAngleOffset.x);
    vCorner = mat2(c, s, -s, c) * aCorner;
    vWorld = aCenterRadius.xyz + transpose(mat3(uView)) * vec3(vCorner * aCenterRadius.w, 0.0);
    vUV = 0.5 + 0.38 * aCorner + aAngleOffset.yz;
    vTintOpacity = aTintOpacity;
    gl_Position = uProj * uView * vec4(vWorld, 1.0);
}
)";

const char* kSmokeFrag = R"(
#version 330 core
in vec3 vWorld;
in vec2 vCorner;
in vec2 vUV;
in vec4 vTintOpacity;
out vec4 FragColor;
uniform mat4 uView;
uniform sampler2D uNoise;
uniform vec3 uCam;
uniform int uLightCount;
uniform vec3 uLightPos[8];
uniform vec3 uLightColor[8];

void main() {
    float r2 = dot(vCorner, vCorner);
    if (r2 >= 1.0) discard;
    float n1 = texture(uNoise, vUV).r;
    float n2 = texture(uNoise, vUV * 2.15 + vec2(0.37, 0.61)).r;
    float fbm = n1 * 0.68 + n2 * 0.32;
    float radial = 1.0 - smoothstep(0.05, 1.0, r2);
    float cloud = smoothstep(0.14, 0.68, fbm * (0.48 + 0.95 * radial)) * radial;
    float alpha = clamp(cloud * vTintOpacity.a, 0.0, 0.92);
    if (alpha < 0.002) discard;

    // Perturb spherical billboard normal with FBM detail for billowy volume relief.
    vec2 nGrad = vec2(dFdx(fbm), dFdy(fbm)) * 18.0;
    vec3 localN = normalize(vec3(vCorner * 0.9 + clamp(nGrad, -0.45, 0.45),
                                 sqrt(max(0.02, 1.0 - r2))));
    vec3 N = transpose(mat3(uView)) * localN;
    vec3 V = normalize(uCam - vWorld);

    // Self-shadowing approximation: thicker core absorbs slightly more, edges catch silver lining.
    float thickness = clamp(cloud * 1.15, 0.0, 1.0);
    float edgeTrans = pow(1.0 - thickness, 1.6);

    vec3 light = vec3(0.0);
    for (int i = 0; i < uLightCount; ++i) {
        vec3 delta = uLightPos[i] - vWorld;
        float d2 = dot(delta, delta);
        vec3 L = delta * inversesqrt(max(0.001, d2));
        float wrap = max(0.0, (dot(N, L) + 0.65) / 1.65);
        float forward = pow(max(0.0, dot(-L, V)), 4.0);
        float scatter = 0.14 + wrap * (0.72 + 0.45 * thickness) +
                        forward * (0.55 + 0.85 * edgeTrans + 0.35 * r2);
        light += uLightColor[i] * scatter / (26.0 + 0.45 * d2);
    }
    // Compress all channels together to preserve vivid firework hue below bloom onset.
    float peak = max(light.r, max(light.g, light.b));
    vec3 ambient = mix(vec3(0.026, 0.034, 0.052), vec3(0.048, 0.058, 0.084), 0.35 + 0.65 * (1.0 - thickness));
    vec3 color = ambient + light / (1.0 + 1.15 * peak);
    FragColor = vec4(color * vTintOpacity.rgb, alpha);
}
)";

const char* kParticleVert = R"(
#version 330 core
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec3 aPos;
layout(location = 2) in vec3 aVelocity;
layout(location = 3) in vec3 aColor;
layout(location = 4) in float aSize;
layout(location = 5) in float aLife;
layout(location = 6) in float aPhase;
out vec3 vColor;
out vec2 vUV;
out float vLife;
out float vPhase;
uniform mat4 uView;
uniform mat4 uProj;

void main() {
    vec3 viewPos = (uView * vec4(aPos, 1.0)).xyz;
    vec3 viewVel = (uView * vec4(aVelocity, 0.0)).xyz;
    float size = aSize * (0.35 + 0.65 * aLife);

    vec2 dir = viewVel.xy;
    float speed = length(dir);
    dir = speed > 1e-4 ? dir / speed : vec2(0.0, 1.0);
    vec2 perpendicular = vec2(-dir.y, dir.x);
    float stretch = min(speed * 0.018, size * 3.0);

    viewPos.xy += perpendicular * aCorner.x * size + dir * aCorner.y * (size + stretch);
    gl_Position = uProj * vec4(viewPos, 1.0);
    vColor = aColor;
    vUV = aCorner;
    vLife = aLife;
    vPhase = aPhase;
}
)";

const char* kParticleFrag = R"(
#version 330 core
in vec3 vColor;
in vec2 vUV;
in float vLife;
in float vPhase;
out vec4 FragColor;
uniform float uTime;

void main() {
    float d2 = dot(vUV, vUV);
    if (d2 > 1.0) discard;
    float alpha = exp(-d2 * 9.0) + 0.25 * exp(-d2 * 2.5);
    alpha *= smoothstep(0.0, 0.08, vLife);
    alpha *= 0.75 + 0.25 * sin(uTime * 40.0 + vPhase);
    FragColor = vec4(vColor * alpha, 1.0);
}
)";

const char* kBrightFrag = R"(
#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uScene;
void main() {
    vec3 c = texture(uScene, vUV).rgb;
    float brightness = max(c.r, max(c.g, c.b));
    FragColor = vec4(c * smoothstep(0.7, 1.5, brightness), 1.0);
}
)";

const char* kBlurFrag = R"(
#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uTex;
uniform vec2 uDir;
void main() {
    vec3 sum = texture(uTex, vUV).rgb * 0.227027;
    sum += texture(uTex, vUV + uDir * 1.384615).rgb * 0.316216;
    sum += texture(uTex, vUV - uDir * 1.384615).rgb * 0.316216;
    sum += texture(uTex, vUV + uDir * 3.230769).rgb * 0.070270;
    sum += texture(uTex, vUV - uDir * 3.230769).rgb * 0.070270;
    FragColor = vec4(sum, 1.0);
}
)";

const char* kCompositeFrag = R"(
#version 330 core
in vec2 vUV;
out vec4 FragColor;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform sampler2D uNoise;
uniform float uTime;
uniform mat4 uMirror;

vec3 aces(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec4 scene = texture(uScene, vUV);
    vec3 color = scene.rgb + texture(uBloom, vUV).rgb * 1.1;
    // Reproject the far bank across y=0. Only the water receives this reflection.
    if (scene.a < 1.0) {
        vec4 p = uMirror * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
        vec2 uv = 0.5 + 0.5 * p.xy / max(p.w, 0.001);
        vec2 wave = vUV * vec2(2.4, 19.0) + uTime * vec2(0.025, 0.055);
        float n = texture(uNoise, wave).r + 0.5 * texture(uNoise, wave * 2.5 - uTime * 0.18).r - 0.75;
        uv += vec2(0.006, 0.050) * n;
        vec2 edge = min(uv, 1.0 - uv);
        float fade = smoothstep(0.0, 0.04, min(edge.x, edge.y));
        vec3 image = texture(uScene, uv).rgb + texture(uBloom, uv).rgb;
        color += image * (0.30 + 0.23 * n) * (1.0 - scene.a) * fade;
    }
    color = aces(color * 1.25);
    color = pow(color, vec3(1.0 / 2.2));
    FragColor = vec4(color, 1.0);
}
)";

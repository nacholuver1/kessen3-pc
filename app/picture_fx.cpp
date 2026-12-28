// One fragment shader on the window's draw of the game picture (see picture_fx.h).
//
// The window shows frames read back from the GS, never the GS's own present pass, so PCSX2's TVShader setting would
// change nothing here. The TV looks below are PCSX2's (bin/resources/shaders/dx11/present.fx, GPL-3.0+; the CRT look
// is Timothy Lottes' public-domain shader as PCSX2 carries it) rewritten in GLSL, and the colour controls are the sum
// of its shadeboost.fx (GPL-3.0+) without the gamma step.
#include "picture_fx.h"

#include "raylib.h"

#include <algorithm>
#include <cstdio>

namespace kessen2
{
    namespace
    {
        const char *const kFragment = R"GLSL(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
out vec4 finalColor;

uniform vec2 texSize;   // the texture's pixels
uniform vec4 mapping;   // uv = mapping.xy + position in the picture (0..1) * mapping.zw
uniform vec2 boxPx;     // the picture's size in screen pixels
uniform vec3 boost;     // brightness, contrast, saturation; 1 = unchanged
uniform float lines;    // game lines in the picture
uniform int tvLook;     // 0 off, 1 scanlines, 2 diagonal, 3 triangular, 4 wave, 5 CRT
uniform int scaling;    // 0 smooth, 1 sharp, 2 pixels

vec3 adjust(vec3 c)
{
    if (boost == vec3(1.0))
        return c;
    vec3 b = c * boost.x;
    float grey = dot(b, vec3(0.2125, 0.7154, 0.0721));
    vec3 s = mix(vec3(grey), b, boost.z);
    return clamp(mix(vec3(0.5), s, boost.y), 0.0, 1.0);
}

vec2 scaled(vec2 uv)
{
    if (scaling == 0)
        return uv;
    vec2 texel = uv * texSize;
    if (scaling == 2)
        return (floor(texel) + 0.5) / texSize;
    // Sharp: square pixels up to the last whole factor, smooth only across the seam between two of them.
    vec2 k = max(floor(boxPx / (texSize * abs(mapping.zw))), vec2(1.0));
    vec2 region = 0.5 - 0.5 / k;
    vec2 centre = fract(texel) - 0.5;
    vec2 f = (centre - clamp(centre, -region, region)) * k + 0.5;
    return (floor(texel) + f) / texSize;
}

vec3 picture(vec2 uv) { return adjust(texture(texture0, scaled(uv)).rgb); }

// ---- CRT (Lottes) ----
// The tube's dots are the game's picture, 640 by its lines, whatever the window: samples and weights use this one grid.
vec2 grid() { return vec2(640.0, lines); }
vec3 toLinear(vec3 c)
{
    return mix(c / 12.92, pow((abs(c) + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}
vec3 toSrgb(vec3 c)
{
    return mix(c * 12.92, 1.055 * pow(abs(c), vec3(0.41666)) - 0.055, step(vec3(0.0031308), c));
}
vec3 fetch(vec2 pos, vec2 off)
{
    pos = (floor(pos * grid() + off) + 0.5) / grid();
    if (max(abs(pos.x - 0.5), abs(pos.y - 0.5)) > 0.5)
        return vec3(0.0);
    return toLinear(adjust(textureLod(texture0, scaled(mapping.xy + pos * mapping.zw), 0.0).rgb));
}
vec2 dist(vec2 pos)
{
    pos *= grid();
    return -((pos - floor(pos)) - vec2(0.5));
}
float gaus(float p, float s) { return exp2(s * p * p); }
vec3 horz(vec2 pos, float off, int reach, float s)
{
    float d = dist(pos).x;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int i = -reach; i <= reach; ++i)
    {
        float w = gaus(d + float(i), s);
        sum += fetch(pos, vec2(float(i), off)) * w;
        total += w;
    }
    return sum / total;
}
float scanWeight(vec2 pos, float off, float s) { return gaus(dist(pos).y + off, s); }
vec3 crt(vec2 pos, vec2 pix)
{
    vec3 c = horz(pos, -1.0, 1, -3.0) * scanWeight(pos, -1.0, -8.0) + horz(pos, 0.0, 2, -3.0) * scanWeight(pos, 0.0, -8.0) +
             horz(pos, 1.0, 1, -3.0) * scanWeight(pos, 1.0, -8.0);
    vec3 bloom = horz(pos, -2.0, 2, -3.0) * scanWeight(pos, -2.0, -2.0) + horz(pos, -1.0, 3, -1.5) * scanWeight(pos, -1.0, -2.0) +
                 horz(pos, 0.0, 3, -1.5) * scanWeight(pos, 0.0, -2.0) + horz(pos, 1.0, 3, -1.5) * scanWeight(pos, 1.0, -2.0) +
                 horz(pos, 2.0, 2, -3.0) * scanWeight(pos, 2.0, -2.0);
    c += bloom * 0.15;
    // VGA style shadow mask
    vec2 m = floor((pix + 0.5) * vec2(1.0, 0.5));
    float x = fract((m.x + m.y * 3.0) / 6.0);
    vec3 mask = vec3(0.5);
    if (x < 0.333)
        mask.r = 1.5;
    else if (x < 0.666)
        mask.g = 1.5;
    else
        mask.b = 1.5;
    return toSrgb(c * mask);
}

void main()
{
    vec2 pos = (fragTexCoord - mapping.xy) / mapping.zw;
    ivec2 pix = ivec2(floor(pos * boxPx));
    vec3 c;
    if (tvLook == 5)
        c = crt(pos, vec2(pix));
    else if (tvLook == 4)
    {
        float row = (floor(fragTexCoord.y * texSize.y) + 0.5) / texSize.y;
        c = (0.9 - 0.4 * cos(6.28318530718 * pos.y * lines)) * picture(vec2(fragTexCoord.x, row));
    }
    else
    {
        c = picture(fragTexCoord);
        if (tvLook == 1)
        {
            c *= (pix.y & 1) == 0 ? 1.0 : 0.5;
        }
        else if (tvLook == 2 || tvLook == 3)
        {
            int i = tvLook == 2 ? (pix.x + pix.y % 3) % 3 : ((pix.x + ((pix.y >> 1) & 1) * 3) >> 1) % 3;
            c *= vec3(i == 0 ? 1.0 : 0.5, i == 1 ? 1.0 : 0.5, i == 2 ? 1.0 : 0.5);
        }
    }
    finalColor = vec4(clamp(c, 0.0, 1.0), 1.0) * colDiffuse * fragColor;
}
)GLSL";

        Shader g_shader{};
        bool g_active = false;
        int g_look = 0, g_scaling = 0;
        float g_boost[3] = {1.0f, 1.0f, 1.0f};
        float g_lines = 448.0f; // game lines the last whole-picture draw showed: a copy over part of it keeps them
        int g_locTexSize = -1, g_locMapping = -1, g_locBox = -1, g_locBoost = -1, g_locLines = -1, g_locLook = -1,
            g_locScaling = -1;

        int lookIndex(const std::string &v)
        {
            return v == "scanlines" ? 1 : v == "diagonal" ? 2 : v == "triangular" ? 3 : v == "wave" ? 4 : v == "crt" ? 5 : 0;
        }
    }

    bool pictureFxInit(const PictureFx &fx)
    {
        pictureFxShutdown();
        g_look = lookIndex(fx.tvLook);
        g_scaling = fx.scaling == "sharp" ? 1 : fx.scaling == "pixels" ? 2 : 0;
        // Never a black picture: a white pixel comes out as 0.5 + (brightness - 0.5) * contrast, held at 0.2 or more.
        g_boost[1] = std::max(fx.contrast / 50.0f, 0.2f);
        g_boost[0] = std::max({fx.brightness / 50.0f, 0.2f, 0.5f - 0.3f / g_boost[1]});
        g_boost[2] = fx.saturation / 50.0f;
        if (!g_look && !g_scaling && fx.brightness == 50 && fx.contrast == 50 && fx.saturation == 50)
            return false;
        g_shader = LoadShaderFromMemory(nullptr, kFragment);
        g_locTexSize = GetShaderLocation(g_shader, "texSize");
        g_locMapping = GetShaderLocation(g_shader, "mapping");
        g_locBox = GetShaderLocation(g_shader, "boxPx");
        g_locBoost = GetShaderLocation(g_shader, "boost");
        g_locLines = GetShaderLocation(g_shader, "lines");
        g_locLook = GetShaderLocation(g_shader, "tvLook");
        g_locScaling = GetShaderLocation(g_shader, "scaling");
        // raylib hands back its plain shader when a build fails: that one has none of these.
        if (g_locMapping < 0)
        {
            std::fprintf(stderr, "[picture] the picture options' shader did not build: the picture is shown unchanged\n");
            return false;
        }
        g_active = true;
        std::fprintf(stderr, "[picture] tv_look=%s scaling=%s brightness=%d contrast=%d saturation=%d\n", fx.tvLook.c_str(),
                     fx.scaling.c_str(), fx.brightness, fx.contrast, fx.saturation);
        return true;
    }

    bool pictureFxActive() { return g_active; }

    void pictureFxBegin(int texW, int texH, const float *src4, const float *dst4, const float *box4, bool overlay)
    {
        if (!g_active || texW <= 0 || texH <= 0 || dst4[2] <= 0.0f || dst4[3] <= 0.0f || box4[2] <= 0.0f || box4[3] <= 0.0f)
            return;
        const float texSize[2] = {float(texW), float(texH)};
        // Texture coordinates per screen pixel, then the picture box's corner and size in texture coordinates.
        const float kx = src4[2] / dst4[2] / texW, ky = src4[3] / dst4[3] / texH;
        const float mapping[4] = {src4[0] / texW + (box4[0] - dst4[0]) * kx, src4[1] / texH + (box4[1] - dst4[1]) * ky,
                                  box4[2] * kx, box4[3] * ky};
        const float dpiX = GetScreenWidth() > 0 ? float(GetRenderWidth()) / GetScreenWidth() : 1.0f;
        const float dpiY = GetScreenHeight() > 0 ? float(GetRenderHeight()) / GetScreenHeight() : 1.0f;
        const float boxPx[2] = {box4[2] * dpiX, box4[3] * dpiY};
        // The game draws 448 lines; a zoomed movie shows fewer. Taken from the whole-picture draw only, so that the
        // sharper movie's own texture (another height) does not change the pattern's pitch.
        if (!overlay)
            g_lines = 448.0f * mapping[3];
        SetShaderValue(g_shader, g_locTexSize, texSize, SHADER_UNIFORM_VEC2);
        SetShaderValue(g_shader, g_locMapping, mapping, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_shader, g_locBox, boxPx, SHADER_UNIFORM_VEC2);
        SetShaderValue(g_shader, g_locBoost, g_boost, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_shader, g_locLines, &g_lines, SHADER_UNIFORM_FLOAT);
        SetShaderValue(g_shader, g_locLook, &g_look, SHADER_UNIFORM_INT);
        SetShaderValue(g_shader, g_locScaling, &g_scaling, SHADER_UNIFORM_INT);
        BeginShaderMode(g_shader);
    }

    void pictureFxEnd()
    {
        if (g_active)
            EndShaderMode();
    }

    void pictureFxShutdown()
    {
        // With the context gone there is nothing to free on the card; raylib's list of locations is then left to exit.
        if (g_active && IsWindowReady())
            UnloadShader(g_shader);
        g_shader = {};
        g_active = false;
    }
}

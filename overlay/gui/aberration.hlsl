// The screen pass: the game's own frame redrawn over itself, under F.A.P.S's windows, for its screen effects (a pack's
// Effects row and other mods'). From Kliffhanger's pass for `effect aberration`, `effect saturation`, `effect exposure`
// and `effect temperature`, grown to fades, flashes, tints, hue, contrast, blur, focus, vignette and film bars.
//
// Aberration samples red a little outward and blue a little inward from the centre, so colours fringe more towards
// the edges, as through a real lens. Blur and focus average the frame over a disc, the focus leaving a circle around
// a point sharp. Grading then works in linear light with 1.0 the game's white: the frame is decoded from the back
// buffer's encoding (sRGB, scRGB or HDR10 PQ), graded, faded and encoded again.
//
// Compiled into aberration_shaders.h with the Windows SDK's fxc:
//   fxc /nologo /T vs_5_0 /E vs /Vn g_aberrationVS /Fh vs.h aberration.hlsl
//   fxc /nologo /T ps_5_0 /E ps /Vn g_aberrationPS /Fh ps.h aberration.hlsl

cbuffer Params : register(b0)
{
    float strength;    // how far red and blue move at the corners, as a share of the screen
    float mode;        // 0 sRGB, 1 scRGB (linear, 1.0 = 80 nits), 2 HDR10 (PQ, Rec.2020)
    float paperWhite;  // nits of the game's white, for scRGB and HDR10
    float saturation;  // 1 as is, 0 grey, 2 twice as vivid
    float3 gain;       // per-channel gains for warmth
    float exposure;    // multiplier, 2 to the stops
    float contrast;    // 1 as is, about mid grey
    float hue;         // radians the colours turn about grey
    float vignette;    // 0 none, 1 dark corners
    float bars;        // share of the screen's height each film bar covers
    float3 fadeColour; // linear Rec.709, 1 = the game's white
    float fadeAmount;  // 0 to 1
    float3 tintColour; // linear Rec.709, its luminance 1
    float tintAmount;  // 0 to 1
    float blur;        // the whole picture: the disc's radius, as a share of the screen's height
    float focusBlur;   // away from the focus
    float2 focus;      // where the focus is on the screen, 0 to 1
    float focusRadius; // sharp within this, as a share of the screen's height
    float focusFeather;// then blurring over this much more
    float aspect;      // width over height
    float grading;     // 1 when any grading, fading or bars are on
};

Texture2D frame : register(t0);
SamplerState linearClamp : register(s0);

struct Interpolants
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// One triangle that covers the screen.
Interpolants vs(uint id : SV_VertexID)
{
    Interpolants output;
    const float2 uv = float2((id << 1) & 2, id & 2);
    output.position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    output.uv = uv;
    return output;
}

static const float pqM1 = 0.1593017578125, pqM2 = 78.84375;
static const float pqC1 = 0.8359375, pqC2 = 18.8515625, pqC3 = 18.6875;

float3 fromPq(float3 encoded)  // to linear, 1.0 = 10000 nits
{
    const float3 p = pow(saturate(encoded), 1.0 / pqM2);
    return pow(max(p - pqC1, 0.0) / (pqC2 - pqC3 * p), 1.0 / pqM1);
}

float3 toPq(float3 light)
{
    const float3 p = pow(saturate(light), pqM1);
    return pow((pqC1 + pqC2 * p) / (1.0 + pqC3 * p), pqM2);
}

float3 fromSrgb(float3 c)
{
    c = saturate(c);
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

float3 toSrgb(float3 c)
{
    c = saturate(c);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

// The back buffer's value as light, 1.0 the game's white, and back.
float3 decode(float3 c)
{
    if (mode > 1.5) return fromPq(c) * (10000.0 / paperWhite);
    if (mode > 0.5) return c * (80.0 / paperWhite);
    return fromSrgb(c);
}

float3 encode(float3 light)
{
    if (mode > 1.5) return toPq(max(light, 0.0) * (paperWhite / 10000.0));
    if (mode > 0.5) return light * (paperWhite / 80.0);
    return toSrgb(light);
}

// Rec.709 colours into the working primaries (Rec.2020 for HDR10).
float3 primaries(float3 c)
{
    if (mode < 1.5) return c;
    return float3(dot(c, float3(0.6274, 0.3293, 0.0433)), dot(c, float3(0.0691, 0.9195, 0.0114)),
                  dot(c, float3(0.0164, 0.0880, 0.8956)));
}

float3 lumaWeights()
{
    return mode > 1.5 ? float3(0.2627, 0.6780, 0.0593) : float3(0.2126, 0.7152, 0.0722);
}

// The frame's light at `uv`, averaged over a disc `radius` of the screen's height across when it is blurred.
static const int taps = 32;
float3 lightAt(float2 uv, float radius)
{
    float3 light = 0.0;
    if (radius < 0.0004)
    {
        light = decode(frame.SampleLevel(linearClamp, uv, 0).rgb);
    }
    else
    {
        [loop] for (int i = 0; i < taps; ++i)
        {
            const float r = sqrt((i + 0.5) / taps) * radius;
            const float a = i * 2.39996323;  // the golden angle: taps spread evenly over the disc
            light += decode(frame.SampleLevel(linearClamp, uv + float2(cos(a) / aspect, sin(a)) * r, 0).rgb);
        }
        light /= taps;
    }
    return light;
}

float3 grade(float3 light, float2 uv)
{
    const float3 weights = lumaWeights();
    light *= exposure * gain;
    if (abs(contrast - 1.0) > 0.001) light = 0.18 * pow(max(light, 0.0) / 0.18, contrast);
    float luma = dot(light, weights);
    light = max(lerp(float3(luma, luma, luma), light, saturation), 0.0);
    if (abs(hue) > 0.0001)
    {
        // Turned about the grey line, as a hue wheel turns.
        const float3 k = float3(0.57735, 0.57735, 0.57735);
        const float c = cos(hue), s = sin(hue);
        light = max(light * c + cross(k, light) * s + k * dot(k, light) * (1.0 - c), 0.0);
    }
    if (tintAmount > 0.0)
    {
        luma = dot(light, weights);
        const float3 tint = primaries(tintColour);
        light = lerp(light, luma * tint / max(dot(tint, weights), 0.0001), tintAmount);
    }
    if (vignette > 0.0)
    {
        const float d = length((uv - 0.5) * float2(aspect, 1.0)) / (0.5 * sqrt(aspect * aspect + 1.0));
        light *= 1.0 - vignette * smoothstep(0.35, 1.0, d);
    }
    if (fadeAmount > 0.0) light = lerp(light, primaries(fadeColour), fadeAmount);
    if (bars > 0.0 && (uv.y < bars || uv.y > 1.0 - bars)) light = 0.0;
    return light;
}

float4 ps(Interpolants input) : SV_Target
{
    const float2 uv = input.uv;
    const float4 centre = frame.Sample(linearClamp, uv);
    float radius = blur;
    if (focusBlur > 0.0)
    {
        const float away = length((uv - focus) * float2(aspect, 1.0));
        radius += focusBlur * smoothstep(focusRadius, focusRadius + max(focusFeather, 0.001), away);
    }
    float3 light;
    if (strength > 0.0)
    {
        const float2 offset = (uv - 0.5) * strength;
        light = float3(lightAt(uv + offset, radius).r, lightAt(uv, radius).g, lightAt(uv - offset, radius).b);
    }
    else
    {
        light = lightAt(uv, radius);
    }
    if (grading > 0.5) light = grade(light, uv);
    return float4(encode(light), centre.a);
}

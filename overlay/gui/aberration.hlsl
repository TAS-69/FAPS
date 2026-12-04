// Kliffhanger's screen pass, for `effect aberration`, `effect saturation`,
// `effect exposure` and `effect temperature`: the game's own frame redrawn
// over itself, under the dialogue.
//
// Aberration samples red a little outward and blue a little inward from the
// centre, so colours fringe more towards the edges, as through a real lens.
// Grading then works in linear light: the frame is decoded from the back
// buffer's encoding (sRGB, scRGB or HDR10 PQ), its exposure multiplied, its
// colour temperature shifted by per-channel gains, and its saturation pulled
// towards or away from its own luminance, then encoded again.
//
// Compiled into aberration_shaders.h with the Windows SDK's fxc:
//   fxc /nologo /T vs_5_0 /E vs /Vn g_aberrationVS /Fh vs.h aberration.hlsl
//   fxc /nologo /T ps_5_0 /E ps /Vn g_aberrationPS /Fh ps.h aberration.hlsl

cbuffer Params : register(b0)
{
    float strength;    // how far red and blue move at the corners, as a share of the screen
    float mode;        // 0 sRGB, 1 scRGB (linear, 1.0 = 80 nits), 2 HDR10 (PQ, Rec.2020)
    float paperWhite;  // nits of SDR white, for HDR10
    float saturation;  // 1 as is, 0 grey, 2 twice as vivid
    float3 gain;       // per-channel gains for the colour temperature
    float exposure;    // multiplier, 2 to the stops
    float grading;     // 1 when any grading is on
    float3 unused;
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

float3 grade(float3 colour)
{
    float3 light;
    float3 weights;
    if (mode > 1.5)
    {
        light = fromPq(colour) * (10000.0 / paperWhite);
        weights = float3(0.2627, 0.6780, 0.0593);  // Rec.2020
    }
    else if (mode > 0.5)
    {
        light = colour;
        weights = float3(0.2126, 0.7152, 0.0722);  // Rec.709
    }
    else
    {
        light = fromSrgb(colour);
        weights = float3(0.2126, 0.7152, 0.0722);
    }
    light *= exposure * gain;
    const float luma = dot(light, weights);
    light = max(lerp(float3(luma, luma, luma), light, saturation), 0.0);
    if (mode > 1.5) return toPq(light * (paperWhite / 10000.0));
    if (mode > 0.5) return light;
    return toSrgb(light);
}

float4 ps(Interpolants input) : SV_Target
{
    const float2 offset = (input.uv - 0.5) * strength;
    const float4 centre = frame.Sample(linearClamp, input.uv);
    float3 colour = centre.rgb;
    if (strength > 0.0)
    {
        colour.r = frame.Sample(linearClamp, input.uv + offset).r;
        colour.b = frame.Sample(linearClamp, input.uv - offset).b;
    }
    if (grading > 0.5) colour = grade(colour);
    return float4(colour, centre.a);
}

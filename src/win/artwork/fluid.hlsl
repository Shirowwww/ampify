// The picture of `content: fluid`: folds in one of three styles shaded from the two dyes of theme::FluidField, coloured by the artwork in
// linear light, then blurred when asked. Compiled by fxc at build time (CMakeLists.txt), drawn by fluid_painter.cpp.

Texture2D<float2> Dyes : register(t0);
SamplerState Smooth : register(s0);

cbuffer Look : register(b0) {
    float4 Palette[144];  // the artwork as a wash of Side x Side colours, row by row
    float4 Crest;         // its lightest colour, along the ridges
    float4 Field;         // width, height, 1 / width, 1 / height
    float Style;          // theme::FluidStyle
    float Density;        // folds for one unit of dye, 1 as usual
    float Relief;         // light and shade of the folds, 1 as usual
    float Unused;
};

struct Pixel {
    float4 at : SV_Position;
    float2 uv : TEXCOORD0;
};

// One triangle over the whole target, without a vertex buffer.
Pixel Cover(uint id : SV_VertexID) {
    Pixel pixel;
    pixel.uv = float2((id << 1) & 2, id & 2);
    pixel.at = float4(pixel.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return pixel;
}

// Cubic B-spline in four reads: plain filtering shows the cells of the small field as diamonds along the folds.
float2 Read(float2 cell) {
    float2 base = floor(cell - 0.5) + 0.5;
    float2 f = cell - base;
    float2 g = 1 - f;
    float2 w0 = g * g * g / 6;
    float2 w1 = (4 - 3 * f * f * (2 - f)) / 6;
    float2 w3 = f * f * f / 6;
    float2 w2 = 1 - w0 - w1 - w3;
    float2 low = w0 + w1;
    float2 high = w2 + w3;
    float2 a = (base - 1 + w1 / low) * Field.zw;
    float2 b = (base + 1 + w3 / high) * Field.zw;
    return low.y * (low.x * Dyes.SampleLevel(Smooth, a, 0) + high.x * Dyes.SampleLevel(Smooth, float2(b.x, a.y), 0)) +
           high.y * (low.x * Dyes.SampleLevel(Smooth, float2(a.x, b.y), 0) + high.x * Dyes.SampleLevel(Smooth, b, 0));
}

// Half a step of noise: dark gradients show their steps otherwise.
float Grain(float2 at) {
    return (frac(52.9829189 * frac(dot(at, float2(0.06711056, 0.00583715)))) - 0.5) / 255;
}

// The colour of the artwork at this place of its wash, from 0 to 1 each way.
float3 Colour(float2 place) {
    static const int Side = 12;
    float2 cell = saturate(place) * (Side - 1);
    int2 first = min(int2(cell), Side - 2);
    float2 share = smoothstep(0, 1, cell - first);
    int corner = first.y * Side + first.x;
    float3 top = lerp(Palette[corner].rgb, Palette[corner + 1].rgb, share.x);
    float3 bottom = lerp(Palette[corner + Side].rgb, Palette[corner + Side + 1].rgb, share.x);
    return lerp(top, bottom, share.y);
}

// The dyes seldom reach their ends: spread over the whole artwork. Narrower folds go through its colours several times,
// there and back.
float3 Dyed(float dye, float ink) {
    float2 place = saturate(float2((dye - 0.12) / 0.78, (ink - 0.10) / 0.75));
    place = (place - 0.5) * lerp(1, Density, 0.8) + 0.5;
    return Colour(1 - abs(1 - 2 * frac(place / 2)));
}

struct Fold {
    float dye, ink;    // the two dyes here
    float dyeSteep, inkSteep;  // how fast they change
    float sheen;       // 0 to 1, how much the fold faces the light
};

// The lightest colour of the artwork where the light catches an edge.
float3 Lit(float3 light, float amount) { return lerp(light, Crest.rgb, saturate(amount * Relief)); }

// Broad ribbons: ridges along the level lines of the dye, wider where it changes fast, so no line breaks into dots.
float3 SilkFolds(Fold at) {
    float along = 2.35 * Density, across = 0.18 * Density;
    float fold = frac(at.dye * along + across * at.ink);
    float steep = at.dyeSteep * along + at.inkSteep * across;
    float ridge = 1 - smoothstep(0.015, 0.16 + clamp(steep * 0.28, 0.025, 0.11), min(fold, 1 - fold));
    float trough = smoothstep(0.32, 0.72, fold) * (1 - smoothstep(0.72, 0.95, fold));
    float3 light = Lit(Dyed(at.dye, at.ink), 0.38 * ridge * (0.3 + 0.7 * at.sheen));
    return light * min(1, 0.94 - Relief * (0.16 * trough - 0.25 * (at.sheen - 0.5)));
}

// Marbled paper: flat bands of colour with a glossy line between them.
float3 ContourFolds(Fold at) {
    float along = 4.7 * Density, across = 0.42 * Density;
    float place = at.dye * along + across * at.ink;
    float edge = clamp((at.dyeSteep * along + at.inkSteep * across) * 0.32, 0.07, 0.3);
    float fold = frac(place);
    float band = floor(place) - 0.5 + smoothstep(0, 2 * edge, fold);
    float3 light = Dyed((band + 0.5 - across * at.ink) / along, at.ink);
    float gloss = 1 - smoothstep(edge * 0.4, edge * 1.6, abs(fold - edge));
    float below = smoothstep(edge * 2, 0.45, fold) * (1 - smoothstep(0.45, 1, fold));
    light = Lit(light, 0.6 * gloss * (0.25 + 0.75 * at.sheen));
    return light * min(1, 0.95 - Relief * (0.14 * (1 - below) * (1 - gloss) - 0.2 * (at.sheen - 0.5)));
}

// Clouds of light: broad lobes that follow the second dye, another shape through the same flow, with a glow on their skin.
float3 BloomFolds(Fold at) {
    float skin = 0.28 * at.dye + 0.72 * at.ink;
    float place = (skin - 0.5) * 2.1 * Density;
    float glow = 0.5 + 0.5 * cos(6.2831853 * place);
    float3 light = Dyed(at.dye, skin);
    light = Lit(light, 0.42 * glow * glow * glow * (0.5 + 0.5 * at.sheen));
    return light * min(1, 1 - 0.3 * Relief * (1 - glow) * (1 - 0.6 * at.sheen));
}

float4 Folds(Pixel pixel) : SV_Target {
    float2 cell = pixel.uv * Field.xy;
    float2 here = Read(cell);
    float2 right = Read(cell + float2(1, 0)) - Read(cell - float2(1, 0));
    float2 down = Read(cell + float2(0, 1)) - Read(cell - float2(0, 1));

    // The dye as a height: folds facing the light catch it.
    float2 slope = float2(right.x, down.x) * Field.xy / float2(10, 7);
    Fold at;
    at.dye = here.x;
    at.ink = here.y;
    at.dyeSteep = abs(right.x) + abs(down.x);
    at.inkSteep = abs(right.y) + abs(down.y);
    at.sheen = saturate(0.5 + dot(slope, float2(-0.28, 0.42)) / (1 + dot(slope, slope)));

    float3 light = Style < 0.5 ? SilkFolds(at) : Style < 1.5 ? ContourFolds(at) : BloomFolds(at);
    float3 shown = light <= 0.0031308 ? 12.92 * light : 1.055 * pow(abs(light), 1 / 2.4) - 0.055;
    return float4(shown + Grain(pixel.at.xy), 1);
}

Texture2D<float4> Picture : register(t0);

cbuffer Spread : register(b1) {
    float2 Step;  // from one read to the next, along the row or the column
};

// One direction of a Gaussian blur: the reads reach three deviations on each side.
float4 Blur(Pixel pixel) : SV_Target {
    static const int Steps = 16;
    float3 sum = 0;
    float weights = 0;
    [loop] for (int i = -Steps; i <= Steps; i++) {
        float far = 3.0 * i / Steps;
        float weight = exp(-0.5 * far * far);
        sum += weight * Picture.SampleLevel(Smooth, pixel.uv + i * Step, 0).rgb;
        weights += weight;
    }
    return float4(sum / weights + Grain(pixel.at.xy), 1);
}

// SPDX-License-Identifier: GPL-3.0-only
Texture2D<float4> Capture : register(t1);

// The pinned encoder works on nonnegative RGB. Retain the signed part of
// the capture in proportion to how much of its chroma survived composition.
// Projecting channel differences ignores neutral light. A grey replacement
// or a hue reversal must not pick up a tint from the old colour.
float3 SignedColour(int2 p, float3 resolved) {
    float3 rgb = Capture.Load(int3(p, 0)).rgb;
    if (all(rgb >= 0)) return resolved;
    float3 base = max(rgb, 0);
    if (all(resolved == base)) return rgb;
    float3 axis = base - base.gbr;
    float3 edit = resolved - resolved.gbr;
    // Bound gain near black and keep the result representable in FP16.
    float gain = clamp(dot(axis, edit) / max(dot(axis, axis), 1e-8), 0, 8);
    return max(resolved + gain * min(rgb, 0), -65504);
}

#pragma once

static inline float ScaleGUIMouseMotion(float motion, int extent, int window_extent)
{
    return motion * (float)extent / (float)window_extent;
}

/* GUI pixels a stick moves the pointer in ms milliseconds: 180 a second at the
   rim, falling off with the square so that single pixels stay reachable. */
static inline float StickGUIMouseMotion(int axis, unsigned ms)
{
    float const dead = 8000.0f;
    float const push = ((float)(axis < 0 ? -axis : axis) - dead) / (32767.0f - dead);
    float motion;

    if (push <= 0.0f) {
        return 0.0f;
    }
    motion = push * push * 0.18f * (float)(ms < 50 ? ms : 50);
    return axis < 0 ? -motion : motion;
}

static inline int AccumulateGUIMouseMotion(float motion, float* fraction)
{
    int whole;

    *fraction += motion;
    whole = (int)*fraction;
    *fraction -= (float)whole;
    return whole;
}

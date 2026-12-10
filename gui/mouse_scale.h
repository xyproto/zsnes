#pragma once

static inline float ScaleGUIMouseMotion(float motion, int extent, int window_extent)
{
    return motion * (float)extent / (float)window_extent;
}

static inline int AccumulateGUIMouseMotion(float motion, float* fraction)
{
    int whole;

    *fraction += motion;
    whole = (int)*fraction;
    *fraction -= (float)whole;
    return whole;
}

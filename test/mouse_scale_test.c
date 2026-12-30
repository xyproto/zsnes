#include "../gui/mouse_scale.h"
#include "zstest.h"

static int move_many(int steps, float motion, int extent, int window_extent)
{
    float fraction = 0.0f;
    int total = 0;
    int i;

    for (i = 0; i < steps; i++) {
        total += AccumulateGUIMouseMotion(
            ScaleGUIMouseMotion(motion, extent, window_extent), &fraction);
    }
    return total;
}

int main(void)
{
    float fraction = 0.0f;

    ZT_SECTION("resolution-independent GUI motion");
    ZT_CHECK_INT(move_many(256, 1.0f, 256, 256), 256);
    ZT_CHECK_INT(move_many(512, 1.0f, 256, 512), 256);
    ZT_CHECK_INT(move_many(1024, 1.0f, 256, 1024), 256);
    ZT_CHECK_INT(move_many(640, 1.0f, 256, 640), 256);
    ZT_CHECK_INT(move_many(1920, 1.0f, 256, 1920), 256);
    ZT_CHECK_INT(move_many(448, 1.0f, 224, 448), 224);
    ZT_CHECK_INT(move_many(896, -1.0f, 224, 896), -224);
    ZT_CHECK_INT(move_many(8, 0.25f, 256, 512), 1);
    ZT_CHECK_INT(move_many(8, -0.25f, 256, 512), -1);

    ZT_SECTION("fractional and reversed motion");
    ZT_CHECK_INT(AccumulateGUIMouseMotion(0.75f, &fraction), 0);
    ZT_CHECK_INT(AccumulateGUIMouseMotion(-0.5f, &fraction), 0);
    ZT_CHECK_INT(AccumulateGUIMouseMotion(0.75f, &fraction), 1);
    ZT_CHECK_INT(AccumulateGUIMouseMotion(-1.5f, &fraction), -1);
    ZT_CHECK_INT(AccumulateGUIMouseMotion(-0.5f, &fraction), -1);

    ZT_SECTION("stick motion");
    ZT_CHECK(StickGUIMouseMotion(7000, 16) == 0.0f);
    ZT_CHECK(StickGUIMouseMotion(-7000, 16) == 0.0f);
    ZT_CHECK(StickGUIMouseMotion(32767, 16) > 2.8f && StickGUIMouseMotion(32767, 16) < 2.9f);
    ZT_CHECK(StickGUIMouseMotion(-32768, 16) < -2.8f);
    ZT_CHECK(StickGUIMouseMotion(16000, 16) < StickGUIMouseMotion(24000, 16));
    ZT_CHECK(StickGUIMouseMotion(32767, 5000) == StickGUIMouseMotion(32767, 50));
    ZT_RESULTS();
}

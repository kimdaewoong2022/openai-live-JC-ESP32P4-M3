// Bake three touch-selectable RGB565 light sculptures; no runtime floating-point rendering.
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
static inline double sq(double a)
{
    return a * a;
}
static double glow(double d, double w)
{
    return exp(-sq(d / w));
}
static double clip(double f)
{
    return f < 0 ? 0 : f > 1 ? 1 : f;
}
static const double palettes[3][3][3] = {
    {{0.26, 1, .91}, {.095, .52, 1}, {.38, .19, 1}},
    {{1, .77, .36}, {1, .23, .5}, {.48, .14, 1}},
    {{.87, 1, .52}, {.035, .94, .64}, {.012, .47, .82}},
};
static uint16_t pixel(int px, int py, int theme)
{
    double x = (px - 169.5) / 99.0, y = (py - 122.5) / 99.0, r = hypot(x, y);
    double a = atan2(y, x), d = r - 1.;
    double z = sqrt(fmax(0, 1 - r * r));
    double mix = clip(.52 + .49 * y + .16 * x + .12 * sin(4 * x - 2 * y));
    double contour = clip((1 - r) * 100 + 0.5);
    double light = .06 * glow(r, .92) + .34 * glow(d, .18) + .15 * glow(d, .44);
    light *= clip((1.235 - fabs(y)) * 6) * clip((1.68 - fabs(x)) * 4);
    light += contour * (.19 + .19 * (1 - z) + .52 * glow(d, .085));
    double tilt = .14 * cos(a * 3 + .5) + .65;
    double shine = .52 * glow(d + .012, .016) * tilt;
    double mist = 0, net = 0;
    // A luminous folded sheet wraps around the front of the sphere.
    if (r < 1.01) {
        double f = y - .28 * sin(x * 3.1 - .04) - .085 * sin(x * 6.2 + 1.3);
        double u = (f + .12 * z + .08 * sin(4 * y + 2 * x)) /
                   (.22 + .49 * (x + .43) * (x + .43) + .32 * (1 - z));
        double v = (y + .31 * sin(x * 2.9 - 1.0) + .15 * cos(y * 3 + x * 2)) /
                   (.15 + .38 * sq(x - .4) + .2 * (1 - z));
        double a1 = glow(u, .95), a2 = glow(v, .86);
        mist = .54 * a1 + .38 * a2 + .32 * glow(u + .44, .23);
        net = (.23 + .17 * sin(u * 2.2 + 1)) * a1 * pow(.5 + .5 * cos(39 * u), 3) +
              .26 * a2 * pow(.5 + .5 * cos(44 * v), 4);
        light += contour * (mist + net + .1 * cos(3 * y + 4 * x));
        shine += contour * (.50 * glow(u + .46, .085) + .38 * glow(v, .065) + .28 * net +
                            .36 * glow(x + .57, .31) * glow(y + .64, .27));
    }
    // Rings of particles and a faint dither keep gradients clean on a 16-bit panel.
    const double noise = (rand() / (double)RAND_MAX);
    if (noise > .98 && r < 1.17)
        shine += sq((noise - .98) * 50) * (.14 + .5 * glow(d, .12));
    double bg[3] = {8, 12, 22}, ch[3];
    for (int c = 0; c < 3; ++c) {
        double color = palettes[theme][0][c] * clip(1 - mix * 2) +
                       palettes[theme][1][c] * (1 - fabs(1 - 2 * mix)) +
                       palettes[theme][2][c] * clip(mix * 2 - 1);
        double val = bg[c] + (light * color + shine * (.50 + .50 * color)) * 232.;
        ch[c] = clip((val + (noise - .5) * 7 * clip(light * 6)) / 255.);
    }
    return ((int)round(ch[0] * 31) << 11) | ((int)round(ch[1] * 63) << 5) | (int)round(ch[2] * 31);
}
int main(void)
{
    srand(3);
    for (int t = 0; t < 3; t++)
        for (int y = 0; y < 246; y++)
            for (int x = 0; x < 340; x++) {
                uint16_t p = pixel(x, y, t);
                putchar(p & 255);
                putchar(p >> 8);
            }
    return ferror(stdout);
}

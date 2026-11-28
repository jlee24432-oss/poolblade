// Renders SCRAPCAT's artwork from scratch: worn metal panels, a knob film strip and an animated robot cat head.
// Everything here is procedural and original. usage: ScrapCatArt outputFolder [panels|knob|cat]
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <thread>
using namespace juce;

namespace
{
struct V3
{
    float x = 0, y = 0, z = 0;
    V3 operator+ (V3 o) const { return { x + o.x, y + o.y, z + o.z }; }
    V3 operator- (V3 o) const { return { x - o.x, y - o.y, z - o.z }; }
    V3 operator* (float k) const { return { x * k, y * k, z * k }; }
    V3 operator* (V3 o) const { return { x * o.x, y * o.y, z * o.z }; }
};
float dot (V3 a, V3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
float length (V3 a)
{
    return std::sqrt (dot (a, a));
}
V3 norm (V3 a)
{
    return a * (1 / std::max (1e-9f, length (a)));
}
V3 reflect (V3 d, V3 n)
{
    return d - n * (2 * dot (d, n));
}
V3 mix (V3 a, V3 b, float t)
{
    return a + (b - a) * t;
}
float sat (float x)
{
    return jlimit (0.0f, 1.0f, x);
}
float smooth (float a, float b, float x)
{
    const float t = sat ((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}

const V3 cyan { 0.05f, 0.85f, 1.0f }, magenta { 1.0f, 0.06f, 0.5f }, amber { 1.0f, 0.55f, 0.08f }, acid { 0.75f, 1.0f, 0.1f };

void parallel (int n, const std::function<void (int)>& f)
{
    std::atomic<int> next { 0 };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < std::max (1u, std::thread::hardware_concurrency()); ++t)
        pool.emplace_back (
            [&]
            {
                for (int i; (i = next++) < n;) f (i);
            });
    for (auto& t : pool) t.join();
}

// ---- noise
float hash (int x, int y, int s)
{
    uint32 h = (uint32) x * 374761393u + (uint32) y * 668265263u + (uint32) s * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffff) / 16777215.0f;
}
float noise (float x, float y, int s)
{
    const int xi = (int) std::floor (x), yi = (int) std::floor (y);
    const float fx = x - (float) xi, fy = y - (float) yi, u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    const float a = hash (xi, yi, s), b = hash (xi + 1, yi, s), c = hash (xi, yi + 1, s), d = hash (xi + 1, yi + 1, s);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
float fbm (float x, float y, int s, int octaves = 5)
{
    float sum = 0, amp = 0.5f;
    for (int i = 0; i < octaves; ++i, x *= 2.03f, y *= 2.03f, amp *= 0.5f) sum += amp * noise (x, y, s + i);
    return sum;
}

// A night city to reflect: a pale skylight, pink and blue signs, a little street glow.
V3 environment (V3 d)
{
    V3 c { 0.012f, 0.016f, 0.026f };
    c = c + V3 { 0.75f, 0.85f, 1.0f } * (1.5f * smooth (0.55f, 0.95f, d.y) * smooth (-0.9f, 0.2f, d.x + 0.6f));
    c = c + magenta * (1.9f * smooth (0.12f, 0.0f, std::abs (d.x - 0.72f)) * smooth (0.5f, 0.2f, std::abs (d.y)));
    c = c + cyan * (1.7f * smooth (0.12f, 0.0f, std::abs (d.x + 0.75f)) * smooth (0.55f, 0.2f, std::abs (d.y - 0.1f)));
    c = c + amber * (0.35f * smooth (-0.3f, -0.9f, d.y));
    return c;
}

// GGX highlight for one light
float ggx (V3 n, V3 v, V3 l, float rough)
{
    const V3 h = norm (v + l);
    const float a = rough * rough, nh = sat (dot (n, h)), nv = sat (dot (n, v)) + 1e-3f, nl = sat (dot (n, l));
    const float d = nh * nh * (a * a - 1) + 1, k = (rough + 1) * (rough + 1) / 8;
    return a * a / (3.14159f * d * d) / ((nv * (1 - k) + k) * (nl * (1 - k) + k)) * 0.25f * nl;
}

uint8 encode (float x)
{
    x = x / (1 + 0.55f * x) * 1.35f;
    return (uint8) jlimit (0, 255, (int) (std::pow (sat (x), 1 / 2.2f) * 255 + 0.5f));
}

// ------------------------------------------------------------------ flat panels, lit as real relief
struct Panel
{
    int w, h;
    float s;      // pixels per logical unit
    std::vector<float> height, paint, glow[3], rough, metal;
    std::vector<V3> albedo;
    Panel (int W, int H, float scale) : w ((int) (W * scale)), h ((int) (H * scale)), s (scale)
    {
        const auto n = (size_t) w * (size_t) h;
        height.assign (n, 0);
        paint.assign (n, 1);
        rough.assign (n, 0.5f);
        metal.assign (n, 0.9f);
        albedo.assign (n, { 0.055f, 0.06f, 0.07f });
        for (auto& g : glow) g.assign (n, 0);
    }
    size_t at (int x, int y) const { return (size_t) y * (size_t) w + (size_t) x; }

    // signed distance to a rectangle with cut corners, in logical units
    static float plate (float x, float y, Rectangle<float> r, float cut)
    {
        const float dx = std::abs (x - r.getCentreX()) - r.getWidth() / 2, dy = std::abs (y - r.getCentreY()) - r.getHeight() / 2;
        return std::max ({ dx, dy, (dx + dy + cut) * 0.7071f });
    }
    void each (Rectangle<float> r, const std::function<void (float, float, size_t)>& f)
    {
        const auto box = (r * s).getSmallestIntegerContainer().getIntersection ({ 0, 0, w, h });
        parallel (box.getHeight(),
                  [&] (int row)
                  {
                      for (int x = box.getX(); x < box.getRight(); ++x) f (((float) x + 0.5f) / s, ((float) (box.getY() + row) + 0.5f) / s, at (x, box.getY() + row));
                  });
    }
    // amount > 0 raises, < 0 sinks; bevel is the slope width
    void relief (Rectangle<float> r, float cut, float amount, float bevel)
    {
        each (r.expanded (bevel + 2), [&] (float x, float y, size_t i) { height[i] += amount * smooth (bevel * 0.5f, -bevel * 0.5f, plate (x, y, r, cut)); });
    }
    void material (Rectangle<float> r, float cut, V3 colour, float roughness, float metalness, float coat = 1)
    {
        each (r,
              [&] (float x, float y, size_t i)
              {
                  if (plate (x, y, r, cut) > 0) return;
                  albedo[i] = colour;
                  rough[i] = roughness;
                  metal[i] = metalness;
                  paint[i] = coat;
              });
    }
    void groove (float x0, float y0, float x1, float y1, float width, float depth)
    {
        each (Rectangle<float> (Point<float> (x0, y0), Point<float> (x1, y1)).expanded (width + 2),
              [&] (float x, float y, size_t i)
              {
                  const float vx = x1 - x0, vy = y1 - y0, t = sat (((x - x0) * vx + (y - y0) * vy) / (vx * vx + vy * vy)), dx = x - x0 - vx * t, dy = y - y0 - vy * t;
                  height[i] -= depth * smooth (width * 0.5f, 0, std::sqrt (dx * dx + dy * dy));
              });
    }
    void tube (float x0, float y0, float x1, float y1, float width, V3 colour, float power)
    {
        each (Rectangle<float> (Point<float> (x0, y0), Point<float> (x1, y1)).expanded (width + 4),
              [&] (float x, float y, size_t i)
              {
                  const float vx = x1 - x0, vy = y1 - y0, t = sat (((x - x0) * vx + (y - y0) * vy) / (vx * vx + vy * vy)), dx = x - x0 - vx * t, dy = y - y0 - vy * t;
                  const float d = std::sqrt (dx * dx + dy * dy);
                  height[i] += 1.2f * std::sqrt (std::max (0.0f, 1 - d * d / (width * width)));
                  const float e = power * smooth (width, width * 0.2f, d);
                  const float core = smooth (width * 0.55f, 0, d) * 0.6f;
                  glow[0][i] += e * (colour.x + core);
                  glow[1][i] += e * (colour.y + core);
                  glow[2][i] += e * (colour.z + core);
              });
    }
    void screw (float cx, float cy, float r, float angle)
    {
        each ({ cx - r - 3, cy - r - 3, 2 * r + 6, 2 * r + 6 },
              [&] (float x, float y, size_t i)
              {
                  const float dx = x - cx, dy = y - cy, d = std::sqrt (dx * dx + dy * dy);
                  height[i] -= 1.6f * smooth (r + 2.2f, r + 0.4f, d);
                  if (d < r)
                  {
                      height[i] += 2.2f * std::sqrt (std::max (0.0f, 1 - d * d / (r * r * 1.25f)));
                      const float u = std::abs (dx * std::cos (angle) + dy * std::sin (angle)), v = std::abs (-dx * std::sin (angle) + dy * std::cos (angle));
                      height[i] -= 1.8f * (smooth (r * 0.2f, r * 0.1f, u) * smooth (r * 0.75f, r * 0.6f, v));
                      height[i] -= 1.8f * (smooth (r * 0.2f, r * 0.1f, v) * smooth (r * 0.75f, r * 0.6f, u));
                      albedo[i] = { 0.35f, 0.34f, 0.33f };
                      rough[i] = 0.32f;
                      metal[i] = 1;
                      paint[i] = 0;
                  }
              });
    }
    void vents (Rectangle<float> r, int n, float slant)
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = r.getX() + r.getWidth() * ((float) i + 0.5f) / (float) n;
            groove (x + slant, r.getY(), x - slant, r.getBottom(), r.getWidth() / (float) n * 0.55f, 3.0f);
        }
    }
    void hazard (Rectangle<float> r, float pitch)
    {
        each (r,
              [&] (float x, float y, size_t i)
              {
                  const float k = std::fmod (x + y * 0.8f + 1000, pitch);
                  const bool on = k < pitch * 0.5f;
                  albedo[i] = on ? V3 { 0.62f, 0.36f, 0.02f } : V3 { 0.02f, 0.02f, 0.022f };
                  rough[i] = 0.62f;
                  metal[i] = 0.05f;
              });
    }
    static void blur (std::vector<float>& v, int w, int h, float sigma)
    {
        const int r = std::max (1, (int) (sigma * 1.2f));
        std::vector<float> t (v.size());
        for (int pass = 0; pass < 3; ++pass)
        {
            parallel (h,
                      [&] (int y)
                      {
                          double sum = 0;
                          const float* s = v.data() + (size_t) y * (size_t) w;
                          float* d = t.data() + (size_t) y * (size_t) w;
                          for (int i = -r; i <= r; ++i) sum += s[jlimit (0, w - 1, i)];
                          for (int x = 0; x < w; ++x)
                          {
                              d[x] = (float) (sum / (2 * r + 1));
                              sum += s[std::min (w - 1, x + r + 1)] - s[std::max (0, x - r)];
                          }
                      });
            parallel (w,
                      [&] (int x)
                      {
                          double sum = 0;
                          for (int i = -r; i <= r; ++i) sum += t[(size_t) jlimit (0, h - 1, i) * (size_t) w + (size_t) x];
                          for (int y = 0; y < h; ++y)
                          {
                              v[(size_t) y * (size_t) w + (size_t) x] = (float) (sum / (2 * r + 1));
                              sum += t[(size_t) std::min (h - 1, y + r + 1) * (size_t) w + (size_t) x] - t[(size_t) std::max (0, y - r) * (size_t) w + (size_t) x];
                          }
                      });
        }
    }
    Image render()
    {
        // fine relief: casting grain, dents and scratches
        parallel (h,
                  [&] (int y)
                  {
                      for (int x = 0; x < w; ++x)
                      {
                          const float u = (float) x / s, v = (float) y / s;
                          height[at (x, y)] += 0.05f * (noise (u * 2.2f, v * 2.2f, 5) - 0.5f) + 0.8f * (fbm (u * 0.01f, v * 0.01f, 9, 3) - 0.5f);
                      }
                  });
        Random rnd (77);
        for (int i = 0; i < 260; ++i)
        {
            const float x = rnd.nextFloat() * (float) w / s, y = rnd.nextFloat() * (float) h / s, a = rnd.nextFloat() * 6.28f, len = 4 + rnd.nextFloat() * rnd.nextFloat() * 70;
            groove (x, y, x + std::cos (a) * len, y + std::sin (a) * len * 0.5f, 0.5f + rnd.nextFloat() * 0.5f, 0.12f + 0.2f * rnd.nextFloat());
        }
        auto near = height, far = height;
        blur (near, w, h, 2.2f * s);
        blur (far, w, h, 11 * s);
        std::vector<float> bloomA[3], bloomB[3];
        for (int c = 0; c < 3; ++c)
        {
            bloomA[c] = glow[c];
            bloomB[c] = glow[c];
            blur (bloomA[c], w, h, 5 * s);
            blur (bloomB[c], w, h, 34 * s);
        }
        Image img (Image::RGB, w, h, false);
        Image::BitmapData px (img, Image::BitmapData::writeOnly);
        parallel (h,
                  [&] (int y)
                  {
                      for (int x = 0; x < w; ++x)
                      {
                          const auto i = at (x, y);
                          const float u = (float) x / s, v = (float) y / s;
                          const float hl = height[at (std::max (0, x - 1), y)], hr = height[at (std::min (w - 1, x + 1), y)], hu = height[at (x, std::max (0, y - 1))],
                                      hd = height[at (x, std::min (h - 1, y + 1))];
                          // brushed grain tilts the normal a little along x
                          const float brush = (noise (u * 0.35f, v * 5.5f, 31) - 0.5f) * 0.10f * metal[i];
                          const V3 n = norm ({ (hl - hr) * s * 0.5f + brush, (hd - hu) * s * 0.5f, 1.0f });
                          const float curve = height[i] - near[i], occlusion = sat (1.0f + (height[i] - far[i]) * 0.085f + std::min (0.0f, curve) * 0.22f);
                          const float grime = fbm (u * 0.022f, v * 0.03f, 40), fine = fbm (u * 0.16f, v * 0.16f, 60, 4);
                          // paint chips off raised edges and at random spots, showing steel and then rust
                          const float chip = paint[i] * smooth (0.30f, 0.62f, curve * 0.9f + (fine - 0.5f) * 1.2f + (grime - 0.5f) * 0.5f);
                          const float spot = paint[i] * smooth (0.70f, 0.76f, fine * 0.75f + grime * 0.36f);
                          const float bare = std::max (chip, spot);
                          const float rust = bare * smooth (0.45f, 0.75f, fbm (u * 0.07f, v * 0.07f, 80, 4));
                          V3 base = mix (albedo[i], { 0.30f, 0.30f, 0.31f }, bare);
                          base = mix (base, { 0.16f, 0.055f, 0.02f }, rust);
                          base = base * (0.72f + 0.5f * grime);
                          const float m = jlimit (0.0f, 1.0f, metal[i] + bare * 0.6f - rust * 0.9f);
                          const float rg = jlimit (0.16f, 0.95f, rough[i] + (grime - 0.5f) * 0.35f - bare * 0.12f + rust * 0.4f);
                          // oily streaks running down
                          const float streak = smooth (0.62f, 0.9f, fbm (u * 0.09f, v * 0.006f, 120, 4));
                          base = base * (1 - 0.35f * streak);
                          const V3 eye = norm ({ ((float) w * 0.5f - (float) x) / (float) w * 0.5f, ((float) h * 0.35f - (float) y) / (float) h * -0.4f, 1.4f });
                          struct Light
                          {
                              V3 dir, colour;
                          };
                          const Light lights[4] = { { norm ({ -0.55f, 0.75f, 0.75f }), V3 { 0.75f, 0.88f, 1.0f } * 2.1f },
                                                    { norm ({ 0.9f, 0.15f, 0.42f }), magenta * 1.15f },
                                                    { norm ({ -0.95f, -0.1f, 0.38f }), cyan * 0.95f },
                                                    { norm ({ 0.1f, -0.9f, 0.5f }), amber * 0.35f } };
                          const V3 f0 = mix ({ 0.04f, 0.04f, 0.04f }, base, m);
                          V3 out;
                          for (auto& l : lights)
                          {
                              const float nl = sat (dot (n, l.dir));
                              out = out + base * l.colour * (nl * 0.30f * (1 - m * 0.75f) * occlusion);
                              out = out + f0 * l.colour * (ggx (n, eye, l.dir, rg) * 1.0f * occlusion);
                          }
                          const V3 r = reflect (eye * -1.0f, n);
                          out = out + f0 * environment ({ r.x, r.y, r.z }) * ((1.15f - rg) * 1.3f * occlusion);
                          // light thrown by the neon
                          const V3 spill { bloomA[0][i] * 0.9f + bloomB[0][i] * 5.0f, bloomA[1][i] * 0.9f + bloomB[1][i] * 5.0f, bloomA[2][i] * 0.9f + bloomB[2][i] * 5.0f };
                          out = out + (base * 0.9f + V3 { 0.05f, 0.05f, 0.05f }) * spill * (1.6f * occlusion);
                          out = out + V3 { glow[0][i], glow[1][i], glow[2][i] } * 1.3f + V3 { bloomA[0][i], bloomA[1][i], bloomA[2][i] } * 0.22f;
                          // vignette and film grain
                          const float vx = u * s / (float) w - 0.5f, vy = v * s / (float) h - 0.5f;
                          out = out * (0.86f - 0.62f * (vx * vx + vy * vy));
                          const float luma = 0.3f * out.x + 0.6f * out.y + 0.1f * out.z;
                          out = out * (0.45f + 0.55f * smooth (0.0f, 0.10f, luma));
                          const float grain = (hash (x, y, 3) - 0.5f) * 0.012f;
                          px.setPixelColour (x, y, Colour (encode (out.x + grain), encode (out.y + grain), encode (out.z + grain)));
                      }
                  });
        return img;
    }
};

void save (const Image& img, const File& f, bool jpeg)
{
    f.deleteFile();
    FileOutputStream out (f);
    if (jpeg)
    {
        JPEGImageFormat j;
        j.setQuality (0.9f);
        j.writeImageToStream (img, out);
    }
    else
        PNGImageFormat().writeImageToStream (img, out);
    out.flush();
    std::cout << f.getFileName() << " " << img.getWidth() << "x" << img.getHeight() << " " << f.getSize() / 1024 << " KB" << std::endl;
}

constexpr int W = 1200, H = 780;

// Layouts mirror the plugin window; keep them in step with Editor.
void chassis (Panel& p, bool topSeam = true)
{
    const Rectangle<float> all (0, 0, W, H);
    p.relief ({ -10, -10, W + 20, 78 }, 0, 4, 5);
    p.material ({ -10, -10, W + 20, 76 }, 0, { 0.035f, 0.038f, 0.045f }, 0.42f, 0.85f);
    p.groove (0, 70, W, 70, 5, 5);
    p.tube (14, 70, W - 14, 70, 1.6f, magenta, 1.5f);
    p.hazard ({ 0, 73.5f, 120, 5 }, 12);
    p.hazard ({ W - 120, 73.5f, 120, 5 }, 12);
    // pad tray
    p.relief ({ 10, 646, W - 20, 128 }, 14, -5, 5);
    p.material ({ 12, 648, W - 24, 124 }, 12, { 0.018f, 0.019f, 0.022f }, 0.7f, 0.2f, 0.4f);
    p.tube (40, 775, W - 40, 775, 1.3f, cyan, 0.9f);
    for (float x : { 12.0f, W - 12.0f })
        for (float y : { 14.0f, 56.0f, 640.0f, 768.0f }) p.screw (x, y, 5, x * 0.7f + y);
    // seams between castings
    if (topSeam) p.groove (0, 302, W, 302, 2.2f, 2.5f);
    p.groove (0, 567, W, 567, 2.2f, 2.5f);
    p.groove (7, 80, 7, 640, 2.0f, 2);
    p.groove (W - 7, 80, W - 7, 640, 2.0f, 2);
}

void bay (Panel& p, Rectangle<float> r, V3 neon, float power, V3 colour = { 0.028f, 0.031f, 0.037f })
{
    p.relief (r.expanded (5), 16, 3.2f, 4);
    p.material (r.expanded (5), 16, { 0.075f, 0.08f, 0.09f }, 0.38f, 0.9f);
    p.relief (r, 13, -6, 4);
    p.material (r, 13, colour, 0.58f, 0.55f, 0.7f);
    if (power > 0)
    {
        p.tube (r.getX() + 26, r.getY() + 1.5f, r.getX() + r.getWidth() * 0.42f, r.getY() + 1.5f, 1.2f, neon, power);
        p.tube (r.getRight() - 1.5f, r.getBottom() - 60, r.getRight() - 1.5f, r.getBottom() - 22, 1.2f, neon, power);
    }
    for (auto c : { r.getTopLeft(), r.getTopRight(), r.getBottomLeft(), r.getBottomRight() })
        p.screw (c.x + (c.x < r.getCentreX() ? 9.0f : -9.0f), c.y + (c.y < r.getCentreY() ? 9.0f : -9.0f), 3.4f, c.x + c.y);
}

void glass (Panel& p, Rectangle<float> r)
{
    p.relief (r.expanded (4), 9, 2.5f, 3);
    p.material (r.expanded (4), 9, { 0.05f, 0.052f, 0.058f }, 0.3f, 0.95f);
    p.relief (r, 6, -5, 2.5f);
    p.material (r, 6, { 0.004f, 0.007f, 0.009f }, 0.14f, 0.1f, 0);
}

void socket (Panel& p, float x, float y, float r)
{
    p.each ({ x - r - 8, y - r - 8, 2 * r + 16, 2 * r + 16 },
            [&] (float px, float py, size_t i)
            {
                const float d = std::hypot (px - x, py - y);
                p.height[i] -= 3.5f * smooth (r + 4, r, d) - 1.6f * smooth (r + 6.5f, r + 5, d) * smooth (r + 2.5f, r + 4, d);
                if (d < r + 1)
                {
                    p.albedo[i] = { 0.01f, 0.011f, 0.013f };
                    p.rough[i] = 0.75f;
                    p.metal[i] = 0.1f;
                    p.paint[i] = 0;
                }
            });
}

void renderPanels (const File& dir)
{
    {
        Panel p (W, H, 2);
        chassis (p);
        bay (p, { 14, 82, 1172, 214 }, cyan, 1.2f);
        glass (p, { 26, 92, 224, 194 });
        glass (p, { 262, 92, 914, 194 });
        bay (p, { 14, 308, 384, 252 }, amber, 1.0f);
        bay (p, { 406, 308, 376, 252 }, magenta, 1.2f, { 0.05f, 0.026f, 0.03f });
        bay (p, { 790, 308, 396, 252 }, cyan, 1.1f);
        for (int i = 0; i < 8; ++i) socket (p, 453.0f + (float) (i % 4) * 94, 364.0f + (float) (i / 4) * 116, 33);
        p.vents ({ 30, 574, 60, 58 }, 7, 8);
        save (p.render(), dir.getChildFile ("panel_deck.jpg"), true);
    }
    {
        Panel p (W, H, 2);
        chassis (p, false);
        bay (p, { 14, 82, 1172, 178 }, magenta, 1.3f);
        glass (p, { 262, 96, 500, 150 });
        p.relief ({ 30, 90, 216, 164 }, 30, 2, 6);
        socket (p, 138, 172, 70);
        for (int i = 0; i < 6; ++i)
        {
            const Rectangle<float> r (14.0f + (float) i * 196.2f, 272, 188, 290);
            const V3 c[6] = { amber, magenta, cyan, acid, magenta, cyan };
            bay (p, r, c[i], 0.9f);
            glass (p, { r.getX() + 10, r.getY() + 12, 168, 58 });
            socket (p, r.getCentreX(), r.getY() + 144, 36);
            for (float o : { -58.0f, 58.0f }) socket (p, r.getCentreX() + o, r.getY() + 158, 17);
        }
        for (int i = 0; i < 6; ++i) socket (p, 120.0f + (float) i * 176, 604, 22);
        save (p.render(), dir.getChildFile ("panel_fx.jpg"), true);
    }
    {
        Panel p (W, H, 2);
        chassis (p);
        bay (p, { 14, 82, 1172, 214 }, acid, 1.2f);
        glass (p, { 206, 92, 970, 194 });
        p.relief ({ 28, 94, 164, 190 }, 22, 3, 6);
        bay (p, { 14, 308, 384, 252 }, amber, 1.0f);
        bay (p, { 406, 308, 376, 252 }, cyan, 1.1f);
        glass (p, { 420, 322, 348, 84 });
        bay (p, { 790, 308, 396, 252 }, magenta, 1.2f);
        socket (p, 476, 466, 30);
        socket (p, 576, 466, 30);
        socket (p, 876, 408, 52);
        socket (p, 1060, 400, 34);
        save (p.render(), dir.getChildFile ("panel_ripper.jpg"), true);
    }
}

// ------------------------------------------------------------------ knob film strip
void renderKnob (const File& dir)
{
    constexpr int size = 192, frames = 64, aa = 2;
    Image strip (Image::ARGB, size, size * frames, true);
    Image::BitmapData px (strip, Image::BitmapData::writeOnly);
    parallel (frames,
              [&] (int f)
              {
                  const float angle = -2.4f + 4.8f * (float) f / (float) (frames - 1);
                  const int n = size * aa;
                  std::vector<float> hm ((size_t) n * (size_t) n);
                  const auto heightAt = [&] (float x, float y, int& part)
                  {
                      const float r = std::hypot (x, y), a = std::atan2 (x, -y) - angle;
                      const float knurl = 0.5f + 0.5f * std::cos (a * 28);
                      part = 0;
                      if (r > 0.93f) return -1.0f;
                      float h = 0.30f * smooth (0.93f, 0.86f, r) * (1 - 0.28f * knurl * smooth (0.70f, 0.80f, r));
                      if (r < 0.70f)
                      {
                          h = 0.42f - 0.05f * smooth (0.70f, 0.66f, r);
                          part = 1;
                      }
                      if (r < 0.62f)
                      {
                          h = 0.37f - 0.10f * (1 - r * r / 0.384f);
                          part = 2;
                      }
                      // pointer slot
                      const float u = x * std::cos (angle) + y * std::sin (angle), v = x * std::sin (angle) - y * std::cos (angle);
                      if (v > 0.20f && v < 0.585f && std::abs (u) < 0.034f)
                      {
                          h -= 0.05f;
                          part = 3;
                      }
                      return h;
                  };
                  for (int y = 0; y < n; ++y)
                      for (int x = 0; x < n; ++x)
                      {
                          int part;
                          hm[(size_t) y * (size_t) n + (size_t) x] = heightAt (((float) x + 0.5f) / (float) n * 2 - 1, ((float) y + 0.5f) / (float) n * 2 - 1, part);
                      }
                  for (int y = 0; y < size; ++y)
                      for (int x = 0; x < size; ++x)
                      {
                          V3 sum;
                          float cover = 0;
                          for (int sy = 0; sy < aa; ++sy)
                              for (int sx = 0; sx < aa; ++sx)
                              {
                                  const int ix = x * aa + sx, iy = y * aa + sy;
                                  const float fx = ((float) ix + 0.5f) / (float) n * 2 - 1, fy = ((float) iy + 0.5f) / (float) n * 2 - 1;
                                  int part;
                                  const float h = heightAt (fx, fy, part);
                                  if (h < 0) continue;
                                  const auto g = [&] (int gx, int gy)
                                  {
                                      const float q = hm[(size_t) jlimit (0, n - 1, gy) * (size_t) n + (size_t) jlimit (0, n - 1, gx)];
                                      return q < 0 ? h - 0.06f : q;
                                  };
                                  const float k = (float) n / 4;
                                  V3 nrm = norm ({ (g (ix - 1, iy) - g (ix + 1, iy)) * k, (g (ix, iy + 1) - g (ix, iy - 1)) * k, 1 });
                                  const float r = std::hypot (fx, fy), around = std::atan2 (fx, -fy);
                                  if (part == 2) nrm = norm (nrm + V3 { fy * 0.0f, 0, 0 });
                                  const float spin = part == 2 ? noise (r * 190, around * 2.0f, 3) - 0.5f : 0;      // lathe rings
                                  const V3 tangent { fx / std::max (r, 0.01f), -fy / std::max (r, 0.01f), 0 };
                                  nrm = norm (nrm + tangent * (spin * 0.10f));
                                  V3 base = part == 0 ? V3 { 0.03f, 0.032f, 0.036f } : part == 1 ? V3 { 0.42f, 0.40f, 0.38f } : V3 { 0.10f, 0.105f, 0.115f };
                                  const float rg = part == 0 ? 0.5f : part == 1 ? 0.24f : 0.36f, wear = smooth (0.62f, 0.8f, fbm (fx * 9 + (float) 4, fy * 9, 17, 4));
                                  base = mix (base, { 0.32f, 0.31f, 0.3f }, part == 0 ? wear * 0.25f : 0);
                                  const V3 eye = norm ({ -fx * 0.25f, fy * 0.25f, 1.6f });
                                  V3 out;
                                  const V3 dirs[4] = { norm ({ -0.5f, 0.8f, 0.7f }), norm ({ 0.95f, 0.1f, 0.4f }), norm ({ -0.95f, -0.15f, 0.4f }), norm ({ 0.0f, -0.9f, 0.4f }) };
                                  const V3 cols[4] = { V3 { 0.8f, 0.9f, 1.0f } * 2.4f, magenta * 1.5f, cyan * 1.2f, amber * 0.4f };
                                  for (int l = 0; l < 4; ++l)
                                      out = out + base * cols[l] * (sat (dot (nrm, dirs[l])) * 0.22f) +
                                            mix ({ 0.05f, 0.05f, 0.05f }, base, 0.9f) * cols[l] * ggx (nrm, eye, dirs[l], rg);
                                  out = out + mix ({ 0.05f, 0.05f, 0.05f }, base, 0.9f) * environment (reflect (eye * -1.0f, nrm)) * 0.9f;
                                  // anisotropic sheen on the lathe-turned cap
                                  if (part == 2)
                                      out = out + V3 { 0.8f, 0.9f, 1.0f } * (0.05f * std::pow (std::abs (std::cos (around - 0.6f)), 6.0f)) +
                                            magenta * (0.025f * std::pow (std::abs (std::sin (around - 0.5f)), 10.0f));
                                  if (part == 3) out = V3 { 1.0f, 0.82f, 0.45f } * 1.9f;
                                  sum = sum + out;
                                  cover += 1;
                              }
                          if (cover <= 0) continue;
                          sum = sum * (1 / cover);
                          const float alpha = cover / (float) (aa * aa);
                          px.setPixelColour (x, f * size + y, Colour (encode (sum.x), encode (sum.y), encode (sum.z), (uint8) (alpha * 255)));
                      }
              });
    save (strip, dir.getChildFile ("knob.png"), false);
}

// ------------------------------------------------------------------ the cat
enum Mat
{
    gunmetal,
    plateMat,
    rubber,
    lens,
    steel,
    glowStrip
};
struct Hit
{
    float d;
    int m;
};
Hit join (Hit a, Hit b)
{
    return a.d < b.d ? a : b;
}
float smin (float a, float b, float k)
{
    const float h = sat (0.5f + 0.5f * (b - a) / k);
    return b + (a - b) * h - k * h * (1 - h);
}
float smax (float a, float b, float k)
{
    return -smin (-a, -b, k);
}
float ellipsoid (V3 p, V3 r)
{
    const float k0 = length ({ p.x / r.x, p.y / r.y, p.z / r.z }), k1 = length ({ p.x / (r.x * r.x), p.y / (r.y * r.y), p.z / (r.z * r.z) });
    return k0 * (k0 - 1) / std::max (k1, 1e-5f);
}
float capsule (V3 p, V3 a, V3 b, float r)
{
    const V3 pa = p - a, ba = b - a;
    const float h = sat (dot (pa, ba) / dot (ba, ba));
    return length (pa - ba * h) - r;
}
float box (V3 p, V3 b, float r)
{
    const V3 q { std::abs (p.x) - b.x, std::abs (p.y) - b.y, std::abs (p.z) - b.z };
    return length ({ std::max (q.x, 0.0f), std::max (q.y, 0.0f), std::max (q.z, 0.0f) }) + std::min (std::max ({ q.x, q.y, q.z }), 0.0f) - r;
}
float torusZ (V3 p, float R, float r)
{
    const float q = std::hypot (p.x, p.y) - R;
    return std::hypot (q, p.z) - r;
}

Hit catScene (V3 p, float jaw)
{
    const V3 m { std::abs (p.x), p.y, p.z };      // mostly symmetrical
    // cranium, brow, cheeks, muzzle
    float head = ellipsoid (p - V3 { 0, 0.16f, -0.08f }, { 0.80f, 0.70f, 0.78f });
    head = smin (head, ellipsoid (m - V3 { 0.40f, -0.16f, 0.22f }, { 0.36f, 0.32f, 0.40f }), 0.16f);
    head = smin (head, ellipsoid (p - V3 { 0, -0.20f, 0.60f }, { 0.28f, 0.20f, 0.26f }), 0.14f);
    head = smin (head, ellipsoid (m - V3 { 0.13f, -0.26f, 0.72f }, { 0.15f, 0.12f, 0.14f }), 0.06f);
    head = smin (head, capsule (p, { 0, 0.42f, 0.56f }, { 0, -0.08f, 0.80f }, 0.085f), 0.12f);
    head = smin (head, capsule (m, { 0.14f, 0.34f, 0.60f }, { 0.52f, 0.44f, 0.38f }, 0.085f), 0.09f);
    // flat facets, so it reads as beaten plate rather than clay
    head = smax (head, dot (m - V3 { 0.62f, 0.0f, 0.0f }, norm ({ 1, 0.18f, 0.35f })) - 0.09f, 0.04f);
    head = smax (head, dot (p - V3 { 0, 0.72f, 0.1f }, norm ({ 0, 1, 0.25f })) - 0.06f, 0.05f);
    // eye sockets
    const V3 eye { 0.325f, 0.10f, 0.545f };
    head = smax (head, -(length (m - eye - V3 { 0, 0, 0.13f }) - 0.205f), 0.03f);
    // seams and slots
    const auto cut = [&] (float plane, float w) { head = std::max (head, -(std::max (std::abs (plane) - w, -(head + 0.028f)))); };
    cut (p.x, 0.006f);
    cut (p.y + 0.30f * m.x - 0.36f, 0.006f);
    cut (dot (m - V3 { 0.46f, -0.02f, 0.3f }, norm ({ 0.75f, 0.65f, 0.1f })), 0.006f);
    for (int i = 0; i < 3; ++i) head = std::max (head, -box (m - V3 { 0.69f, -0.14f - 0.075f * (float) i, 0.12f }, { 0.12f, 0.014f, 0.12f }, 0.008f));      // gills
    Hit h { head, p.y > 0.36f - 0.30f * m.x && p.z < 0.75f ? (int) plateMat : (int) gunmetal };

    // ears: hollow, riveted
    {
        const V3 e = m - V3 { 0.46f, 0.70f, 0.02f };
        const float c = std::cos (0.34f), s = std::sin (0.34f);
        const V3 q { c * e.x - s * e.y, s * e.x + c * e.y, e.z };
        const float taper = 0.30f * (1 - sat ((q.y + 0.1f) / 0.72f)) + 0.012f;
        float ear = std::max ({ std::abs (q.x) - taper, std::abs (q.z) - taper * 0.42f - 0.02f, q.y - 0.58f, -q.y - 0.2f }) * 0.75f;
        const float inner = std::max ({ std::abs (q.x) - taper * 0.68f, std::abs (q.z - 0.16f) - 0.14f, q.y - 0.46f, -q.y - 0.05f }) * 0.75f;
        ear = smax (ear, -inner, 0.02f);
        h = join (h, { ear, plateMat });
        h = join (h, { std::max (std::max (std::abs (q.x) - taper * 0.30f, std::abs (q.z - 0.028f) - 0.012f), std::max (q.y - 0.36f, -q.y)) * 0.8f, glowStrip });
        h = join (h, { capsule (q, { 0.0f, 0.5f, 0.0f }, { 0.02f, 0.86f, -0.02f }, 0.012f), steel });
    }
    // camera eyes
    {
        const V3 q = m - eye;
        h = join (h, { std::max (length (q) - 0.150f, q.z - 0.105f), lens });
        h = join (h, { torusZ (q - V3 { 0, 0, 0.06f }, 0.160f, 0.020f), steel });
        h = join (h, { torusZ (q - V3 { 0, 0, 0.095f }, 0.108f, 0.011f), gunmetal });
        for (int i = 0; i < 6; ++i)
        {
            const float a = 1.047f * (float) i + 0.3f;
            h = join (h, { length (q - V3 { 0.16f * std::cos (a), 0.16f * std::sin (a), 0.078f }) - 0.011f, steel });
        }
    }
    // hooded brow plates, a spike mohawk and an ear ring
    {
        const V3 b = m - V3 { 0.32f, 0.265f, 0.66f };
        const float c = std::cos (0.42f), s = std::sin (0.42f);
        const V3 q { c * b.x + s * b.y, -s * b.x + c * b.y, b.z + 0.25f * b.x };
        h = join (h, { box (q, { 0.19f, 0.030f, 0.10f }, 0.018f), plateMat });
        h = join (h, { box (q - V3 { 0.0f, -0.042f, 0.085f }, { 0.13f, 0.006f, 0.010f }, 0.004f), glowStrip });
        for (int i = 0; i < 7; ++i)
        {
            const float a = 0.62f - 0.30f * (float) i, len = 0.22f + 0.10f * std::sin (0.45f * (float) i + 0.4f);
            const V3 dir { 0, std::cos (a), std::sin (a) }, root = V3 { 0, 0.16f, -0.08f } + V3 { 0, dir.y * 0.64f, dir.z * 0.72f };
            const V3 d = p - root;
            const float along = jlimit (0.0f, len, dot (d, dir));
            h = join (h, { (length (d - dir * along) - 0.052f * (1 - along / len) - 0.004f) * 0.8f, steel });
            h = join (h, { box (d, { 0.055f, 0.03f, 0.055f }, 0.012f), rubber });
        }
        h = join (h, { torusZ (p - V3 { 0.735f, 0.74f, 0.08f }, 0.055f, 0.010f), steel });
        h = join (h, { torusZ (p - V3 { 0.70f, 0.87f, 0.07f }, 0.042f, 0.009f), steel });
        h = join (h, { box (m - V3 { 0.60f, -0.30f, 0.40f }, { 0.012f, 0.07f, 0.02f }, 0.006f), glowStrip });
    }
    // nose and jaw
    h = join (h, { ellipsoid (p - V3 { 0, -0.11f, 0.865f }, { 0.075f, 0.045f, 0.05f }), rubber });
    {
        const float a = jaw * 0.30f, c = std::cos (a), s = std::sin (a);
        V3 q = p - V3 { 0, -0.32f, 0.20f };
        q = { q.x, c * q.y - s * q.z * -1.0f, c * q.z + s * q.y * -1.0f };
        q = p - V3 { 0, -0.32f - 0.16f * jaw, 0.0f };
        float j = ellipsoid (q - V3 { 0, -0.08f, 0.46f }, { 0.26f, 0.11f, 0.36f });
        j = smax (j, q.y - 0.0f, 0.02f);
        h = join (h, { j, gunmetal });
        for (int i = 0; i < 5; ++i)      // teeth on the jaw line
            h = join (h, { box ({ std::abs (q.x) - 0.045f * (float) i - 0.02f, q.y - 0.018f, q.z - 0.74f + 0.02f * (float) (i * i) * 0.5f }, { 0.013f, 0.026f, 0.012f }, 0.006f),
                           steel });
    }
    for (int i = 0; i < 3; ++i)      // whiskers
        h = join (h, { capsule (m, { 0.22f, -0.22f - 0.045f * (float) i, 0.76f }, { 0.98f, -0.10f - 0.13f * (float) i, 0.50f }, 0.0065f), steel });
    // bolts and neck hoses
    for (auto b : { V3 { 0.58f, 0.36f, 0.36f }, V3 { 0.70f, 0.10f, 0.20f }, V3 { 0.28f, 0.66f, 0.40f }, V3 { 0.56f, -0.36f, 0.30f } })
        h = join (h, { length (m - b) - 0.034f, steel });
    for (int i = 0; i < 4; ++i)
    {
        const float x = -0.36f + 0.24f * (float) i, ring = 0.012f * std::cos (p.y * 60);
        h = join (h, { (capsule (p, { x, -0.40f, -0.12f }, { x * 1.35f, -1.5f, -0.25f }, 0.095f) + ring) * 0.8f, rubber });
    }
    h = join (h, { capsule (p, { 0.0f, -0.4f, -0.3f }, { 0.0f, -1.5f, -0.4f }, 0.30f), gunmetal });
    return h;
}

void renderCat (const File& dir)
{
    constexpr int size = 384, yaws = 20, mouths = 3, aa = 2, columns = yaws;
    Image sheet (Image::ARGB, size * columns, size * mouths, true);
    Image::BitmapData px (sheet, Image::BitmapData::writeOnly);
    std::atomic<int> done { 0 };
    parallel (
        yaws * mouths * size,
        [&] (int job)
        {
            const int frame = job / size, y = job % size, yaw = frame % yaws, mouth = frame / yaws;
            const float a = -0.42f + 0.84f * (float) yaw / (float) (yaws - 1), jaw = (float) mouth / (float) (mouths - 1), pitch = 0.05f * std::cos (a * 4);
            const float ca = std::cos (a), sa = std::sin (a), cp = std::cos (pitch), sp = std::sin (pitch);
            const auto toObject = [&] (V3 p)
            {
                const V3 q { p.x, cp * p.y - sp * p.z, sp * p.y + cp * p.z };
                return V3 { ca * q.x - sa * q.z, q.y, sa * q.x + ca * q.z };
            };
            for (int x = 0; x < size; ++x)
            {
                V3 sum;
                float cover = 0;
                for (int s = 0; s < aa * aa; ++s)
                {
                    const float u = ((float) x + ((float) (s % aa) + 0.5f) / aa) / size * 2 - 1, v = 1 - ((float) y + ((float) (s / aa) + 0.5f) / aa) / size * 2;
                    const V3 ro { 0, 0.02f, 4.6f }, rd = norm ({ u * 0.30f, (v + 0.10f) * 0.30f, -1 });
                    float t = 2.6f;
                    Hit h { 1, 0 };
                    bool hit = false;
                    for (int i = 0; i < 110 && t < 7; ++i)
                    {
                        h = catScene (toObject (ro + rd * t), jaw);
                        if (h.d < 0.0007f)
                        {
                            hit = true;
                            break;
                        }
                        t += h.d * 0.8f;
                    }
                    if (! hit) continue;
                    const V3 p = ro + rd * t, o = toObject (p);
                    const float e = 0.0012f;
                    const auto f = [&] (V3 q) { return catScene (toObject (q), jaw).d; };
                    V3 n = norm (
                        { f (p + V3 { e, 0, 0 }) - f (p - V3 { e, 0, 0 }), f (p + V3 { 0, e, 0 }) - f (p - V3 { 0, e, 0 }), f (p + V3 { 0, 0, e }) - f (p - V3 { 0, 0, e }) });
                    float ao = 1;
                    for (int i = 1; i <= 5; ++i) ao -= (0.05f * (float) i - f (p + n * (0.05f * (float) i))) * 0.9f / (float) (i * 1.2f);
                    ao = jlimit (0.08f, 1.0f, ao);
                    const float grain = fbm (o.x * 9 + 3, o.y * 9 + o.z * 5, 11), fine = fbm (o.x * 30, o.y * 30 + o.z * 22, 12, 4);
                    const float curve = sat ((f (p + n * 0.03f) - 0.03f) * -30 + 0.0f), edge = sat ((0.03f + f (p - n * 0.03f)) * 26);
                    V3 base;
                    float rg = 0.35f, metal = 1;
                    switch (h.m)
                    {
                        case plateMat:
                        {
                            base = { 0.30f, 0.19f, 0.015f };      // worn safety-yellow paint
                            metal = 0.1f;
                            rg = 0.45f;
                            const float bare = smooth (0.48f, 0.62f, fine * 0.7f + grain * 0.4f + edge * 0.35f);
                            base = mix (base, { 0.26f, 0.26f, 0.27f }, bare);
                            metal += bare * 0.9f;
                            base = mix (base, { 0.14f, 0.05f, 0.02f }, smooth (0.6f, 0.75f, grain) * 0.8f);
                            break;
                        }
                        case rubber:
                            base = { 0.014f, 0.014f, 0.016f };
                            metal = 0;
                            rg = 0.6f;
                            break;
                        case steel:
                            base = { 0.5f, 0.49f, 0.47f };
                            rg = 0.22f;
                            break;
                        case lens:
                            base = { 0.006f, 0.008f, 0.01f };
                            metal = 0.2f;
                            rg = 0.08f;
                            break;
                        case glowStrip: base = { 0.02f, 0.02f, 0.02f }; break;
                        default:
                            base = V3 { 0.11f, 0.115f, 0.125f } * (0.6f + 0.8f * grain);
                            rg = 0.30f + 0.3f * fine;
                            base = mix (base, { 0.3f, 0.3f, 0.3f }, edge * smooth (0.4f, 0.7f, fine));
                            break;
                    }
                    base = base * (1 - 0.5f * curve);
                    const V3 eye = rd * -1.0f, f0 = mix ({ 0.045f, 0.045f, 0.045f }, base, metal);
                    struct Light
                    {
                        V3 dir, colour;
                    };
                    const Light lights[4] = { { norm ({ -0.45f, 0.85f, 0.55f }), V3 { 0.7f, 0.85f, 1.0f } * 2.3f },
                                              { norm ({ 0.95f, 0.12f, 0.0f }), magenta * 2.3f },
                                              { norm ({ -0.95f, -0.05f, 0.02f }), cyan * 1.9f },
                                              { norm ({ 0.1f, -0.9f, 0.4f }), amber * 0.5f } };
                    V3 out;
                    for (auto& l : lights)
                    {
                        const float nl = sat (dot (n, l.dir));
                        if (nl <= 0) continue;
                        float shadow = 1, st = 0.03f;
                        for (int i = 0; i < 22 && st < 2.2f; ++i)
                        {
                            const float d = f (p + l.dir * st);
                            shadow = std::min (shadow, 10 * d / st);
                            if (d < 0.001f) break;
                            st += std::max (0.02f, d);
                        }
                        shadow = sat (shadow);
                        out = out + base * l.colour * (nl * 0.30f * (1 - 0.7f * metal) * shadow);
                        out = out + f0 * l.colour * (ggx (n, eye, l.dir, rg) * shadow);
                    }
                    const float fresnel = std::pow (1 - sat (dot (n, eye)), 5.0f);
                    out = (out + (f0 + V3 { 1, 1, 1 } * (fresnel * 0.35f)) * environment (reflect (rd, n)) * (1.25f - rg)) * ao;
                    if (h.m == lens)
                    {
                        // concentric iris rings; the plugin adds the coloured light on top
                        const V3 m { std::abs (o.x), o.y, o.z };
                        const float r = std::hypot (m.x - 0.325f, m.y - 0.10f);
                        out = out + V3 { 0.6f, 0.8f, 0.9f } * (0.30f * smooth (0.085f, 0.075f, r) * smooth (0.055f, 0.068f, r)) +
                              V3 { 1, 1, 1 } * (1.2f * smooth (0.020f, 0.010f, r)) + V3 { 0.2f, 0.35f, 0.4f } * (0.3f * smooth (0.145f, 0.135f, r) * smooth (0.122f, 0.132f, r));
                    }
                    if (h.m == glowStrip) out = out + magenta * 1.8f;
                    sum = sum + out;
                    cover += 1;
                }
                if (cover <= 0) continue;
                sum = sum * (1 / cover);
                // fade into the dark at the neck
                const float fade = smooth (0.0f, 0.16f, 1 - (float) y / size);
                px.setPixelColour (yaw * size + x, mouth * size + y, Colour (encode (sum.x), encode (sum.y), encode (sum.z), (uint8) (255 * fade * cover / (float) (aa * aa))));
            }
            if (++done % (size * 4) == 0) std::cout << "cat " << done / size << "/" << yaws * mouths << std::endl;
        });
    save (sheet, dir.getChildFile ("cat.png"), false);
}
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 1;
    const File dir { String (CharPointer_UTF8 (argv[1])) };
    dir.createDirectory();
    const String what (argc > 2 ? argv[2] : "");
    if (what.isEmpty() || what == "knob") renderKnob (dir);
    if (what.isEmpty() || what == "panels") renderPanels (dir);
    if (what.isEmpty() || what == "cat") renderCat (dir);
    return 0;
}

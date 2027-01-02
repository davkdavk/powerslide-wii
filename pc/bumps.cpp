#include "bumps.h"

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <queue>
#include <string.h>
#include <string>
#include <unordered_map>

namespace
{
    struct V3 { float x, y, z; };
    V3 operator+(const V3& a, const V3& b) { const V3 r = {a.x + b.x, a.y + b.y, a.z + b.z}; return r; }
    V3 operator-(const V3& a, const V3& b) { const V3 r = {a.x - b.x, a.y - b.y, a.z - b.z}; return r; }
    V3 operator*(const V3& a, float s) { const V3 r = {a.x * s, a.y * s, a.z * s}; return r; }
    float dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V3 cross(const V3& a, const V3& b) { const V3 r = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; return r; }
    float length(const V3& a) { return sqrtf(dot(a, a)); }
    V3 unit(const V3& a) { const float l = length(a); return l > 1e-12f ? a * (1.0f / l) : a; }
    float step(float from, float to, float x) { x = std::min(std::max((x - from) / (to - from), 0.0f), 1.0f); return x * x * (3.0f - 2.0f * x); }

    struct Key
    {
        int32_t a, b, c;
        bool operator==(const Key& o) const { return a == o.a && b == o.b && c == o.c; }
    };
    struct HashKey
    {
        size_t operator()(const Key& k) const
        {
            uint64_t h = static_cast<uint32_t>(k.a) * 0x9E3779B97F4A7C15ull;
            h = (h ^ (h >> 29) ^ static_cast<uint32_t>(k.b)) * 0xBF58476D1CE4E5B9ull;
            h = (h ^ (h >> 32) ^ static_cast<uint32_t>(k.c)) * 0x94D049BB133111EBull;
            return static_cast<size_t>(h ^ (h >> 31));
        }
    };
    Key bits(const V3& p)
    {
        Key k;
        memcpy(&k, &p, sizeof(k));
        return k;
    }

    // How near the race comes to a place.
    class Way
    {
    public:
        explicit Way(const std::vector<float>& path)
        {
            const size_t n = path.size() / 3;
            for(size_t i = 0; i < n; ++i)
            {
                const V3 a = {path[i * 3], path[i * 3 + 1], path[i * 3 + 2]}, b = {path[(i + 1) % n * 3], path[(i + 1) % n * 3 + 1], path[(i + 1) % n * 3 + 2]};
                const float far = length(b - a);
                const int steps = far > 3000.0f ? 1 : std::max(1, static_cast<int>(far / 25.0f));
                for(int s = 0; s < steps; ++s)
                {
                    const V3 p = a + (b - a) * (static_cast<float>(s) / steps);
                    mCells[cell(p)].push_back(p);
                }
            }
        }
        float away(const V3& p) const
        {
            float best = kCell * kCell;
            const Key c = cell(p);
            for(int dx = -1; dx <= 1; ++dx)
                for(int dz = -1; dz <= 1; ++dz)
                {
                    const Key k = {c.a + dx, 0, c.c + dz};
                    const std::unordered_map<Key, std::vector<V3>, HashKey>::const_iterator at = mCells.find(k);
                    if(at == mCells.end())
                        continue;
                    for(size_t i = 0; i < at->second.size(); ++i)
                    {
                        const V3 d = at->second[i] - p;
                        best = std::min(best, d.x * d.x + d.z * d.z + d.y * d.y * 0.5f);
                    }
                }
            return sqrtf(best);
        }
    private:
        static constexpr float kCell = 400.0f;
        static Key cell(const V3& p)
        {
            const Key k = {static_cast<int32_t>(floorf(p.x / kCell)), 0, static_cast<int32_t>(floorf(p.z / kCell))};
            return k;
        }
        std::unordered_map<Key, std::vector<V3>, HashKey> mCells;
    };

    // Where surfaces end. Often that is right on another one that knows nothing of it, a wall on the ground or a beam at the rock:
    // if that one moved there, one could look through between them.
    class Ends
    {
    public:
        void add(const V3& a, const V3& b)
        {
            const float l = length(b - a);
            const int n = std::min(static_cast<int>(l / kCell) * 2 + 2, 4000);
            const Key none = {1 << 30, 0, 0};
            Key last = none;
            const uint32_t id = static_cast<uint32_t>(mLines.size());
            mLines.push_back(Line{a, b - a, std::max(dot(b - a, b - a), 1e-6f)});
            for(int i = 0; i <= n; ++i)
            {
                const Key k = cell(a + (b - a) * (static_cast<float>(i) / n));
                if(!(k == last))
                    mCells[k].push_back(id);
                last = k;
            }
        }
        // 0 at such an end, 1 away from all of them. Only the place decides, so that whatever meets there agrees.
        float free(const V3& p) const
        {
            const Key c = cell(p);
            float best = kFar * kFar;
            for(int x = -1; x <= 1; ++x)
                for(int y = -1; y <= 1; ++y)
                    for(int z = -1; z <= 1; ++z)
                    {
                        const std::unordered_map<Key, std::vector<uint32_t>, HashKey>::const_iterator at = mCells.find(Key{c.a + x, c.b + y, c.c + z});
                        for(size_t i = 0; at != mCells.end() && i < at->second.size(); ++i)
                        {
                            const Line& l = mLines[at->second[i]];
                            const V3 off = p - l.from - l.way * std::min(std::max(dot(p - l.from, l.way) / l.square, 0.0f), 1.0f);
                            best = std::min(best, dot(off, off));
                        }
                    }
            return step(0.8f, kFar, sqrtf(best));
        }
    private:
        struct Line { V3 from, way; float square; };
        static constexpr float kCell = 12.0f, kFar = 7.0f;
        static Key cell(const V3& p) { return Key{static_cast<int32_t>(floorf(p.x / kCell)), static_cast<int32_t>(floorf(p.y / kCell)), static_cast<int32_t>(floorf(p.z / kCell))}; }
        std::vector<Line> mLines;
        std::unordered_map<Key, std::vector<uint32_t>, HashKey> mCells;
    };

    struct Point
    {
        V3 at, normal;
        float colour[3], u, v;
        float part[3];// of the three corners of the triangle it was cut from
        bool fixed;
        V3 round;
        float in[3];// of the three corners of the coarse triangle it lies in, and which that is
        uint32_t coarse;
    };
    struct Edge { bool split, fixed, border; };

    // How far the middle of an edge lies off the straight line, if the surface is round between its ends.
    V3 bulge(const V3& a, const V3& b, const V3& na, const V3& nb)
    {
        const V3 none = {0.0f, 0.0f, 0.0f}, half = (b - a) * 0.5f;
        if(dot(na, nb) < 0.35f)
            return none;// a real corner
        const V3 off = (na * dot(half, na) - nb * dot(half, nb)) * -0.25f;
        // What is driven on may not leave the wheels behind.
        const float most = na.y + nb.y > 0.9f ? 0.3f : 1.6f, size = length(off);
        return size > most ? off * (most / size) : off;
    }

    Point between(const Point& a, const Point& b, bool fixed)
    {
        Point m;
        m.at = (a.at + b.at) * 0.5f;
        m.normal = (a.normal + b.normal) * 0.5f;
        for(int i = 0; i < 3; ++i)
        {
            m.colour[i] = (a.colour[i] + b.colour[i]) * 0.5f;
            m.part[i] = (a.part[i] + b.part[i]) * 0.5f;
            m.in[i] = (a.in[i] + b.in[i]) * 0.5f;
        }
        m.u = (a.u + b.u) * 0.5f;
        m.v = (a.v + b.v) * 0.5f;
        m.fixed = fixed;
        m.round = a.round;
        m.coarse = a.coarse;
        return m;
    }

    struct Cutter
    {
        const Way& way;
        float fine;
        std::vector<Point>& out;
        std::vector<Point>& rough;

        // Only the edge itself decides, so that the triangle on its other side cuts it in the same place.
        float over(const Point& a, const Point& b, const Edge& e, bool first) const
        {
            if(!e.split)
                return 0.0f;
            const float size = length(a.at - b.at), fine = first && !e.border ? this->fine * 3.0f : this->fine;
            if(size < fine)
                return 0.0f;
            const float away = way.away((a.at + b.at) * 0.5f);
            return away > 390.0f ? 0.0f : size / (fine * (1.0f + std::max(away - 45.0f, 0.0f) * 0.022f));
        }
        // first: into the coarse triangles, and each of those goes on to the fine ones.
        void cut(const Point p[3], const Edge e[3], int depth, bool first)
        {
            // Edge i lies between corners i and i + 1.
            int longest = -1;
            float most = 1.0f, size = 0.0f;
            for(int i = 0; i < 3; ++i)
                if(over(p[i], p[(i + 1) % 3], e[i], first) > most)
                {
                    const float l = length(p[i].at - p[(i + 1) % 3].at);
                    if(l > size)
                    {
                        size = l;
                        longest = i;
                    }
                }
            if(longest < 0 || depth > (first ? 24 : 32))
            {
                if(!first)
                {
                    out.insert(out.end(), p, p + 3);
                    return;
                }
                Point q[3] = {p[0], p[1], p[2]};
                for(int i = 0; i < 3; ++i)
                {
                    q[i].coarse = static_cast<uint32_t>(rough.size());
                    for(int k = 0; k < 3; ++k)
                        q[i].in[k] = i == k ? 1.0f : 0.0f;
                }
                rough.insert(rough.end(), p, p + 3);
                cut(q, e, depth, false);
                return;
            }
            const int a = longest, b = (a + 1) % 3, c = (a + 2) % 3;
            const Point m = between(p[a], p[b], e[a].fixed);
            const Edge inner = {true, false, false};
            const Point one[3] = {p[a], m, p[c]}, two[3] = {m, p[b], p[c]};
            const Edge oneEdges[3] = {e[a], inner, e[c]}, twoEdges[3] = {e[a], e[b], inner};
            cut(one, oneEdges, depth + 1, first);
            cut(two, twoEdges, depth + 1, first);
        }
    };

    float sample(const Bumps::Relief& r, int level, float u, float v)
    {
        level = std::min(std::max(level, 0), static_cast<int>(r.levels.size()) - 1);
        const int w = std::max(r.w >> level, 1), h = std::max(r.h >> level, 1);
        const std::vector<uint8_t>& from = r.levels[level];
        u = (u - floorf(u)) * w - 0.5f;
        v = (v - floorf(v)) * h - 0.5f;
        const int x = static_cast<int>(floorf(u)), y = static_cast<int>(floorf(v)), x0 = (x + w) % w, y0 = (y + h) % h, x1 = (x0 + 1) % w, y1 = (y0 + 1) % h;
        const float fx = u - x, fy = v - y;
        return ((from[y0 * w + x0] * (1.0f - fx) + from[y0 * w + x1] * fx) * (1.0f - fy) + (from[y1 * w + x0] * (1.0f - fx) + from[y1 * w + x1] * fx) * fy) / 255.0f;
    }

    // From -0.5 to 0.5. What is only painted on, such as the lines of a road, stands out more than stones do and is held down.
    float height(const Bumps::Relief& r, float u, float v, int level)
    {
        const int wide = std::max(static_cast<int>(r.levels.size()) - 3, level + 1);
        const float x = (sample(r, level, u, v) - sample(r, wide, u, v)) / std::max(r.spread * 1.6f, 0.02f);
        return 0.5f * std::min(x / (1.0f + fabsf(x)) * 1.5f, 0.9f);
    }

    float grain(int x, int y, int z)
    {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(z) * 1440662683u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
    }
    // Smooth hills and hollows from 0 to 1, about size apart.
    float noise(const V3& p, float size)
    {
        const float x = p.x / size, y = p.y / size, z = p.z / size;
        const int ix = static_cast<int>(floorf(x)), iy = static_cast<int>(floorf(y)), iz = static_cast<int>(floorf(z));
        float f[3] = {x - ix, y - iy, z - iz};
        for(int i = 0; i < 3; ++i)
            f[i] = f[i] * f[i] * (3.0f - 2.0f * f[i]);
        float sum = 0.0f;
        for(int i = 0; i < 8; ++i)
            sum += grain(ix + (i & 1), iy + (i >> 1 & 1), iz + (i >> 2)) * (i & 1 ? f[0] : 1.0f - f[0]) * (i & 2 ? f[1] : 1.0f - f[1]) * (i & 4 ? f[2] : 1.0f - f[2]);
        return sum;
    }
    // Broken rock: ledges with sharp upper edges, in layers, smaller ones on larger ones. About -0.5 to 0.5.
    float crag(const V3& p)
    {
        const V3 flat = {p.x, p.y * 1.9f, p.z};// wider than high
        const float large = 1.0f - fabsf(noise(flat, 38.0f) * 2.0f - 1.0f), middle = 1.0f - fabsf(noise(flat, 15.0f) * 2.0f - 1.0f), small = noise(flat, 6.5f);
        return large * 0.55f + middle * 0.3f + small * 0.15f - 0.58f;
    }

    // Ice above ice: the tubes of the luge run.
    class Roof
    {
    public:
        void add(const V3& a, const V3& b, const V3& c)
        {
            const Flat t = {a, b, c};
            const uint32_t n = static_cast<uint32_t>(mFlats.size());
            mFlats.push_back(t);
            for(int x = at(std::min(a.x, std::min(b.x, c.x))); x <= at(std::max(a.x, std::max(b.x, c.x))); ++x)
                for(int z = at(std::min(a.z, std::min(b.z, c.z))); z <= at(std::max(a.z, std::max(b.z, c.z))); ++z)
                    mCells[Key{x, 0, z}].push_back(n);
        }
        // From 0, open, to 1. It changes over some way, so that nothing ends in a line.
        float over(const V3& p) const
        {
            if(mFlats.empty())
                return 0.0f;
            int met = 0, all = 0;
            for(int x = -2; x <= 2; ++x)
                for(int z = -2; z <= 2; ++z, ++all)
                    met += above(V3{p.x + x * 14.0f, p.y, p.z + z * 14.0f});
            return step(0.1f, 0.6f, static_cast<float>(met) / all);
        }
    private:
        struct Flat { V3 a, b, c; };
        static int at(float x) { return static_cast<int>(floorf(x / 40.0f)); }
        int above(const V3& p) const
        {
            const std::unordered_map<Key, std::vector<uint32_t>, HashKey>::const_iterator cell = mCells.find(Key{at(p.x), 0, at(p.z)});
            if(cell == mCells.end())
                return 0;
            for(size_t i = 0; i < cell->second.size(); ++i)
            {
                const Flat& t = mFlats[cell->second[i]];
                const float whole = (t.b.x - t.a.x) * (t.c.z - t.a.z) - (t.c.x - t.a.x) * (t.b.z - t.a.z);
                if(fabsf(whole) < 1e-3f)
                    continue;
                const float v = ((p.x - t.a.x) * (t.c.z - t.a.z) - (t.c.x - t.a.x) * (p.z - t.a.z)) / whole, w = ((t.b.x - t.a.x) * (p.z - t.a.z) - (p.x - t.a.x) * (t.b.z - t.a.z)) / whole;
                if(v < 0.0f || w < 0.0f || v + w > 1.0f)
                    continue;
                const float y = t.a.y + (t.b.y - t.a.y) * v + (t.c.y - t.a.y) * w - p.y;
                if(y > 20.0f && y < 200.0f)
                    return 1;
            }
            return 0;
        }
        std::vector<Flat> mFlats;
        std::unordered_map<Key, std::vector<uint32_t>, HashKey> mCells;
    };

    uint32_t packed(const V3& n)
    {
        const V3 u = unit(n);
        const uint32_t x = static_cast<uint8_t>(static_cast<int8_t>(lrintf(u.x * 127.0f))), y = static_cast<uint8_t>(static_cast<int8_t>(lrintf(u.y * 127.0f))),
            z = static_cast<uint8_t>(static_cast<int8_t>(lrintf(u.z * 127.0f)));
        return x | y << 8 | z << 16;
    }
}

namespace Bumps
{
    void Relief::make(const uint8_t* bright, int width, int height_)
    {
        w = width;
        h = height_;
        levels.assign(1, std::vector<uint8_t>(bright, bright + static_cast<size_t>(w) * h));
        double sum = 0.0, square = 0.0;
        for(size_t i = 0; i < levels[0].size(); ++i)
        {
            sum += bright[i];
            square += static_cast<double>(bright[i]) * bright[i];
        }
        const double n = static_cast<double>(levels[0].size());
        middle = static_cast<float>(sum / n / 255.0);
        spread = static_cast<float>(sqrt(std::max(square / n - sum / n * sum / n, 0.0)) / 255.0);
        for(int lw = w, lh = h; lw > 1 || lh > 1;)
        {
            const std::vector<uint8_t>& from = levels.back();
            const int nw = std::max(lw / 2, 1), nh = std::max(lh / 2, 1);
            std::vector<uint8_t> to(static_cast<size_t>(nw) * nh);
            for(int y = 0; y < nh; ++y)
                for(int x = 0; x < nw; ++x)
                {
                    const int x0 = std::min(x * 2, lw - 1), x1 = std::min(x * 2 + 1, lw - 1), y0 = std::min(y * 2, lh - 1), y1 = std::min(y * 2 + 1, lh - 1);
                    to[y * nw + x] = static_cast<uint8_t>((from[y0 * lw + x0] + from[y0 * lw + x1] + from[y1 * lw + x0] + from[y1 * lw + x1] + 2) / 4);
                }
            levels.push_back(to);
            lw = nw;
            lh = nh;
        }
    }

    size_t make(std::vector<Part>& parts, const std::vector<float>& path, const float sunAt[3], float fine, size_t most, size_t& coarseCount)
    {
        const Way way(path);
        // The track's own corners, known by their place. Corners a hair apart are one.
        std::unordered_map<Key, uint32_t, HashKey> places;
        std::vector<V3> at, normals;
        std::vector<std::vector<uint32_t> > ids(parts.size());
        for(size_t p = 0; p < parts.size(); ++p)
        {
            const std::vector<Corner>& in = parts[p].corners;
            ids[p].resize(in.size());
            for(size_t i = 0; i < in.size(); ++i)
            {
                const V3 v = {in[i].at[0], in[i].at[1], in[i].at[2]};
                const Key k = {static_cast<int32_t>(lrintf(v.x * 32.0f)), static_cast<int32_t>(lrintf(v.y * 32.0f)), static_cast<int32_t>(lrintf(v.z * 32.0f))};
                const std::pair<std::unordered_map<Key, uint32_t, HashKey>::iterator, bool> got = places.insert(std::make_pair(k, static_cast<uint32_t>(at.size())));
                if(got.second)
                {
                    const V3 none = {0.0f, 0.0f, 0.0f};
                    at.push_back(v);
                    normals.push_back(none);
                }
                ids[p][i] = got.first->second;
            }
        }
        // Edges: one that has a single triangle is an end, or runs along the middle of a longer one, and stays where it is.
        struct Seen { uint16_t triangles; bool split, hard, border; V3 first; uint32_t group; };
        std::unordered_map<Key, Seen, HashKey> edges;
        const auto edgeOf = [](uint32_t a, uint32_t b) { const Key k = {static_cast<int32_t>(std::min(a, b)), static_cast<int32_t>(std::max(a, b)), 0}; return k; };
        for(size_t p = 0; p < parts.size(); ++p)
            for(size_t i = 0; i + 2 < ids[p].size(); i += 3)
            {
                const uint32_t* const t = &ids[p][i];
                const V3 n = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
                for(int k = 0; k < 3; ++k)
                {
                    // Which way round a triangle goes says nothing here; walls and floors are taken to agree with their neighbours.
                    V3& sum = normals[t[k]];
                    if(parts[p].deep > 0.0f)
                        sum = dot(sum, n) < 0.0f && length(sum) > 0.0f ? sum - n : sum + n;
                    Seen& e = edges[edgeOf(t[k], t[(k + 1) % 3])];
                    ++e.triangles;
                    e.split |= parts[p].deep > 0.0f;
                    // Round only within ground, rock, snow and ice, and not over a sharp edge.
                    const V3 way = unit(n);
                    e.hard |= parts[p].deep <= 0.0f || (e.triangles > 1 && fabsf(dot(way, e.first)) < 0.7f);
                    e.first = way;
                    e.border |= e.triangles > 1 && e.group != parts[p].group[i / 3];
                    e.group = parts[p].group[i / 3];
                }
            }
        std::vector<char> fixed(at.size(), 0);
        Ends ends;
        for(std::unordered_map<Key, Seen, HashKey>::const_iterator e = edges.begin(); e != edges.end(); ++e)
            if(e->second.triangles != 2)
            {
                fixed[e->first.a] = fixed[e->first.b] = 1;
                if(way.away((at[e->first.a] + at[e->first.b]) * 0.5f) < 390.0f || length(at[e->first.a] - at[e->first.b]) > 200.0f)
                    ends.add(at[e->first.a], at[e->first.b]);
            }
        for(size_t i = 0; i < normals.size(); ++i)
            normals[i] = unit(normals[i]);
        // The ground's is to look up, or "higher" would be lower, and from there each place follows its neighbour, the most
        // alike first: up the walls of a tube and along its roof, where it then looks down.
        {
            std::vector<std::vector<uint32_t> > next(at.size());
            for(std::unordered_map<Key, Seen, HashKey>::const_iterator e = edges.begin(); e != edges.end(); ++e)
                if(e->second.split)
                {
                    next[e->first.a].push_back(static_cast<uint32_t>(e->first.b));
                    next[e->first.b].push_back(static_cast<uint32_t>(e->first.a));
                }
            std::vector<uint32_t> seeds(at.size());
            for(size_t i = 0; i < seeds.size(); ++i)
                seeds[i] = static_cast<uint32_t>(i);
            std::sort(seeds.begin(), seeds.end(), [&](uint32_t a, uint32_t b)
            {
                const float x = fabsf(normals[a].y), y = fabsf(normals[b].y);
                return x != y ? x > y : a < b;
            });
            struct Step { float alike; uint32_t to, from; bool operator<(const Step& o) const { return alike != o.alike ? alike < o.alike : to != o.to ? to < o.to : from < o.from; } };
            std::vector<char> done(at.size(), 0);
            for(size_t s = 0; s < seeds.size(); ++s)
            {
                if(done[seeds[s]])
                    continue;
                std::priority_queue<Step> open;
                if(normals[seeds[s]].y < 0.0f)
                    normals[seeds[s]] = normals[seeds[s]] * -1.0f;
                done[seeds[s]] = 1;
                for(uint32_t at_ = seeds[s];;)
                {
                    for(size_t k = 0; k < next[at_].size(); ++k)
                        if(!done[next[at_][k]])
                            open.push(Step{fabsf(dot(normals[at_], normals[next[at_][k]])), next[at_][k], at_});
                    while(!open.empty() && done[open.top().to])
                        open.pop();
                    if(open.empty())
                        break;
                    const Step now = open.top();
                    open.pop();
                    if(dot(normals[now.to], normals[now.from]) < 0.0f)
                        normals[now.to] = normals[now.to] * -1.0f;
                    done[now.to] = 1;
                    at_ = now.to;
                }
            }
        }

        // Cut, a little less fine if that gives too many.
        std::vector<std::vector<Point> > finer(parts.size()), rougher(parts.size());
        size_t triangles = 0;
        for(int pass = 0; pass < 6; ++pass, fine *= 1.35f)
        {
            triangles = 0;
            for(size_t p = 0; p < parts.size() && triangles <= most; ++p)
            {
                finer[p].clear();
                rougher[p].clear();
                parts[p].made.clear();
                parts[p].coarseMade.clear();
                Cutter cutter = {way, fine, finer[p], rougher[p]};
                const std::vector<Corner>& in = parts[p].corners;
                for(size_t i = 0; i + 2 < in.size(); i += 3)
                {
                    Point t[3];
                    Edge e[3];
                    for(int k = 0; k < 3; ++k)
                    {
                        const uint32_t id = ids[p][i + k];
                        t[k].at = at[id];
                        t[k].normal = normals[id];
                        for(int c = 0; c < 3; ++c)
                            t[k].colour[c] = static_cast<float>(in[i + k].colour >> (24 - c * 8) & 255u);
                        t[k].u = in[i + k].u;
                        t[k].v = in[i + k].v;
                        t[k].fixed = fixed[id] != 0;
                        t[k].coarse = 0;
                        t[k].in[0] = t[k].in[1] = t[k].in[2] = 0.0f;
                        t[k].round = V3{0.0f, 0.0f, 0.0f};
                        const Seen& seen = edges[edgeOf(id, ids[p][i + (k + 1) % 3])];
                        e[k].split = seen.split;
                        e[k].fixed = seen.triangles != 2;
                        e[k].border = seen.border;
                    }
                    V3 round[3];
                    bool any = false;
                    for(int k = 0; k < 3; ++k)
                    {
                        const V3 none = {0.0f, 0.0f, 0.0f};
                        const Seen& seen = edges[edgeOf(ids[p][i + k], ids[p][i + (k + 1) % 3])];
                        round[k] = seen.triangles != 2 || seen.hard ? none : bulge(t[k].at, t[(k + 1) % 3].at, t[k].normal, t[(k + 1) % 3].normal);
                        any |= length(round[k]) > 0.0f;
                        for(int c = 0; c < 3; ++c)
                            t[k].part[c] = c == k ? 1.0f : 0.0f;
                    }
                    const size_t from[2] = {finer[p].size(), rougher[p].size()};
                    cutter.cut(t, e, 0, true);
                    // Along an edge this asks for nothing but the edge, so that both sides of it agree.
                    for(int level = 0; level < 2; ++level)
                    {
                        std::vector<Point>& points = level ? rougher[p] : finer[p];
                        for(size_t q = from[level]; any && q < points.size(); ++q)
                        {
                            Point& v = points[q];
                            v.round = round[0] * (4.0f * v.part[0] * v.part[1]) + round[1] * (4.0f * v.part[1] * v.part[2]) + round[2] * (4.0f * v.part[2] * v.part[0]);
                        }
                        (level ? parts[p].coarseMade : parts[p].made).push_back(static_cast<uint32_t>((points.size() - from[level]) / 3));
                    }
                }
                triangles += finer[p].size() / 3;
            }
            if(triangles <= most)
                break;
        }
        if(triangles > most)
            return 0;

        const V3 sun = unit(V3{sunAt[0], sunAt[1], sunAt[2]});
        size_t count[2] = {0, 0};
        Roof roof;
        const auto ice = [](const Part& part) { return part.deep > 0.0f && part.deep < 0.05f; };
        for(size_t p = 0; p < parts.size(); ++p)
            for(size_t i = 0; ice(parts[p]) && i + 2 < ids[p].size(); i += 3)
                roof.add(at[ids[p][i]], at[ids[p][i + 1]], at[ids[p][i + 2]]);
        for(int level = 0; level < 2; ++level)
        {
            const std::vector<std::vector<Point> >& points = level ? rougher : finer;
            // How far each place moves: what all the surfaces that meet there want, on average, so that no gap opens.
            struct Move { float sum; uint32_t count; bool fixed; V3 normal, flat, to, from; };
            std::unordered_map<Key, uint32_t, HashKey> known;
            known.reserve(level ? triangles / 3 : triangles);
            std::vector<Move> moves;
            moves.reserve(level ? triangles / 3 : triangles * 2 / 3);
            std::vector<std::vector<uint32_t> > which(parts.size());
            for(size_t p = 0; p < parts.size(); ++p)
            {
                const Part& part = parts[p];
                which[p].resize(points[p].size());
                for(size_t i = 0; i < points[p].size(); i += 3)
                {
                    const Point* const t = &points[p][i];
                    // How many pixels of the picture there are to a unit of the track.
                    float pixels = 0.0f;
                    if(part.deep > 0.0f && part.relief)
                        for(int k = 1; k < 3; ++k)
                            pixels = std::max(pixels, hypotf((t[k].u - t[0].u) * part.relief->w, (t[k].v - t[0].v) * part.relief->h) / std::max(length(t[k].at - t[0].at), 0.01f));
                    for(int k = 0; k < 3; ++k)
                    {
                        const Point& v = t[k];
                        const std::pair<std::unordered_map<Key, uint32_t, HashKey>::iterator, bool> got = known.insert(std::make_pair(bits(v.at), static_cast<uint32_t>(moves.size())));
                        if(got.second)
                        {
                            const V3 none = {0.0f, 0.0f, 0.0f};
                            const Move fresh = {0.0f, 0, false, unit(v.normal), none, v.at + v.round, v.at};
                            moves.push_back(fresh);
                        }
                        Move& m = moves[got.first->second];
                        which[p][i + k] = got.first->second;
                        ++m.count;
                        m.fixed |= v.fixed;
                        if(part.deep > 0.0f && part.relief)
                        {
                            // The level whose pixels are half as large as triangles are here. The place alone says so: a coarser
                            // version of the track has to come out the same where the two meet.
                            const float away = std::min(way.away(v.at), 400.0f), side = 2.2f * (1.0f + std::max(away - 45.0f, 0.0f) * 0.022f);
                            const int level = static_cast<int>(floorf(log2f(std::max(pixels * side * 0.5f, 1.0f)) + 0.5f));
                            // Wheels roll where the ground was, so what can be driven on moves little. Walls go back more than they come forward.
                            const float up = step(0.45f, 0.75f, m.normal.y), deep = part.deep + (std::min(part.deep, 0.45f) - part.deep) * up;
                            float much = deep * (height(*part.relief, v.u, v.v, level) - 0.25f * (1.0f - up));
                            if(part.deep > 1.5f)// rock: its picture is too small to show more than its grain
                                much += part.deep * 2.2f * (1.0f - up) * (crag(v.at) - 0.1f);
                            else if(part.deep >= 0.25f)
                                much += std::min(part.deep, 0.6f) * 0.9f * ((noise(v.at, 9.0f) - 0.5f) + 0.5f * (noise(v.at, 4.0f) - 0.5f));
                            else if(part.deep < 0.05f)// ice: water that froze as it ran
                                much += 0.55f * (noise(v.at, 17.0f) - 0.5f) + 0.22f * (noise(v.at, 7.5f) - 0.5f);
                            m.sum += much;
                        }
                    }
                }
            }
            for(size_t i = 0; i < moves.size(); ++i)
                if(!moves[i].fixed)
                {
                    const float free = ends.free(moves[i].from);
                    moves[i].to = moves[i].from + (moves[i].to - moves[i].from + moves[i].normal * (moves[i].sum / moves[i].count)) * free;
                }

            // The new surface's own direction, and how much more or less light that catches than the old one did.
            for(size_t p = 0; p < parts.size(); ++p)
                for(size_t i = 0; i + 2 < which[p].size(); i += 3)
                {
                    const uint32_t* const t = &which[p][i];
                    const V3 was = cross(points[p][i + 1].at - points[p][i].at, points[p][i + 2].at - points[p][i].at);
                    V3 is = cross(moves[t[1]].to - moves[t[0]].to, moves[t[2]].to - moves[t[0]].to);
                    if(dot(was, moves[t[0]].normal) < 0.0f)
                        is = is * -1.0f;
                    for(int k = 0; k < 3; ++k)
                        moves[t[k]].flat = moves[t[k]].flat + is;
                }
            for(size_t p = 0; p < parts.size(); ++p)
            {
                Part& part = parts[p];
                std::vector<Corner>& out = level ? part.coarse : part.corners;
                out.resize(points[p].size());
                count[level] += points[p].size() / 3;
                for(size_t i = 0; i < points[p].size(); ++i)
                {
                    const Move& m = moves[which[p][i]];
                    const Point& v = points[p][i];
                    Corner& c = out[i];
                    c.at[0] = m.to.x;
                    c.at[1] = m.to.y;
                    c.at[2] = m.to.z;
                    c.u = v.u;
                    c.v = v.v;
                    const V3 n = unit(m.flat);
                    const float more = part.deep > 0.0f && !m.fixed ? std::min(std::max(1.0f + 1.5f * (dot(n, sun) - dot(m.normal, sun)), 0.35f), 1.7f) : 1.0f;
                    c.colour = 255u;
                    for(int k = 0; k < 3; ++k)
                        c.colour |= static_cast<uint32_t>(std::min(std::max(v.colour[k] * more, 0.0f), 255.0f) + 0.5f) << (24 - k * 8);
                    c.normal = part.deep > 0.0f ? packed(n) : 0u;
                    if(level && ice(part))
                        c.normal |= static_cast<uint32_t>(roof.over(v.at) * 127.0f) << 24;
                }
            }
        }
        // Each of the finer corners, on the coarse surface.
        for(size_t p = 0; p < parts.size(); ++p)
        {
            Part& part = parts[p];
            part.far.resize(part.corners.size());
            for(size_t i = 0; i < part.far.size(); ++i)
            {
                const Point& v = finer[p][i];
                const Corner* const c = &part.coarse[v.coarse];
                double sum[3] = {0.0, 0.0, 0.0}, light[3] = {0.0, 0.0, 0.0};
                V3 n = {0.0f, 0.0f, 0.0f};
                for(int k = 0; k < 3; ++k)
                {
                    for(int a = 0; a < 3; ++a)
                    {
                        sum[a] += static_cast<double>(c[k].at[a]) * v.in[k];
                        light[a] += static_cast<double>(c[k].colour >> (24 - a * 8) & 255u) * v.in[k];
                    }
                    const V3 one = {static_cast<float>(static_cast<int8_t>(c[k].normal)), static_cast<float>(static_cast<int8_t>(c[k].normal >> 8)), static_cast<float>(static_cast<int8_t>(c[k].normal >> 16))};
                    n = n + one * v.in[k];
                }
                Far& f = part.far[i];
                f.colour = 255u;
                for(int a = 0; a < 3; ++a)
                {
                    f.at[a] = static_cast<float>(sum[a]);
                    f.colour |= static_cast<uint32_t>(light[a] + 0.5) << (24 - a * 8);
                }
                f.normal = part.deep > 0.0f ? packed(n) : 0u;
                if(ice(part))
                {
                    float closed = 0.0f;
                    for(int k = 0; k < 3; ++k)
                        closed += static_cast<float>(c[k].normal >> 24) * v.in[k];
                    f.normal |= static_cast<uint32_t>(closed + 0.5f) << 24;
                    part.corners[i].normal |= static_cast<uint32_t>(closed + 0.5f) << 24;
                }
            }
        }
        coarseCount = count[1];
        return count[0];
    }

    float deepOf(const char* texture)
    {
        // The first word that fits counts.
        static const struct { const char* word; float deep; } kWords[] = {
            {"plaza", 0.0f}, {"groundfloor", 0.0f}, {"waterfall", 0.0f}, {"raceline", 0.32f}, {"dam_cracked", 0.32f}, {"dam_top", 0.28f}, {"tx_grav.", 0.4f}, {"tx_grav_", 0.4f},
            {"railway", 0.35f}, {"slime", 0.3f}, {"footpath", 0.18f}, {"bridge_ground", 0.14f}, {"bridge_left", 0.14f}, {"bridge_right", 0.14f}, {"bridge_blend", 0.14f}, {"tunnel_inner_wall", 0.5f},
            {"window", 0.0f}, {"sign", 0.0f}, {"_ice.", 0.02f}, {"_iced", 0.1f}, {"bridge", 0.0f}, {"wood", 0.0f}, {"steel", 0.0f}, {"sky", 0.0f}, {"walls mud", 0.0f}, {"lights", 0.0f},
            {"rubble", 1.0f}, {"snow_cliff", 1.8f}, {"cliff", 3.6f}, {"redrock", 3.6f}, {"rock_wall", 2.6f}, {"mine_wall", 1.6f}, {"dirtwall", 2.0f}, {"cave_rock", 2.6f}, {"rock", 2.6f},
            {"mud_road", 0.35f}, {"dirt_road", 0.35f}, {"road_gravel", 0.35f}, {"trashed", 0.22f}, {"swamp_road", 0.25f}, {"roadtiled", 0.2f}, {"roadsection", 0.2f}, {"roadend", 0.2f},
            {"road", 0.16f}, {"startline", 0.2f}, {"bitumen", 0.12f}, {"snow", 0.8f}, {"sand", 0.55f}, {"gravel", 0.4f}, {"grav2", 0.4f}, {"mud", 0.45f}, {"dirt", 0.4f}, {"ore", 0.5f},
            {"ringies", 0.4f}, {"tunnel_ground", 0.25f}, {"warze", 0.4f}, {"middle_final", 0.3f}, {"outer_final", 0.3f}, {"inside2p", 0.3f}, {"grass", 0.4f}, {"bark", 0.3f}, {"ditch", 0.6f},
            {"brick", 0.3f}, {"retainning_wall", 0.35f}, {"wall_back", 0.28f}, {"wall_left", 0.28f}, {"opensewer_wall", 0.3f}, {"divider", 0.2f}, {"feral_tunnel", 0.4f}, {"tunnel_wall", 0.2f},
            {"concrete", 0.18f}, {"cement", 0.18f}, {"sidewalk", 0.14f}, {"pavement", 0.14f}, {"carpark", 0.14f}, {"startfinish", 0.14f}, {"loadingzone", 0.14f}, {"sewer", 0.16f}, {"ground", 0.16f},
            {"slate", 0.2f}, {"hs_walls", 0.15f}, {"shp_wall", 0.15f}, {"supportwall", 0.2f}, {"support_wall", 0.2f}};
        std::string name;
        for(size_t i = 0; texture[i]; ++i)
            name += static_cast<char>(tolower(static_cast<unsigned char>(texture[i])));
        for(size_t i = 0; i < sizeof(kWords) / sizeof(kWords[0]); ++i)
            if(name.find(kWords[i].word) != std::string::npos)
                return kWords[i].deep;
        return 0.0f;
    }
}

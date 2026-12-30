#ifndef WII_TRACK_PIECES_H
#define WII_TRACK_PIECES_H
// Cuts triangles into pieces that lie close together, and each piece into strips, in the form the GPU replays.
// Pieces out of the picture are then left out, and corners that triangles share are sent once.
#include <algorithm>
#include <math.h>
#include <string.h>
#include <unordered_map>
#include <vector>

namespace WiiGX
{
    struct TrackCorner { float position[3]; unsigned char colour[4]; float uv[2]; };// as the GPU reads it, 24 bytes

    struct TrackPiece
    {
        unsigned int start, size;// bytes in the list
        float middle[3], half[3];
    };

    class TrackCutter
    {
    public:
        std::vector<unsigned char> bytes;
        std::vector<TrackPiece> pieces;
        unsigned int cornersSent;

        TrackCutter() : cornersSent(0) {}

        // keepWhole: the order of the triangles matters, as in see-through parts.
        void cut(const std::vector<TrackCorner>& corners, bool keepWhole)
        {
            mCorners = &corners;
            std::vector<unsigned int> all(corners.size() / 3u);
            for(size_t i = 0; i < all.size(); ++i)
                all[i] = static_cast<unsigned int>(i);
            if(all.empty())
                return;
            if(keepWhole)
            {
                const unsigned int start = open();
                for(size_t first = 0; first < all.size(); first += kMost)
                {
                    const size_t n = std::min(all.size() - first, static_cast<size_t>(kMost));
                    header(0x90, n * 3u);
                    for(size_t i = 0; i < n * 3u; ++i)
                        corner(corners[first * 3u + i]);
                }
                close(start, &all[0], all.size());
            }
            else
                split(&all[0], all.size());
        }

    private:
        enum { kPiece = 160, kMost = 20000 };
        const std::vector<TrackCorner>* mCorners;

        const TrackCorner& at(unsigned int triangle, int c) const { return (*mCorners)[triangle * 3u + c]; }

        void bounds(const unsigned int* t, size_t n, float low[3], float high[3]) const
        {
            for(int k = 0; k < 3; ++k)
                low[k] = high[k] = at(t[0], 0).position[k];
            for(size_t i = 0; i < n; ++i)
                for(int c = 0; c < 3; ++c)
                    for(int k = 0; k < 3; ++k)
                    {
                        low[k] = std::min(low[k], at(t[i], c).position[k]);
                        high[k] = std::max(high[k], at(t[i], c).position[k]);
                    }
        }

        void split(unsigned int* t, size_t n)
        {
            if(n <= kPiece)
            {
                strips(t, n);
                return;
            }
            float low[3], high[3];
            bounds(t, n, low, high);
            int axis = 0;
            for(int k = 1; k < 3; ++k)
                if(high[k] - low[k] > high[axis] - low[axis])
                    axis = k;
            std::nth_element(t, t + n / 2u, t + n, [&](unsigned int a, unsigned int b)
            {
                const float pa = at(a, 0).position[axis] + at(a, 1).position[axis] + at(a, 2).position[axis];
                const float pb = at(b, 0).position[axis] + at(b, 1).position[axis] + at(b, 2).position[axis];
                return pa != pb ? pa < pb : a < b;
            });
            split(t, n / 2u);
            split(t + n / 2u, n - n / 2u);
        }

        unsigned int open() const { return static_cast<unsigned int>(bytes.size()); }

        void close(unsigned int start, const unsigned int* t, size_t n)
        {
            while(bytes.size() & 31u)
                bytes.push_back(0);// does nothing
            TrackPiece piece;
            piece.start = start;
            piece.size = static_cast<unsigned int>(bytes.size()) - start;
            float low[3], high[3];
            bounds(t, n, low, high);
            for(int k = 0; k < 3; ++k)
            {
                piece.middle[k] = (low[k] + high[k]) * 0.5f;
                piece.half[k] = (high[k] - low[k]) * 0.5f + 0.01f;
            }
            pieces.push_back(piece);
        }

        void header(unsigned char kind, size_t count)
        {
            bytes.push_back(static_cast<unsigned char>(kind | 1u));// vertex format 1
            bytes.push_back(static_cast<unsigned char>(count >> 8));
            bytes.push_back(static_cast<unsigned char>(count));
            cornersSent += static_cast<unsigned int>(count);
        }

        void corner(const TrackCorner& c)
        {
            const size_t end = bytes.size();
            bytes.resize(end + sizeof(TrackCorner));
            memcpy(&bytes[end], &c, sizeof(TrackCorner));
        }

        struct Hash
        {
            size_t operator()(const TrackCorner& c) const
            {
                unsigned int words[6], h = 2166136261u;
                memcpy(words, &c, sizeof(words));
                for(int i = 0; i < 6; ++i)
                    h = (h ^ words[i]) * 16777619u, h ^= h >> 15;
                return h;
            }
        };
        struct Same { bool operator()(const TrackCorner& a, const TrackCorner& b) const { return memcmp(&a, &b, sizeof(a)) == 0; } };

        // The next unused triangle on the side a-b; its third corner.
        int beside(const std::vector<std::vector<unsigned short> >& uses, const std::vector<int>& id, const std::vector<char>& used,
            int a, int b, int& third) const
        {
            const std::vector<unsigned short>& near = uses[a];
            for(size_t i = 0; i < near.size(); ++i)
            {
                const int t = near[i];
                if(used[t])
                    continue;
                for(int c = 0; c < 3; ++c)
                {
                    const int p = id[t * 3 + c], q = id[t * 3 + (c + 1) % 3];
                    if((p == a && q == b) || (p == b && q == a))
                    {
                        third = id[t * 3 + (c + 2) % 3];
                        return t;
                    }
                }
            }
            return -1;
        }

        void strips(const unsigned int* t, size_t n)
        {
            // Both sides of a triangle are drawn, so a strip may run either way round.
            std::unordered_map<TrackCorner, int, Hash, Same> known;
            std::vector<const TrackCorner*> unique;
            std::vector<int> id(n * 3u);
            for(size_t i = 0; i < n * 3u; ++i)
            {
                const TrackCorner& c = at(t[i / 3u], static_cast<int>(i % 3u));
                const std::pair<std::unordered_map<TrackCorner, int, Hash, Same>::iterator, bool> put =
                    known.insert(std::make_pair(c, static_cast<int>(unique.size())));
                if(put.second)
                    unique.push_back(&c);
                id[i] = put.first->second;
            }
            std::vector<std::vector<unsigned short> > uses(unique.size());
            std::vector<char> used(n, 0);
            for(size_t i = 0; i < n; ++i)
                if(id[i * 3] == id[i * 3 + 1] || id[i * 3] == id[i * 3 + 2] || id[i * 3 + 1] == id[i * 3 + 2])
                    used[i] = 1;// nothing to see
                else
                    for(int c = 0; c < 3; ++c)
                        uses[id[i * 3 + c]].push_back(static_cast<unsigned short>(i));

            const unsigned int start = open();
            std::vector<int> singles, strip, best;
            std::vector<int> taken, bestTaken;
            for(size_t first = 0; first < n; ++first)
            {
                if(used[first])
                    continue;
                best.clear();
                for(int turn = 0; turn < 3; ++turn)
                {
                    strip.clear();
                    taken.clear();
                    for(int c = 0; c < 3; ++c)
                        strip.push_back(id[first * 3 + (turn + c) % 3]);
                    taken.push_back(static_cast<int>(first));
                    used[first] = 1;
                    // On from its end, then the same from its start.
                    for(int way = 0; way < 2; ++way)
                    {
                        int third = 0, next;
                        while((next = beside(uses, id, used, strip[strip.size() - 2], strip[strip.size() - 1], third)) >= 0)
                        {
                            used[next] = 1;
                            taken.push_back(next);
                            strip.push_back(third);
                        }
                        std::reverse(strip.begin(), strip.end());
                    }
                    for(size_t i = 0; i < taken.size(); ++i)
                        used[taken[i]] = 0;
                    if(strip.size() > best.size())
                    {
                        best = strip;
                        bestTaken = taken;
                    }
                }
                for(size_t i = 0; i < bestTaken.size(); ++i)
                    used[bestTaken[i]] = 1;
                if(best.size() == 3u)
                    singles.insert(singles.end(), best.begin(), best.end());
                else
                {
                    header(0x98, best.size());
                    for(size_t i = 0; i < best.size(); ++i)
                        corner(*unique[best[i]]);
                }
            }
            if(!singles.empty())
            {
                header(0x90, singles.size());
                for(size_t i = 0; i < singles.size(); ++i)
                    corner(*unique[singles[i]]);
            }
            if(bytes.size() > start)
                close(start, t, n);
        }
    };
}
#endif

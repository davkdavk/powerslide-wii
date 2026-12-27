// Dumps the results of every rotation/matrix operation the game relies on, over
// a deterministic set of inputs. Built twice by run_math_test.sh: once against
// the Wii OGRE stubs, once against a real OGRE install. compare_math.py then
// checks the two outputs agree.
#include <cstdio>
#include <cmath>
#ifdef REAL_OGRE
#include <OgreVector3.h>
#include <OgreQuaternion.h>
#include <OgreMatrix3.h>
#include <OgreMatrix4.h>
#include <OgreMath.h>
static float rad(const Ogre::Radian& r) { return r.valueRadians(); }
static Ogre::Matrix3 inv3(const Ogre::Matrix3& m) { return m.Inverse(); }
#else
#include "OgreSceneManager.h"
static float rad(const Ogre::Radian& r) { return r.valueRadians; }
static Ogre::Matrix3 inv3(const Ogre::Matrix3& m) { return m.inverse(); }
#endif
using namespace Ogre;

static unsigned gState = 12345;
static float rnd() { gState = gState * 1103515245u + 12345u; return ((gState >> 16) & 0x7fff) / 16383.5f - 1.0f; }
static Vector3 rv(float s) { float a = rnd(), b = rnd(), c = rnd(); return Vector3(a * s, b * s, c * s); }

static void p(const char* n, float a) { printf("%s %.6f\n", n, a); }
static void p(const char* n, const Vector3& v) { printf("%s %.6f %.6f %.6f\n", n, v.x, v.y, v.z); }
static void p(const char* n, const Quaternion& q) { printf("%s %.6f %.6f %.6f %.6f\n", n, q.w, q.x, q.y, q.z); }
static void p(const char* n, const Matrix3& m)
{ printf("%s", n); for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) printf(" %.6f", m[r][c]); printf("\n"); }
static void p(const char* n, const Matrix4& m)
{ printf("%s", n); for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) printf(" %.6f", m[r][c]); printf("\n"); }

static Quaternion rq() { Vector3 a = rv(1.0f); a.normalise(); Quaternion q; q.FromAngleAxis(Radian(rnd() * 3.1f), a); return q; }

int main()
{
    for (int i = 0; i < 2000; ++i)
    {
        Quaternion a = rq(), b = rq();
        Vector3 v = rv(100.0f), pos = rv(1000.0f), scl(1.5f + rnd(), 1.5f + rnd(), 1.5f + rnd());
        p("rotate", a * v);
        p("compose", a * b);
        p("inverse", a.Inverse());
        Matrix3 ma, mb; a.ToRotationMatrix(ma); b.ToRotationMatrix(mb);
        p("tomatrix", ma);
        p("mat3vec", ma * v);
        p("mat3mul", ma * mb);
        p("mat3inv", inv3(ma));
        Quaternion back; back.FromRotationMatrix(ma); p("frommatrix", back);
        Vector3 ax(ma[0][0], ma[1][0], ma[2][0]), ay(ma[0][1], ma[1][1], ma[2][1]), az(ma[0][2], ma[1][2], ma[2][2]);
        Quaternion fa; fa.FromAxes(ax, ay, az); p("fromaxes", fa);
        Radian ang; Vector3 axis; a.ToAngleAxis(ang, axis); p("angle", rad(ang)); p("axis", axis);
        p("slerp", Quaternion::Slerp(0.5f + 0.5f * rnd(), a, b));
        p("slerpnear", Quaternion::Slerp(0.3f, a, a));
        Matrix4 m; m.makeTransform(pos, scl, a); p("transform", m);
        p("mat4vec", m * v);
        p("mat4inv", m.inverse());
        Matrix4 rigid; rigid.makeTransform(pos, Vector3(1, 1, 1), a); p("extract", rigid.extractQuaternion());
        rigid = mb; p("assign3", rigid);
        p("rotto", v.getRotationTo(pos));
    }
    p("opposite", Vector3(0, 0, 5).getRotationTo(Vector3(0, 0, -2)));
    p("oppositeX", Vector3(5, 0, 0).getRotationTo(Vector3(-2, 0, 0)));
    Radian z; Vector3 zx; Quaternion().ToAngleAxis(z, zx); p("ident", rad(z)); p("identaxis", zx);
    return 0;
}

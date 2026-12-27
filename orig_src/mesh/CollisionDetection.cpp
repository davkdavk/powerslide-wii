
#include "CollisionDetection.h"
#include "../WiiProfile.h"

void CollisionDetection::init(const DE2::DE2_File& de2File)
{
    mNodes.clear();
    mPartRoots.clear();
    for(size_t q = 0; q < de2File.CollisionInfo_Parts.size(); ++q)
    {
        mPartRoots.push_back(static_cast<int>(mNodes.size()));
        addNodes(de2File.CollisionInfo_Parts[q]);
    }
    assert(de2File.CollisionInfo_Global.size() == 1);
    assert(de2File.CollisionInfo_Global[0].subparts.size() == 1);
    mRoot = static_cast<int>(mNodes.size());
    if(!mPartRoots.empty() && !de2File.CollisionInfo_Global.empty() && !de2File.CollisionInfo_Global[0].subparts.empty())
        addNodes(de2File.CollisionInfo_Global[0].subparts[0]);

    mDataParts = de2File.Data_Parts;
    mDataVertexes = de2File.Data_Vertexes;
    mDataTextureCoord = de2File.Data_Texture_Coord;
    mDataTerrans = de2File.Data_TerranName;

    for(size_t q = 0; q < mDataParts.size(); ++q)
    {
        mDataParts[q].Data_NormalsPerTri.resize(mDataParts[q].Data_Triangles.size());

        for(size_t w = 0; w < mDataParts[q].Data_Triangles.size(); ++w)
        {
            Ogre::Vector3 pointA = convert(mDataVertexes[mDataParts[q].Data_Triangles[w].v0]);
            Ogre::Vector3 pointB = convert(mDataVertexes[mDataParts[q].Data_Triangles[w].v1]);
            Ogre::Vector3 pointC = convert(mDataVertexes[mDataParts[q].Data_Triangles[w].v2]);
            Ogre::Vector3 normal = Ogre::Vector3(pointC - pointA).crossProduct(Ogre::Vector3(pointB - pointA));
            normal.normalise();
            mDataParts[q].Data_NormalsPerTri[w].x = normal.x;
            mDataParts[q].Data_NormalsPerTri[w].y = normal.y;
            mDataParts[q].Data_NormalsPerTri[w].z = normal.z;
        }
    }
}

// A node is followed by everything below it, so a search walks forward through one
// array: to the next node to go down, to mNext to leave a branch out.
void CollisionDetection::addNodes(const DE2::DE2_CollisionInfo& info)
{
    const size_t index = mNodes.size();
    CollisionNode node;
    node.mAABB = info.aabb;
    node.mNext = 0;
    node.mIndex = info.triIndex;
    node.mIsLeaf = info.subparts.empty();
    mNodes.push_back(node);
    for(size_t q = 0; q < info.subparts.size(); ++q)
        addNodes(info.subparts[q]);
    mNodes[index].mNext = static_cast<int>(mNodes.size());
}

void CollisionDetection::performCollisionDetection(const Ogre::Vector3& pos, const Ogre::Vector3& coreBaseGlobal, Ogre::Real collisionDistance)
{
    WiiProfile::Scope profile(WiiProfile::Collision);
    mFoundCollisions.clear();
    if(mNodes.empty() || static_cast<size_t>(mRoot) >= mNodes.size())
        return;
    mFoundCollisions.reserve(64);

    mMaxDistanceSqr = collisionDistance * collisionDistance;

    // The box of the whole track is not compared.
    broadSearch(mRoot + 1, mNodes[mRoot].mNext, pos);

    for(size_t q = 0; q < mFoundCollisions.size(); ++q)
    {
        Ogre::Vector3 someVector = (coreBaseGlobal - mFoundCollisions[q].mPointA);
        mFoundCollisions[q].mIsFarFromCoreBase = (someVector.dotProduct(mFoundCollisions[q].mNormal)) <= 0.0f;
    }
}

bool CollisionDetection::collideSphere(const Ogre::Vector3& spherePos, Ogre::Real radius, Ogre::Real tol,
                                       const Ogre::Vector3& averagedPos, Ogre::Real averageLen,
                                       size_t& foundIndex,
                                       Ogre::Real& minDist) const
{
    WiiProfile::Scope profile(WiiProfile::Collision);
    bool isFound = false;

    mFoundCollisionsSpheres.clear();
    mFoundCollisionsSpheres.reserve(10);

    minDist = tol;

    for(size_t q = 0; q < mFoundCollisions.size(); ++q)
    {
        FoundCollision& found = mFoundCollisions[q];
        if(!found.mIsFarFromCoreBase && !checkAverage(averagedPos, averageLen, found))
        {
            Ogre::Real res = collide(spherePos, radius, found);

            if(res < 0.0f)
            {
                found.mDistance = res;
                mFoundCollisionsSpheres.push_back(q);
            }

            if(absLess(res, minDist))
            {
                minDist = res;
                isFound = true;
                foundIndex = q;
            }

        }
    }

    return isFound;
}

const FoundCollision& CollisionDetection::getCollision(size_t index) const
{
    assert(index < mFoundCollisions.size());

    return mFoundCollisions[index];
}

const std::vector<size_t>& CollisionDetection::getArrayOfCollisions() const
{
    return mFoundCollisionsSpheres;
}

void CollisionDetection::getGeoverts(short partIndex, short triangleIndex, Ogre::Vector3& pA, Ogre::Vector3& pC, Ogre::Vector3& pB) const
{
    pA = convert(mDataVertexes[mDataParts[partIndex].Data_Triangles[triangleIndex].v0]);
    pC = convert(mDataVertexes[mDataParts[partIndex].Data_Triangles[triangleIndex].v1]);
    pB = convert(mDataVertexes[mDataParts[partIndex].Data_Triangles[triangleIndex].v2]);
}

void CollisionDetection::getGeoverts(const FoundCollision& collision, Ogre::Vector3& pA, Ogre::Vector3& pC, Ogre::Vector3& pB) const
{
    pA = collision.mPointA;
    pC = collision.mPointC;
    pB = collision.mPointB;
}

void CollisionDetection::getGeovertsTexture(const FoundCollision& collision, Ogre::Vector2& tA, Ogre::Vector2& tC, Ogre::Vector2& tB) const
{
    tA = convert(mDataTextureCoord[mDataParts[collision.mPartIndex].Data_Triangles[collision.mTriangleIndex].t0]);
    tC = convert(mDataTextureCoord[mDataParts[collision.mPartIndex].Data_Triangles[collision.mTriangleIndex].t1]);
    tB = convert(mDataTextureCoord[mDataParts[collision.mPartIndex].Data_Triangles[collision.mTriangleIndex].t2]);
}

const std::string& CollisionDetection::getTerrainName(const FoundCollision& collision) const
{
    return mDataTerrans[mDataParts[collision.mPartIndex].Data_Triangles[collision.mTriangleIndex].hz1];
}

bool CollisionDetection::checkAverage(const Ogre::Vector3& averagedPos, Ogre::Real averageLen, const FoundCollision& found) const
{
    const DE2::AABB& aabb = found.mNode->mAABB;

    return  averagedPos.x - aabb.min.x + averageLen < 0.0f ||
            averagedPos.z - aabb.min.z + averageLen < 0.0f ||
            aabb.max.x - averagedPos.x + averageLen < 0.0f ||
            aabb.max.z - averagedPos.z + averageLen < 0.0f ||
            averagedPos.y - aabb.min.y + averageLen < 0.0f ||
            aabb.max.y - averagedPos.y + averageLen < 0.0f;
}

Ogre::Real CollisionDetection::collide(const Ogre::Vector3& spherePos, Ogre::Real radius, const FoundCollision& found) const
{
    //similar?
    //http://realtimecollisiondetection.net/blog/?p=103
    WiiProfile::count(WiiProfile::SphereTests);
    Ogre::Real res = 1.0e20f;

    const Ogre::Vector3& pointA = found.mPointA;
    const Ogre::Vector3& pointC = found.mPointC;
    const Ogre::Vector3& pointB = found.mPointB;

    Ogre::Vector3 diffA = spherePos - pointA;
    Ogre::Real dotDiffA_N = diffA.dotProduct(found.mNormal);
    if(dotDiffA_N <= radius)
    {
        Ogre::Vector3 absNorm = found.mNormal;
        absNorm.x = Ogre::Math::Abs(absNorm.x);
        absNorm.y = Ogre::Math::Abs(absNorm.y);
        absNorm.z = Ogre::Math::Abs(absNorm.z);

        Ogre::Vector3 projNorm = dotDiffA_N * found.mNormal;
        Ogre::Vector3 diffProjNorm = spherePos - projNorm;

        Ogre::Real param_1, param_11, param_111, param_1111;
        Ogre::Real param_2, param_22, param_222, param_2222;
        Ogre::Real param_3, param_33, param_33_1, param_333, param_3333;

        if(absNorm.x > absNorm.y && absNorm.x > absNorm.z)//absNorm.x is maximum
        {
            if(found.mNormal.x >= 0.0f)
            {
                param_1 = diffProjNorm.y - pointB.y;
                param_11 = pointC.z - pointB.z;
                param_111 = diffProjNorm.z - pointB.z;
                param_1111 = pointC.y - pointB.y;

                param_2 = diffProjNorm.z - pointC.z;
                param_222 = diffProjNorm.y - pointC.y;
                param_2222 = pointA.z - pointC.z;

                param_3 = diffProjNorm.y - pointA.y;
                param_33 = diffProjNorm.z - pointA.z;
                param_333 = pointA.y - pointC.y;
                param_33_1 = pointB.z - pointA.z;
                param_3333 = pointB.y - pointA.y;
            }
            else
            {
                param_1 = diffProjNorm.z - pointB.z;
                param_11 = pointC.y - pointB.y;
                param_111 = diffProjNorm.y - pointB.y;
                param_1111 = pointC.z - pointB.z;

                param_2 = diffProjNorm.y - pointC.y;
                param_222 = diffProjNorm.z - pointC.z;
                param_2222 = pointA.y - pointC.y;

                param_3 = diffProjNorm.z - pointA.z;
                param_33 = diffProjNorm.y - pointA.y;
                param_333 = pointA.z - pointC.z;
                param_33_1 = pointB.y - pointA.y;
                param_3333 = pointB.z - pointA.z;
            }
        }
        else
        {
            if(absNorm.y <= absNorm.z)//absNorm.z is maximum
            {
                if(found.mNormal.z <= 0.0f)
                {
                    param_1 = diffProjNorm.y - pointB.y;
                    param_11 = pointC.x - pointB.x;
                    param_111 = diffProjNorm.x - pointB.x;
                    param_1111 = pointC.y - pointB.y;

                    param_2 = diffProjNorm.x - pointC.x;
                    param_222 = diffProjNorm.y - pointC.y;
                    param_2222 = pointA.x - pointC.x;

                    param_3 = diffProjNorm.y - pointA.y;
                    param_33 = diffProjNorm.x - pointA.x;
                    param_333 = pointA.y - pointC.y;
                    param_33_1 = pointB.x - pointA.x;
                    param_3333 = pointB.y - pointA.y;
                }
                else
                {
                    param_1 = diffProjNorm.x - pointB.x;
                    param_11 = pointC.y - pointB.y;
                    param_111 = diffProjNorm.y - pointB.y;
                    param_1111 = pointC.x - pointB.x;

                    param_2 = diffProjNorm.y - pointC.y;
                    param_222 = diffProjNorm.x - pointC.x;
                    param_2222 = pointA.y - pointC.y;

                    param_3 = diffProjNorm.x - pointA.x;
                    param_33 = diffProjNorm.y - pointA.y;
                    param_333 = pointA.x - pointC.x;
                    param_33_1 = pointB.y - pointA.y;
                    param_3333 = pointB.x - pointA.x;
                }
            }
            else//absNorm.y is maximum
            {
                if(found.mNormal.y <= 0.0f)
                {
                    param_1 = diffProjNorm.x - pointB.x;
                    param_11 = pointC.z - pointB.z;
                    param_111 = diffProjNorm.z - pointB.z;
                    param_1111 = pointC.x - pointB.x;

                    param_2 = diffProjNorm.z - pointC.z;
                    param_222 = diffProjNorm.x - pointC.x;
                    param_2222 = pointA.z - pointC.z;

                    param_3 = diffProjNorm.x - pointA.x;
                    param_33 = diffProjNorm.z - pointA.z;
                    param_333 = pointA.x - pointC.x;
                    param_33_1 = pointB.z - pointA.z;
                    param_3333 = pointB.x - pointA.x;
                }
                else
                {
                    param_1 = diffProjNorm.z - pointB.z;
                    param_11 = pointC.x - pointB.x;
                    param_111 = diffProjNorm.x - pointB.x;
                    param_1111 = pointC.z - pointB.z;

                    param_2 = diffProjNorm.x - pointC.x;
                    param_222 = diffProjNorm.z - pointC.z;
                    param_2222 = pointA.x - pointC.x;

                    param_3 = diffProjNorm.z - pointA.z;
                    param_33 = diffProjNorm.x - pointA.x;
                    param_333 = pointA.z - pointC.z;
                    param_33_1 = pointB.x - pointA.x;
                    param_3333 = pointB.z - pointA.z;
                }
            }
        }

        param_22 = -param_333;

        size_t param_A = 0, param_B = 0, param_C = 0;

        if((param_3 * param_33_1 + param_33 * -param_3333) <= 0.0f) param_A = 1;
        if((param_1 * param_11 + param_111 * -param_1111) <= 0.0f) param_B = 2;
        if((param_2 * param_22 + param_222 * param_2222) <= 0.0f) param_C = 4;

        size_t param = param_A | param_B | param_C;
        Ogre::Real dotP = 0.0f;
        Ogre::Real radiusSqr = radius * radius;
        bool calced = false;
        switch(param)
        {
        case 1 :
            dotP = diffDotP(diffProjNorm, pointC);
            calced = true;
            break;
        case 2 :
            dotP = diffDotP(diffProjNorm, pointA);
            calced = true;
            break;
        case 3 :
            dotP = diffDotP(diffProjNorm, pointC, pointA);
            calced = true;
            break;
        case 4 :
            dotP = diffDotP(diffProjNorm, pointB);
            calced = true;
            break;
        case 5 :
            dotP = diffDotP(diffProjNorm, pointB, pointC);
            calced = true;
            break;
        case 6 :
            dotP = diffDotP(diffProjNorm, pointA, pointB);
            calced = true;
            break;
        case 7 :
            res = dotDiffA_N - radius;
            break;
        }

        if(calced)
        {
            if(dotP < radiusSqr) res = dotDiffA_N - Ogre::Math::Sqrt(radiusSqr - dotP);
        }

    }

    return res;
}

bool CollisionDetection::absLess(Ogre::Real found, Ogre::Real tol) const
{
    bool res = false;

    if(tol >= 0.0f)
    {
        if(found < tol)
            res = true;
    }
    else if(found < 0.0f && found > tol)
    {
        res = true;
    }

    return res;
}

Ogre::Real CollisionDetection::diffDotP(const Ogre::Vector3& diffProjNorm, const Ogre::Vector3& point) const
{
    Ogre::Vector3 diff = diffProjNorm - point;

    return diff.squaredLength();
}

Ogre::Real CollisionDetection::diffDotP(const Ogre::Vector3& diffProjNorm, const Ogre::Vector3& point, const Ogre::Vector3& point2) const
{
    Ogre::Vector3 diff = diffProjNorm - point;
    Ogre::Vector3 diffP = point2 - point;

    Ogre::Real dotPoints = diff.dotProduct(diffP);

    return diff.squaredLength() - dotPoints * dotPoints / diffP.squaredLength();
}

Ogre::Vector3 CollisionDetection::convert(const DE2::DE2_Vertex& val) const
{
    return Ogre::Vector3(val.x, val.y, val.z);
}

Ogre::Vector2 CollisionDetection::convert(const DE2::DE2_TextureCoord& val) const
{
    return Ogre::Vector2(val.uv, val.uw);
}

// Squared distance to the box, against the search distance. As in the PC version the
// distance along z replaces the one along y.
inline bool CollisionDetection::isNear(const DE2::AABB& aabb, const Ogre::Vector3& pos) const
{
    WiiProfile::count(WiiProfile::TreeNodes);
    Ogre::Real x = 0.0f, y = 0.0f;
    if(pos.x - aabb.min.x < 0.0f) x = pos.x - aabb.min.x;
    if(aabb.max.x - pos.x < 0.0f) x = aabb.max.x - pos.x;
    if(x * x > mMaxDistanceSqr)
        return false;
    if(pos.y - aabb.min.y < 0.0f) y = pos.y - aabb.min.y;
    if(aabb.max.y - pos.y < 0.0f) y = aabb.max.y - pos.y;
    if(pos.z - aabb.min.z < 0.0f) y = pos.z - aabb.min.z;
    if(aabb.max.z - pos.z < 0.0f) y = aabb.max.z - pos.z;
    return mMaxDistanceSqr >= x * x + y * y;
}

void CollisionDetection::broadSearch(int node, int end, const Ogre::Vector3& pos)
{
    while(node < end)
    {
        const CollisionNode& info = mNodes[node];
        if(!isNear(info.mAABB, pos))
        {
            node = info.mNext;
            continue;
        }
        if(info.mIsLeaf && info.mIndex != -1)
        {
            const int root = mPartRoots[info.mIndex];
            narrowSearch(root + 1, mNodes[root].mNext, pos, info.mIndex);
        }
        ++node;
    }
}

void CollisionDetection::narrowSearch(int node, int end, const Ogre::Vector3& pos, short partIndex)
{
    const DE2::DE2_Part& part = mDataParts[partIndex];
    while(node < end)
    {
        const CollisionNode& info = mNodes[node];
        if(!isNear(info.mAABB, pos))
        {
            node = info.mNext;
            continue;
        }
        if(info.mIsLeaf)
        {
            WiiProfile::count(WiiProfile::Triangles);
            const DE2::DE2_Triangle& triangle = part.Data_Triangles[info.mIndex];
            FoundCollision foundCollision;
            foundCollision.mNode = &info;
            foundCollision.mPartIndex = partIndex;
            foundCollision.mTriangleIndex = info.mIndex;
            foundCollision.mNormal = convert(part.Data_NormalsPerTri[info.mIndex]);
            foundCollision.mPointA = convert(mDataVertexes[triangle.v0]);
            foundCollision.mPointC = convert(mDataVertexes[triangle.v1]);
            foundCollision.mPointB = convert(mDataVertexes[triangle.v2]);
            mFoundCollisions.push_back(foundCollision);
        }
        ++node;
    }
}

bool CollisionDetection::performPointCollisionDetection(const Ogre::Ray& ray,
    Ogre::Vector3& collisionPoint,
    short& partIndex, short& triangleIndex)
{
    WiiProfile::Scope profile(WiiProfile::Collision);
    if(mNodes.empty() || static_cast<size_t>(mRoot) >= mNodes.size())
        return false;

    mPointCollisionFound = false;
    mPointCollisionWeight = 1.0f;
    mPointDiffSqrLen = ray.getDirection().squaredLength();

    Ogre::Vector3 dirRecip = Ogre::Vector3::ZERO;
    if(ray.getDirection().x != 0.0f)
        dirRecip.x = 1.0f / ray.getDirection().x;
    if(ray.getDirection().y != 0.0f)
        dirRecip.y = 1.0f / ray.getDirection().y;
    if(ray.getDirection().z != 0.0f)
        dirRecip.z = 1.0f / ray.getDirection().z;

    if(mPointDiffSqrLen > 0.0f)
    {
        pointSearch(mRoot, mNodes[mRoot].mNext, ray, dirRecip, -1);
    }

    partIndex = mPointFoundPartIndex;
    triangleIndex = mPointFoundTiangleIndex;
    collisionPoint = mCollisionPoint;

    return mPointCollisionFound;
}

// With partIndex -1 the leaves are parts of the track, otherwise triangles of that part.
void CollisionDetection::pointSearch(int node, int end,
    const Ogre::Ray& ray, const Ogre::Vector3& dirRecip,
    short partIndex)
{
    while(node < end)
    {
        const CollisionNode& info = mNodes[node];
        if(!checkPointCollision(info.mAABB, ray, dirRecip))
        {
            node = info.mNext;
            continue;
        }
        if(info.mIsLeaf)
        {
            if(partIndex != -1)
                pointCollisionFinal(ray, partIndex, info.mIndex);
            else if(info.mIndex != -1)
            {
                const int root = mPartRoots[info.mIndex];
                pointSearch(root, mNodes[root].mNext, ray, dirRecip, info.mIndex);
            }
        }
        ++node;
    }
}

void CollisionDetection::pointCollisionFinal(const Ogre::Ray& ray,
    short partIndex, short triangleIndex)
{
    Ogre::Vector3 pointA = convert(mDataVertexes[mDataParts[partIndex].Data_Triangles[triangleIndex].v0]);
    Ogre::Vector3 pointC = convert(mDataVertexes[mDataParts[partIndex].Data_Triangles[triangleIndex].v1]);
    Ogre::Vector3 pointB = convert(mDataVertexes[mDataParts[partIndex].Data_Triangles[triangleIndex].v2]);
    //Ogre::Vector3 normal = Ogre::Vector3(pointB - pointA).crossProduct(Ogre::Vector3(pointC - pointA));
    //normal.normalise();
    Ogre::Vector3 normal = convert(mDataParts[partIndex].Data_NormalsPerTri[triangleIndex]);

    Ogre::Real dotP = -(ray.getOrigin().dotProduct(normal) - pointA.dotProduct(normal)) / ray.getDirection().dotProduct(normal);

    if(dotP >= 0.0f && dotP < mPointCollisionWeight)
    {
        Ogre::Vector3 pointAlong = ray.getPoint(dotP);

        Ogre::Vector3 normalAbs = Ogre::Vector3(Ogre::Math::Abs(normal.x), Ogre::Math::Abs(normal.y), Ogre::Math::Abs(normal.z));

        Ogre::Real paramA, paramB, paramC, paramD, paramE, paramF, paramG, paramH;

        if(normalAbs.x <= normalAbs.y || normalAbs.x <= normalAbs.z)//y,z max
        {
            if(normalAbs.y <= normalAbs.z)//z max
            {
                if(normal.z > 0.0f)
                {
                    paramA = pointA.x;
                    paramB = pointA.y;
                    paramC = pointB.x;
                    paramD = pointB.y;
                    paramE = pointC.x;
                    paramF = pointC.y;
                    paramG = pointAlong.x;
                    paramH = pointAlong.y;
                }
                else
                {
                    paramA = pointA.y;
                    paramB = pointA.x;
                    paramC = pointB.y;
                    paramD = pointB.x;
                    paramE = pointC.y;
                    paramF = pointC.x;
                    paramG = pointAlong.y;
                    paramH = pointAlong.x;
                }
            }
            else//y max
            {
                if(normal.y > 0.0f)
                {
                    paramA = pointA.z;
                    paramB = pointA.x;
                    paramC = pointB.z;
                    paramD = pointB.x;
                    paramE = pointC.z;
                    paramF = pointC.x;
                    paramG = pointAlong.z;
                    paramH = pointAlong.x;
                }
                else
                {
                    paramA = pointA.x;
                    paramB = pointA.z;
                    paramC = pointB.x;
                    paramD = pointB.z;
                    paramE = pointC.x;
                    paramF = pointC.z;
                    paramG = pointAlong.x;
                    paramH = pointAlong.z;
                }
            }
        }
        else//x max
        {
            if(normal.x <= 0.0f)
            {
                paramA = pointA.z;
                paramB = pointA.y;
                paramC = pointB.z;
                paramD = pointB.y;
                paramE = pointC.z;
                paramF = pointC.y;
                paramG = pointAlong.z;
                paramH = pointAlong.y;
            }
            else
            {
                paramA = pointA.y;
                paramB = pointA.z;
                paramC = pointB.y;
                paramD = pointB.z;
                paramE = pointC.y;
                paramF = pointC.z;
                paramG = pointAlong.y;
                paramH = pointAlong.z;
            }
        }

        Ogre::Real diffA = paramG - paramC;
        Ogre::Real diffB = paramH - paramD;

        if ( 
            (paramC - paramA) * diffB + -(paramD - paramB) * diffA >= 0.0   &&
            (paramE - paramC) * diffB + -(paramF - paramD) * diffA >= 0.0   &&
            (paramG - paramE) * -(paramB - paramF) + (paramH - paramF) * (paramA - paramE) >= 0.0 
            )
        {
            mPointCollisionFound = true;
            mPointFoundPartIndex = partIndex;
            mPointFoundTiangleIndex = triangleIndex;
            mPointCollisionWeight = dotP;
            mCollisionPoint = pointAlong;
        }
    }
}

bool CollisionDetection::checkPointCollision(const DE2::AABB& aabb, const Ogre::Ray& ray, const Ogre::Vector3& dirRecip) const
{
    WiiProfile::count(WiiProfile::RayNodes);
    bool ret = false;

    short flagA = 1, flagB = 1, flagC, flagD;

    Ogre::Vector3 vals;

    if(ray.getOrigin().x >= aabb.min.x)
    {
        if(ray.getOrigin().x <= aabb.max.x)
        {
            flagD = 2;
        }
        else
        {
            flagA = 0;
            flagD = 0;
            vals.x = aabb.max.x;
        }
    }
    else
    {
        flagA = 0;
        flagD = 1;
        vals.x = aabb.min.x;
    }

    if(ray.getOrigin().y >= aabb.min.y)
    {
        if(ray.getOrigin().y <= aabb.max.y)
        {
            flagC = 2;
        }
        else
        {
            flagA = 0;
            flagC = 0;
            vals.y = aabb.max.y;
        }
    }
    else
    {
        flagA = 0;
        flagC = 1;
        vals.y = aabb.min.y;
    }

    if(ray.getOrigin().z >= aabb.min.z)
    {
        if(ray.getOrigin().z <= aabb.max.z)
        {
            flagB = 2;
        }
        else
        {
            flagA = 0;
            flagB = 0;
            vals.z = aabb.max.z;
        }
    }
    else
    {
        flagA = 0;
        vals.z = aabb.min.z;
    }

    if(flagA)
    {
        ret = true;
    }
    else
    {
        Ogre::Real valA, valB, valC;

        if(flagD == 2 || ray.getDirection().x == 0.0f)
            valA = -1.0f;
        else
            valA = (vals.x - ray.getOrigin().x) * dirRecip.x;

        if(flagC == 2 || ray.getDirection().y == 0.0f)
            valB = -1.0f;
        else
            valB = (vals.y - ray.getOrigin().y) * dirRecip.y;

        if(flagB == 2 || ray.getDirection().z == 0.0f)
            valC = -1.0f;
        else
            valC = (vals.z - ray.getOrigin().z) * dirRecip.z;

        if(valA <= valB || valA <= valC)
        {
            if(valB <= valC)
            {
                if ( valC >= 0.0f )
                {
                    Ogre::Real valCC = ray.getDirection().x * valC + ray.getOrigin().x;

                    if(valCC >= aabb.min.x && valCC <= aabb.max.x)
                    {
                        Ogre::Real valCCC = ray.getDirection().y * valC + ray.getOrigin().y;

                        if(valCCC >= aabb.min.y && valCCC <= aabb.max.y)
                        {
                            Ogre::Vector3 diff(valCC - ray.getOrigin().x, valCCC - ray.getOrigin().y, vals.z - ray.getOrigin().z);
                            if(diff.squaredLength() <= mPointDiffSqrLen)
                                ret = true;
                        }
                    }
                }
            }
            else if(valB >= 0.0f)
            {
                Ogre::Real valBB = ray.getDirection().x * valB + ray.getOrigin().x;

                if(valBB >= aabb.min.x && valBB <= aabb.max.x)
                {
                    Ogre::Real valBBB = ray.getDirection().z * valB + ray.getOrigin().z;

                    if(valBBB >= aabb.min.z && valBBB <= aabb.max.z)
                    {
                        Ogre::Vector3 diff(valBB - ray.getOrigin().x, vals.y - ray.getOrigin().y, valBBB - ray.getOrigin().z);
                        if(diff.squaredLength() <= mPointDiffSqrLen)
                            ret = true;
                    }
                }
            }
        }
        else if(valA >= 0.0f)
        {
            Ogre::Real valAA = ray.getDirection().y * valA + ray.getOrigin().y;

            if(valAA >= aabb.min.y && valAA <= aabb.max.y)
            {
                Ogre::Real valAAA = ray.getDirection().z * valA + ray.getOrigin().z;

                if(valAAA >= aabb.min.z && valAAA <= aabb.max.z)
                {
                    Ogre::Vector3 diff(vals.x - ray.getOrigin().x, valAA - ray.getOrigin().y, valAAA - ray.getOrigin().z);
                    if(diff.squaredLength() <= mPointDiffSqrLen)
                        ret = true;
                }
            }
        }
    }

    return ret;
}
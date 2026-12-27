
#ifndef COLLISIONDETECTION_H
#define COLLISIONDETECTION_H

#include "../includes/OgreInclude.h"
#include "../includes/CommonIncludes.h"

#include "../loaders/DE2.h"

// One box of the collision tree, 32 bytes: a cache line of the Wii.
struct CollisionNode
{
    DE2::AABB mAABB;
    int mNext;//first node that is not below this one
    short mIndex;//of a leaf: triangle, or part in the tree of the whole track
    bool mIsLeaf;
};

struct FoundCollision
{
    const CollisionNode* mNode;
    Ogre::Vector3 mPointA, mPointC, mPointB;
    Ogre::Vector3 mNormal;
    Ogre::Real mDistance;
    short mPartIndex;
    short mTriangleIndex;
    bool mIsFarFromCoreBase;
};

/*all calculations in left hand - like original data*/
class CollisionDetection
{
public:

    void init(const DE2::DE2_File& de2File);

    //for spheres
    void performCollisionDetection(const Ogre::Vector3& pos, const Ogre::Vector3& coreBaseGlobal, Ogre::Real collisionDistance);
    bool collideSphere(const Ogre::Vector3& spherePos, Ogre::Real radius, Ogre::Real tol, 
        const Ogre::Vector3& averagedPos, Ogre::Real averageLen, 
        size_t& foundIndex, Ogre::Real& minDist) const;

    const FoundCollision& getCollision(size_t index) const;
    const std::vector<size_t>& getArrayOfCollisions() const;

    //for point
    bool performPointCollisionDetection(const Ogre::Ray& ray,
        Ogre::Vector3& collisionPoint,
        short& partIndex, short& triangleIndex);

    //getters
    void getGeoverts(short partIndex, short triangleIndex, Ogre::Vector3& pA, Ogre::Vector3& pC, Ogre::Vector3& pB) const;
    void getGeoverts(const FoundCollision& collision, Ogre::Vector3& pA, Ogre::Vector3& pC, Ogre::Vector3& pB) const;
    void getGeovertsTexture(const FoundCollision& collision, Ogre::Vector2& tA, Ogre::Vector2& tC, Ogre::Vector2& tB) const;
    const std::string& getTerrainName(const FoundCollision& collision) const;

private:

    //for spheres
    void addNodes(const DE2::DE2_CollisionInfo& info);
    bool isNear(const DE2::AABB& aabb, const Ogre::Vector3& pos) const;
    void broadSearch(int node, int end, const Ogre::Vector3& pos);
    void narrowSearch(int node, int end, const Ogre::Vector3& pos, short partIndex);

    Ogre::Real collide(const Ogre::Vector3& spherePos, Ogre::Real radius, const FoundCollision& found) const;
    bool absLess(Ogre::Real found, Ogre::Real tol) const;
    Ogre::Real diffDotP(const Ogre::Vector3& diffProjNorm, const Ogre::Vector3& point) const;
    Ogre::Real diffDotP(const Ogre::Vector3& diffProjNorm, const Ogre::Vector3& point, const Ogre::Vector3& point2) const;
    bool checkAverage(const Ogre::Vector3& averagedPos, Ogre::Real averageLen, const FoundCollision& found) const;

    Ogre::Vector3 convert(const DE2::DE2_Vertex& val) const;
    Ogre::Vector2 convert(const DE2::DE2_TextureCoord& val) const;

    std::vector<CollisionNode> mNodes;//the trees of all parts, then the tree of the whole track
    std::vector<int> mPartRoots;//index in mNodes
    int mRoot;//of the whole track, index in mNodes
    std::vector<DE2::DE2_Part> mDataParts;//amount = parts
    std::vector<DE2::DE2_Vertex> mDataVertexes;
    std::vector<DE2::DE2_TextureCoord> mDataTextureCoord;
    std::vector<std::string> mDataTerrans;

    mutable std::vector<FoundCollision> mFoundCollisions;
    mutable std::vector<size_t> mFoundCollisionsSpheres; // index in mFoundCollisions

    Ogre::Real mMaxDistanceSqr;

    //for point
    bool checkPointCollision(const DE2::AABB& aabb, const Ogre::Ray& ray, const Ogre::Vector3& dirRecip) const;
    void pointSearch(int node, int end,
        const Ogre::Ray& ray, const Ogre::Vector3& dirRecip,
        short partIndex);
    void pointCollisionFinal(const Ogre::Ray& ray,
        short partIndex, short triangleIndex);

    bool mPointCollisionFound;
    short mPointFoundPartIndex;
    short mPointFoundTiangleIndex;
    Ogre::Real mPointDiffSqrLen;
    Ogre::Real mPointCollisionWeight;
    Ogre::Vector3 mCollisionPoint;
};

#endif
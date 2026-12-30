
#include <map>

#include "ModelsPool.h"

#include "../includes/CommonIncludes.h"
#include "../tools/Conversions.h"

#include "../tools/OgreTools.h"

#include "../loaders/DE2Loader.h"
#include "../loaders/TEXLoader.h"
#include "../loaders/SUSLoader.h"

#if defined(WII) || defined(__wii__)
#include "../../wii_stubs/OGRE/WiiGXRenderer.h"
#endif


#include "StaticMeshProcesser.h"

#if defined(WII) || defined(__wii__)
#include "../WiiDebugLog.h"
#endif

Ogre::NameGenerator ModelsPool::nameGenMeshes("Scene/MeshesVehicles/Name");

ModelsPool::ModelsPool()
{
    mSceneMgr = NULL;
    mArrowModel = NULL;
}

Ogre::Entity* ModelsPool::createFallbackArrowEntity()
{
    if(!mSceneMgr)
        return NULL;

    Ogre::String fallbackName = nameGenMeshes.generate();
    return mSceneMgr->createEntity(fallbackName, Ogre::SceneManager::PT_SPHERE);
}

void ModelsPool::initModels(Ogre::SceneManager* sceneMgr, const GameState& gameState)
{
    mSceneMgr = sceneMgr;
    mArrowModel = NULL;

    mVehicles.clear();
    //vehicles will load on request

    loadArrow(gameState.getPFLoaderData());

    if(!mArrowModel)
    {
        mArrowModel = createFallbackArrowEntity();
#if defined(WII) || defined(__wii__)
        WiiDebugLog("[MODEL] arrow fallback in initModels\n");
#endif
    }
}

void ModelsPool::loadArrow(const PFLoader& pfloader)
{
    Ogre::DataStreamPtr fileToLoad = pfloader.getFile("data", "arrow.de2");
    if(fileToLoad.get() && fileToLoad->isReadable())
    {
        std::vector<MSHData> arrowParts;
        bool loadResult = DE2Loader().load(arrowParts, fileToLoad, false);
#if defined(WII) || defined(__wii__)
        if(loadResult && !arrowParts.empty())
        {
            mArrowModel = createEntityFromMSH(arrowParts[0], "Test/Diffuse", "ArrowBasicModel");
            if(mArrowModel)
                WiiGX::Renderer::getInstance().uploadArrow(mArrowModel->getMesh().get());
        }
#else
        if(loadResult)
        {

            std::vector<Ogre::String> texName;
            texName.push_back("OriginalArrow");
            Ogre::MaterialPtr newMat = CloneMaterial(  "Test/ArrowMaterial", 
                                "Test/Diffuse", 
                                texName, 
                                1.0f,
                                TEMP_RESOURCE_GROUP_NAME);

            assert(arrowParts.size() == 1);

            mArrowModel = createEntityFromMSH(arrowParts[0], "Test/ArrowMaterial", "ArrowBasicModel");

            //newMat->getTechnique(0)->getPass(0)->setDepthCheckEnabled(false);
            //mArrowModel->setRenderQueueGroup( Ogre::RENDER_QUEUE_MAX );
            mArrowModel->setMaterialName("Test/ArrowMaterial");
            mArrowModel->setCastShadows(false);
        }
#endif
        fileToLoad->close();

        if(!mArrowModel)
        {
            mArrowModel = createFallbackArrowEntity();
#if defined(WII) || defined(__wii__)
            WiiDebugLog("[MODEL] arrow fallback after parse\n");
#endif
        }
    }
    else
    {
        mArrowModel = createFallbackArrowEntity();
#if defined(WII) || defined(__wii__)
        WiiDebugLog("[MODEL] missing arrow.de2, using fallback\n");
#endif
    }
}

void ModelsPool::loadVehicle(const PFLoader& pfloader, vehicleModel& vehicle, const std::string& path, const std::string& fileName)
{
    Ogre::DataStreamPtr fileToLoad = pfloader.getFile(path, fileName);
    if(fileToLoad.get() && fileToLoad->isReadable())
    {
        std::vector<MSHData> vehicleParts;
        bool loadResult = DE2Loader().load(vehicleParts, fileToLoad, false);
        if(loadResult)
        {
            assert(vehicleParts.size() == 5);
            for(size_t q = 0; q < vehicleParts.size(); ++q)
            {
                //revert order to make cockpit 0
                vehicle.mVehicleModel[4 - q] = createEntityFromMSH(vehicleParts[q], "Test/Diffuse", fileName + Conversions::DMToString(q));
                AddjustNormals(vehicle.mVehicleModel[4 - q], Ogre::Math::Cos(Ogre::Degree(80.0f).valueRadians()));
            }
        }
        else
        {
#if defined(WII) || defined(__wii__)
            WiiDebugLog("[MODEL] failed parse vehicle de2 '%s/%s'\n", path.c_str(), fileName.c_str());
#endif
        }
        fileToLoad->close();
    }
    else
    {
        Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[ModelsPool::loadVehicle]: missing DE2 " + Ogre::String((path + "/" + fileName).c_str()));
    }
}

Ogre::Entity * ModelsPool::createEntityFromMSH(MSHData& source, const std::string& subMaterial, const std::string& entityName) const
{
    Ogre::Entity * ret;


    Ogre::MeshPtr pMesh = Ogre::MeshManager::getSingleton().createManual(entityName, TEMP_RESOURCE_GROUP_NAME);

    Ogre::AxisAlignedBox aabb;

    Ogre::Vector3 min, max;
    source.getMinMax(min, max, Ogre::Vector3::ZERO);
    aabb.merge(min);
    aabb.merge(max);

    source.makePlain(Ogre::Vector3::ZERO, false);

    pMesh->sharedVertexData = new Ogre::VertexData();
    pMesh->sharedVertexData->vertexCount = source.triCount * 3;
    Ogre::VertexDeclaration* decl = pMesh->sharedVertexData->vertexDeclaration;
    size_t offset = 0;
    
    decl->addElement(0, offset, Ogre::VET_FLOAT3, Ogre::VES_POSITION);
    offset += Ogre::VertexElement::getTypeSize(Ogre::VET_FLOAT3);

    decl->addElement(0, offset, Ogre::VET_FLOAT3, Ogre::VES_NORMAL);
    offset += Ogre::VertexElement::getTypeSize(Ogre::VET_FLOAT3);

    decl->addElement(0, offset, Ogre::VET_FLOAT3, Ogre::VES_TEXTURE_COORDINATES);
    offset += Ogre::VertexElement::getTypeSize(Ogre::VET_FLOAT3);

    decl->addElement(0, offset, Ogre::VET_COLOUR, Ogre::VES_DIFFUSE);
    offset += Ogre::VertexElement::getTypeSize(Ogre::VET_COLOUR);

    Ogre::HardwareVertexBufferSharedPtr vbuf = Ogre::HardwareBufferManager::getSingleton().createVertexBuffer(
        offset, pMesh->sharedVertexData->vertexCount, Ogre::HardwareBuffer::HBU_STATIC);

    vbuf->writeData(0, vbuf->getSizeInBytes(), &source.plainBuffer[0], true);

    Ogre::VertexBufferBinding* bind = pMesh->sharedVertexData->vertexBufferBinding; 
    bind->setBinding(0, vbuf);

    Ogre::SubMesh* sub = pMesh->createSubMesh();

    sub->setMaterialName(subMaterial);

    std::vector<unsigned short> triPlainIndixes;

    for(size_t w = 0; w < source.triCount; ++w)
    {
        triPlainIndixes.push_back(static_cast<Ogre::uint16>(w * 3 + 0));
        triPlainIndixes.push_back(static_cast<Ogre::uint16>(w * 3 + 1));
        triPlainIndixes.push_back(static_cast<Ogre::uint16>(w * 3 + 2));
    }

    Ogre::HardwareIndexBufferSharedPtr ibuf = Ogre::HardwareBufferManager::getSingleton().
    createIndexBuffer(
    Ogre::HardwareIndexBuffer::IT_16BIT, 
    triPlainIndixes.size(), 
    Ogre::HardwareBuffer::HBU_STATIC);

    /// Upload the index data to the card
    ibuf->writeData(0, ibuf->getSizeInBytes(), &triPlainIndixes[0], true);

    sub->useSharedVertices = true;
    sub->indexData->indexBuffer = ibuf;
    sub->indexData->indexCount = triPlainIndixes.size();
    sub->indexData->indexStart = 0;


    pMesh->_setBounds(aabb, false);
    pMesh->_setBoundingSphereRadius(Ogre::Vector3(aabb.getMaximum() - aabb.getMinimum()).length() / 2.0f);
    pMesh->load();

    ret = mSceneMgr->createEntity(entityName, pMesh);

    return ret;
}

void ModelsPool::getCopyOfVehicle(const GameState& gameState, const std::string& vehicleName, Ogre::Entity* vehicleModel[5])
{
#if defined(WII) || defined(__wii__)
    WiiDebugLog("[MODEL] getCopyOfVehicle: Wii direct upload for '%s'\n", vehicleName.c_str());
    {
        std::string carName = gameState.getSTRPowerslide().getValue(vehicleName + " parameters", "car", "feral max");
        std::string de2Path = gameState.getSTRPowerslide().getValue(carName + " parameters", "base directory", "feral max");
        std::set<char> delim;
        delim.insert('\\');
        std::vector<std::string> pathComponents = Tools::splitpath(de2Path, delim, false);
        std::string de2Name = gameState.getSTRPowerslide().getValue(carName + " parameters", "de2 filename", "car.de2");
        ModelsPool::vehicleModel loadedModel;
        loadVehicle(gameState.getPFLoaderData(), loadedModel, "data/cars/" + pathComponents[pathComponents.size() - 1], de2Name);
        {
            std::string carPath = pathComponents[pathComponents.size() - 1];
            std::string carSkinName = gameState.getSTRPowerslide().getValue(carName + " parameters", "texture name", "feral max texture");
            carSkinName += "_m_1.tex";
            TEXLoader().load(gameState.getPFLoaderData(), "data/cars/" + carPath + "/textures/default/" + vehicleName, carSkinName, WiiGX::Renderer::carSkinName(vehicleName), gameState.getX2LUTs(), gameState.getX4LUTs(), TEMP_RESOURCE_GROUP_NAME, gameState.getGamma(), gameState.getDoUpscale());
            WiiDebugLog("[MODEL] car skin load attempted '%s'\n", carSkinName.c_str());
            {
                Ogre::TexturePtr probe = Ogre::TextureManager::getSingleton().getByName(WiiGX::Renderer::carSkinName(vehicleName), TEMP_RESOURCE_GROUP_NAME);
                const Ogre::Texture* pp = probe.get();
                WiiDebugLog("[MODEL] WiiCarSkin state w=%u h=%u data=%d\n",
                    pp ? pp->getWidth() : 0, pp ? pp->getHeight() : 0, (pp && pp->getRawData()) ? 1 : 0);
            }
        }
        {
            const std::string carPath = "data/cars/" + pathComponents[pathComponents.size() - 1];
            Ogre::DataStreamPtr shadowFile = gameState.getPFLoaderData().getFile(carPath,
                gameState.getSTRPowerslide().getValue(carName + " parameters", "shadow filename", "shadow.de2"));
            std::vector<std::vector<Ogre::Vector3> > arms;
            SUSLoader().load(gameState.getPFLoaderData(), pathComponents[pathComponents.size() - 1], de2Name.substr(0, de2Name.length() - 3) + "sus", arms);
            for(size_t w = 0; w < arms.size() && w < 4; ++w)
                for(size_t v = 0; v < arms[w].size(); ++v)
                {
                    const float point[3] = {arms[w][v].x, arms[w][v].y, arms[w][v].z};
                    // The file has the wheels front left to back right, the physics the other way round.
                    WiiGX::Renderer::getInstance().addCarArm(vehicleName, static_cast<int>(3 - w), point);
                }
            std::vector<MSHData> shadowParts;
            if(shadowFile.get() && shadowFile->isReadable() && DE2Loader().load(shadowParts, shadowFile, false) && !shadowParts.empty())
            {
                std::vector<float> corners;
                for(size_t v = 0; v < shadowParts[0].vertexes.size(); ++v)
                    for(size_t c = 0; c < 3; ++c)
                        corners.push_back(shadowParts[0].vertexes[v][c]);
                if(!corners.empty())
                    WiiGX::Renderer::getInstance().uploadCarShadow(vehicleName, &corners[0], static_cast<u32>(corners.size() / 3));
            }
            else
                WiiDebugLog("[MODEL] no shadow for '%s'\n", vehicleName.c_str());
        }
        for(size_t q = 0; q < 5; ++q)
        {
            Ogre::Entity* ent = loadedModel.mVehicleModel[q];
            if(ent && ent->getMesh() && ent->getMesh()->sharedVertexData)
                WiiGX::Renderer::getInstance().uploadCarPart(vehicleName, static_cast<int>(q), ent->getMesh().get());
            else
                WiiDebugLog("[MODEL] car part %u missing, skipped\n", (unsigned)q);
        }
    }
    for(size_t q = 0; q < 5; ++q)
    {
        Ogre::String fallbackName = nameGenMeshes.generate();
        vehicleModel[q] = mSceneMgr->createEntity(fallbackName, Ogre::SceneManager::PT_SPHERE);
    }
    return;
#endif

    std::map<std::string, ModelsPool::vehicleModel>::iterator found = mVehicles.find(vehicleName);

    ModelsPool::vehicleModel model;

    if(found != mVehicles.end())
    {
        model = (*found).second;
    }
    else
    {
        std::string de2Path = gameState.getSTRPowerslide().getValue(vehicleName + " parameters", "base directory", "feral max");
        std::set<char> delim;
        delim.insert('\\');
        std::vector<std::string> pathComponents = Tools::splitpath(de2Path, delim, false);
        std::string de2Name = gameState.getSTRPowerslide().getValue(vehicleName + " parameters", "de2 filename", "car.de2");
        ModelsPool::vehicleModel loadedModel;
        loadVehicle(gameState.getPFLoaderData(), loadedModel, "data/cars/" + pathComponents[pathComponents.size() - 1], de2Name);
        mVehicles.insert(std::make_pair(vehicleName, loadedModel));
        model = loadedModel;
    }

    for(size_t q = 0; q < 5; ++q)
    {
        if(!model.mVehicleModel[q])
        {
            Ogre::String fallbackName = nameGenMeshes.generate();
            vehicleModel[q] = mSceneMgr->createEntity(fallbackName, Ogre::SceneManager::PT_SPHERE);
#if defined(WII) || defined(__wii__)
            WiiDebugLog("[MODEL] vehicle '%s' part%u missing, fallback sphere\n", vehicleName.c_str(), static_cast<unsigned int>(q));
#endif
            continue;
        }

        Ogre::MeshPtr msh = model.mVehicleModel[q]->getMesh();
        if(!msh.get())
        {
            Ogre::String fallbackName = nameGenMeshes.generate();
            vehicleModel[q] = mSceneMgr->createEntity(fallbackName, Ogre::SceneManager::PT_SPHERE);
#if defined(WII) || defined(__wii__)
            WiiDebugLog("[MODEL] vehicle '%s' part%u no mesh, fallback sphere\n", vehicleName.c_str(), static_cast<unsigned int>(q));
#endif
            continue;
        }

        Ogre::String newMeshName = nameGenMeshes.generate();
        Ogre::MeshPtr cloned = msh->clone(newMeshName, TEMP_RESOURCE_GROUP_NAME);
        (void)cloned;
        vehicleModel[q] = mSceneMgr->createEntity(newMeshName, newMeshName, TEMP_RESOURCE_GROUP_NAME);

        if(!vehicleModel[q])
        {
            vehicleModel[q] = mSceneMgr->createEntity(nameGenMeshes.generate(), Ogre::SceneManager::PT_SPHERE);
        }
    }
}

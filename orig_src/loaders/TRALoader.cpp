
#include "TRALoader.h"

#include "../tools/Endian.h"

#include <vector>


bool TRALoader::load(const Ogre::DataStreamPtr& fileToLoad, CommonIncludes::shared_ptr<Ogre::Image>& img) const
{
    bool res = false;

    if(fileToLoad.get() && fileToLoad->isReadable())
    {
        typedef unsigned char BYTE;

        const Ogre::uint32 ver = Endian::readLE32(fileToLoad);
        const Ogre::uint32 height = Endian::readLE32(fileToLoad);
        const Ogre::uint32 width = Endian::readLE32(fileToLoad);

        if(!ver)//check version
        {
            if(height <= 512 && width <= 512)//Terrain map appears to be dodgy
            {
                Ogre::uint32 readSize = height * width / 2;
                std::vector<BYTE> buffer(readSize);
                fileToLoad->read(&buffer[0], readSize);

                Ogre::uint32 imageSize = height * width;
                BYTE * image = OGRE_ALLOC_T(BYTE, imageSize, Ogre::MEMCATEGORY_GENERAL);


                for(size_t q = 0; q < height; ++q)
                {
                    for(size_t w = 0; w < width; ++w)
                    {
                        BYTE data = buffer[q * width/2 + w/2];
                        data &= 0xF;
                        image[q * width + w] = data;
                    }
                }

                img->loadDynamicImage(image, width, height, 1, Ogre::PF_R8, true);

                res = true;
            }
        }
    }
    else {assert(false && "No TRA file");}

    return res;
}
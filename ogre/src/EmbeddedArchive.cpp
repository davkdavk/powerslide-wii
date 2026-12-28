#include "EmbeddedArchive.h"

#include "includes/OgreInclude.h"
#include "OgreArchiveFactory.h"

namespace
{
    class EmbeddedArchive : public Ogre::Archive
    {
    public:
        EmbeddedArchive(const Ogre::String& name, const Ogre::String& type) : Ogre::Archive(name, type) {}

        bool isCaseSensitive() const { return false; }
        void load() {}
        void unload() {}

        Ogre::DataStreamPtr open(const Ogre::String& fileName, bool) const
        {
            const EmbeddedFile* file = get(fileName);
            if(!file)
                OGRE_EXCEPT(Ogre::Exception::ERR_FILE_NOT_FOUND, "No such file in the program: " + fileName, "EmbeddedArchive::open");
            return Ogre::DataStreamPtr(OGRE_NEW Ogre::MemoryDataStream(fileName, const_cast<unsigned char*>(file->data), file->size, false, true));
        }

        Ogre::StringVectorPtr list(bool recursive, bool dirs) { return find("*", recursive, dirs); }
        Ogre::FileInfoListPtr listFileInfo(bool recursive, bool dirs) { return findFileInfo("*", recursive, dirs); }

        Ogre::StringVectorPtr find(const Ogre::String& pattern, bool, bool dirs)
        {
            Ogre::StringVectorPtr names(OGRE_NEW_T(Ogre::StringVector, Ogre::MEMCATEGORY_GENERAL)(), Ogre::SPFM_DELETE_T);
            for(unsigned int q = 0; q < embeddedFilesCount && !dirs; ++q)
                if(embeddedFiles[q].folder == mName && Ogre::StringUtil::match(embeddedFiles[q].name, pattern, false))
                    names->push_back(embeddedFiles[q].name);
            return names;
        }

        Ogre::FileInfoListPtr findFileInfo(const Ogre::String& pattern, bool, bool dirs) const
        {
            Ogre::FileInfoListPtr files(OGRE_NEW_T(Ogre::FileInfoList, Ogre::MEMCATEGORY_GENERAL)(), Ogre::SPFM_DELETE_T);
            for(unsigned int q = 0; q < embeddedFilesCount && !dirs; ++q)
            {
                if(embeddedFiles[q].folder != mName || !Ogre::StringUtil::match(embeddedFiles[q].name, pattern, false))
                    continue;
                Ogre::FileInfo info;
                info.archive = this;
                info.filename = info.basename = embeddedFiles[q].name;
                info.compressedSize = info.uncompressedSize = embeddedFiles[q].size;
                files->push_back(info);
            }
            return files;
        }

        bool exists(const Ogre::String& fileName) { return get(fileName) != NULL; }
        time_t getModifiedTime(const Ogre::String&) { return 0; }

    private:
        const EmbeddedFile* get(const Ogre::String& fileName) const
        {
            for(unsigned int q = 0; q < embeddedFilesCount; ++q)
                if(embeddedFiles[q].folder == mName && Ogre::StringUtil::match(fileName, embeddedFiles[q].name, false))
                    return &embeddedFiles[q];
            return NULL;
        }
    };

    class EmbeddedArchiveFactory : public Ogre::ArchiveFactory
    {
    public:
        const Ogre::String& getType() const { static const Ogre::String type("Embedded"); return type; }
        Ogre::Archive* createInstance(const Ogre::String& name, bool) { return OGRE_NEW EmbeddedArchive(name, "Embedded"); }
        void destroyInstance(Ogre::Archive* archive) { OGRE_DELETE archive; }
    };
}

void registerEmbeddedArchive()
{
    static EmbeddedArchiveFactory factory;
    Ogre::ArchiveManager::getSingleton().addArchiveFactory(&factory);
}

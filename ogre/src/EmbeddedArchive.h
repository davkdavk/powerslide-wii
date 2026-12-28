#ifndef EMBEDDEDARCHIVE_H
#define EMBEDDEDARCHIVE_H

/** The materials, shaders and scripts (the assets folder), kept inside the program. */
struct EmbeddedFile
{
    const char* folder;
    const char* name;
    const unsigned char* data;
    unsigned int size;
};

extern "C" const EmbeddedFile embeddedFiles[];
extern "C" const unsigned int embeddedFilesCount;

/** Make them known to Ogre as resource locations of the type "Embedded". */
void registerEmbeddedArchive();

#endif

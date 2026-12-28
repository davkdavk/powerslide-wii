// What this build of OGRE does without FreeImage and the setup dialogs: a small image codec on stb_image, and stand-ins.
#include "OgreStableHeaders.h"
#include "OgreConfigDialog.h"
#include "OgreErrorDialog.h"
#include "OgreImageCodec.h"
#include "OgreCodec.h"
#include "OgreDataStream.h"
#include "OgreException.h"
#include <vector>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_ONLY_JPEG
#include "stb_image.h"

namespace Ogre
{
    ConfigDialog::ConfigDialog() {}
#ifdef _WIN32
    ConfigDialog::~ConfigDialog() {}
#endif
    bool ConfigDialog::display() { return true; }
    ErrorDialog::ErrorDialog() {}
    void ErrorDialog::display(const String& text, String) { fprintf(stderr, "%s\n", text.c_str()); }

    class StbCodec : public ImageCodec
    {
    public:
        StbCodec(const String& type) : mType(type) {}
        DataStreamPtr encode(MemoryDataStreamPtr&, CodecDataPtr&) const { return DataStreamPtr(); }
        void encodeToFile(MemoryDataStreamPtr&, const String&, CodecDataPtr&) const {}
        String getType() const { return mType; }
        String magicNumberToFileExt(const char* m, size_t n) const
        {
            if(mType == "png" && n > 3 && !memcmp(m, "\x89PNG", 4)) return "png";
            if(mType == "bmp" && n > 1 && !memcmp(m, "BM", 2)) return "bmp";
            if(mType == "jpg" && n > 1 && !memcmp(m, "\xFF\xD8", 2)) return "jpg";
            return StringUtil::BLANK;
        }
        String getDataType() const { return "ImageData"; }
        DecodeResult decode(DataStreamPtr& input) const
        {
            MemoryDataStream all(input, true);
            int w = 0, h = 0, n = 0;
            if(!stbi_info_from_memory(all.getPtr(), static_cast<int>(all.size()), &w, &h, &n))
                n = 0;
            const int want = n == 4 || n == 2 ? 4 : 3;
            unsigned char* pixels = stbi_load_from_memory(all.getPtr(), static_cast<int>(all.size()), &w, &h, &n, want);
            if(!pixels)
                OGRE_EXCEPT(Exception::ERR_INTERNAL_ERROR, "Picture not understood: " + String(stbi_failure_reason()), "StbCodec::decode");
            ImageData* const data = OGRE_NEW ImageData();
            data->width = w;
            data->height = h;
            data->depth = 1;
            data->num_mipmaps = 0;
            data->flags = 0;
            data->format = want == 4 ? PF_BYTE_BGRA : PF_BYTE_BGR;
            data->size = static_cast<size_t>(w) * h * want;
            MemoryDataStreamPtr out(OGRE_NEW MemoryDataStream(data->size, true));
            unsigned char* to = out->getPtr();
            // Blue first, as FreeImage has it.
            for(size_t i = 0; i < data->size; i += want)
            {
                to[i] = pixels[i + 2];
                to[i + 1] = pixels[i + 1];
                to[i + 2] = pixels[i];
                if(want == 4) to[i + 3] = pixels[i + 3];
            }
            stbi_image_free(pixels);
            DecodeResult result;
            result.first = out;
            result.second = CodecDataPtr(data);
            return result;
        }
    private:
        String mType;
    };
}

// Call once OGRE's Root exists.
void registerPictures()
{
    static const char* const kinds[] = {"png", "bmp", "tga", "jpg"};
    for(int i = 0; i < 4; ++i)
        Ogre::Codec::registerCodec(OGRE_NEW Ogre::StbCodec(kinds[i]));
}

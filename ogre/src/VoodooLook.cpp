#include "OgreGLPrerequisites.h"

#include "VoodooLook.h"

namespace
{
    const char vertexSource[] =
        "#version 120\n"
        "varying vec2 at;\n"
        "void main() { at = gl_Vertex.xy * 0.5 + 0.5; gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }\n";

    const char fragmentSource[] =
        "#version 120\n"
        "uniform sampler2D picture;\n"
        "uniform vec2 size;\n"          // of the picture in the pixels of the card
        "uniform float isScaled;\n"
        "varying vec2 at;\n"
        // The 4x4 pattern of the card, 0..15
        "float pattern(vec2 p)\n"
        "{\n"
        "    vec2 a = mod(p, 2.0), b = mod(floor(p / 2.0), 2.0);\n"
        "    float fine = 2.0 * abs(a.x - a.y) + a.y;\n"
        "    float coarse = 2.0 * abs(b.x - b.y) + b.y;\n"
        "    return 4.0 * fine + coarse;\n"
        "}\n"
        // What is in the 16 bit frame buffer
        "vec3 stored(vec2 p)\n"
        "{\n"
        "    p = clamp(p, vec2(0.0), size - 1.0);\n"
        "    vec3 colour = texture2D(picture, (p + 0.5) / size).rgb;\n"
        "    vec3 steps = vec3(31.0, 63.0, 31.0);\n"
        "    return floor(colour * steps + (pattern(p) + 0.5) / 16.0) / steps;\n"
        "}\n"
        // The filter on the way to the monitor: neighbours count unless they are another thing altogether
        "vec3 shown(vec2 p)\n"
        "{\n"
        "    vec3 here = stored(p), limit = vec3(1.5 / 31.0, 1.5 / 63.0, 1.5 / 31.0);\n"
        "    vec3 sum = here;\n"
        "    for(int q = 0; q < 3; ++q)\n"
        "    {\n"
        "        vec3 off = stored(p + vec2(q == 0 ? -1.0 : float(q), 0.0)) - here;\n"
        "        sum += here + off * step(abs(off), limit);\n"
        "    }\n"
        "    return sum * 0.25;\n"
        "}\n"
        "void main()\n"
        "{\n"
        "    vec2 p = at * size;\n"
        "    vec3 colour;\n"
        "    if(isScaled < 0.5)\n"
        "        colour = shown(floor(p));\n"
        "    else\n"
        "    {\n"
        // Pixels with soft edges, as on a tube
        "        vec2 corner = floor(p - 0.5), part = smoothstep(0.15, 0.85, p - 0.5 - corner);\n"
        "        colour = mix(mix(shown(corner), shown(corner + vec2(1.0, 0.0)), part.x),\n"
        "                     mix(shown(corner + vec2(0.0, 1.0)), shown(corner + vec2(1.0, 1.0)), part.x), part.y);\n"
        "    }\n"
        "    gl_FragColor = vec4(pow(colour, vec3(1.0 / 1.3)), 1.0);\n"
        "}\n";

    GLuint compile(GLenum type, const char* source)
    {
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, NULL);
        glCompileShader(shader);
        GLint isGood = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &isGood);
        if(!isGood)
        {
            char text[1024] = {0};
            glGetShaderInfoLog(shader, sizeof(text) - 1, NULL, text);
            Ogre::LogManager::getSingleton().logMessage(Ogre::LML_CRITICAL, "[VoodooLook]: " + Ogre::String(text));
        }
        return shader;
    }
}

const char* VoodooLook::getTitle(int mode)
{
    return mode == On ? "On" : mode == Lines480 ? "On, 480 lines" : "Off";
}

VoodooLook::VoodooLook() : mMode(Off), mIsBroken(false), mProgram(0), mPicture(0), mWidth(0), mHeight(0)
{
}

bool VoodooLook::prepare(int width, int height)
{
    if(!mProgram)
    {
        const GLuint vertex = compile(GL_VERTEX_SHADER, vertexSource), fragment = compile(GL_FRAGMENT_SHADER, fragmentSource);
        mProgram = glCreateProgram();
        glAttachShader(mProgram, vertex);
        glAttachShader(mProgram, fragment);
        glLinkProgram(mProgram);
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        GLint isGood = 0;
        glGetProgramiv(mProgram, GL_LINK_STATUS, &isGood);
        if(!isGood)
        {
            mIsBroken = true;
            return false;
        }
        glGenTextures(1, &mPicture);
    }

    glBindTexture(GL_TEXTURE_2D, mPicture);
    if(width != mWidth || height != mHeight)
    {
        mWidth = width;
        mHeight = height;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    return true;
}

void VoodooLook::postRenderTargetUpdate(const Ogre::RenderTargetEvent& evt)
{
    if(mMode == Off || mIsBroken || !GLEW_VERSION_2_0)
        return;

    const int width = evt.source->getWidth(), height = evt.source->getHeight();
    if(width < 1 || height < 1)
        return;

    // Everything is put back as it was, Ogre does not know of this.
    GLint program = 0, unit = 0, arrays = 0, elements = 0, unpack = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrays);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &elements);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);

    glActiveTexture(GL_TEXTURE0);
    GLint texture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    if(GLEW_VERSION_2_1)
    {
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }

    if(prepare(width, height))
    {
        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, width, height);
        glReadBuffer(GL_BACK);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);

        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glDisable(GL_ALPHA_TEST);
        glDisable(GL_VERTEX_PROGRAM_ARB);
        glDisable(GL_FRAGMENT_PROGRAM_ARB);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

        const bool isScaled = mMode == Lines480 && height > 480;
        const float lines = isScaled ? 480.0f : static_cast<float>(height);
        const float columns = isScaled ? floorf(480.0f * width / height + 0.5f) : static_cast<float>(width);
        glUseProgram(mProgram);
        glUniform1i(glGetUniformLocation(mProgram, "picture"), 0);
        glUniform2f(glGetUniformLocation(mProgram, "size"), columns, lines);
        glUniform1f(glGetUniformLocation(mProgram, "isScaled"), isScaled ? 1.0f : 0.0f);

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBegin(GL_TRIANGLES);
        glVertex2f(-1.0f, -1.0f);
        glVertex2f(3.0f, -1.0f);
        glVertex2f(-1.0f, 3.0f);
        glEnd();
    }

    glBindTexture(GL_TEXTURE_2D, texture);
    if(GLEW_VERSION_2_1)
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glUseProgram(program);
    glPopClientAttrib();
    glPopAttrib();
    glBindBuffer(GL_ARRAY_BUFFER, arrays);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, elements);
    glActiveTexture(unit);
}

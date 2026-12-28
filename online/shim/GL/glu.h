#pragma once
// Only the names of errors were wanted from GLU.
inline const unsigned char* gluErrorString(unsigned int) { return reinterpret_cast<const unsigned char*>("OpenGL error"); }
#ifdef GL_TEXTURE_2D
// The driver makes the smaller levels itself, since OpenGL 1.4.
inline int gluBuild2DMipmaps(GLenum target, GLint internal, GLsizei w, GLsizei h, GLenum format, GLenum type, const void* data)
{
    glTexParameteri(target, 0x8191 /* GL_GENERATE_MIPMAP */, 1);
    glTexImage2D(target, 0, internal, w, h, 0, format, type, data);
    return 0;
}
inline int gluBuild1DMipmaps(GLenum target, GLint internal, GLsizei w, GLenum format, GLenum type, const void* data)
{
    glTexParameteri(target, 0x8191, 1);
    glTexImage1D(target, 0, internal, w, 0, format, type, data);
    return 0;
}
#endif

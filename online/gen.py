# Writes build.ninja: gen.py WORK SOURCE, called by build.sh
import glob,os,sys
W,P=os.path.abspath(sys.argv[1]),os.path.abspath(sys.argv[2]); O=W+'/ogre'
ZIG='python3 -m ziglang'

def prepare():
    import shutil
    os.makedirs(W+'/gen/sub/Plugins/ParticleFX',exist_ok=True)
    s=open(W+'/ois/includes/OISPrereqs.h.in').read()
    for a,b in (('@OIS_MAJOR_VERSION@','1'),('@OIS_MINOR_VERSION@','5'),('@OIS_PATCH_VERSION@','1'),('@OIS_SOVERSION@','1.5.1')): s=s.replace(a,b)
    open(W+'/gen/OISPrereqs.h','w').write(s)
    s=open(P+'/ogre/src/PowerslideRemakeConfig.h.in').read()
    sha=os.popen(f'git -C {P} rev-parse --short HEAD').read().strip() or 'local'
    day=os.popen(f'git -C {P} show -s --format=%cs HEAD').read().strip() or 'local'
    for a,b in (('MAJOR','1'),('MINOR','21'),('BUILD_SHA',sha),('BUILD_DATE',day),('BUILD','0')): s=s.replace('@PowerslideRemake_VERSION_%s@'%a,b)
    open(W+'/gen/PowerslideRemakeConfig.h','w').write(s)
    for h in ('SdkTrays.h','InputContext.h'): shutil.copy(O+'/Samples/Common/include/'+h,W+'/gen/')
    shutil.copy(O+'/PlugIns/ParticleFX/include/OgreParticleFXPlugin.h',W+'/gen/sub/Plugins/ParticleFX/')
    # The assets folder goes into the program.
    A=P+'/assets'; F=[]
    for d in 'SdkTrays materials materials/multilight materials/fog particles materialsUI scripts scripts/models scripts/scene'.split():
        F+=[('assets/'+d,f,f'{A}/{d}/{f}') for f in sorted(os.listdir(f'{A}/{d}')) if os.path.isfile(f'{A}/{d}/{f}')]
    for d in 'x2','x4': F+=[('assets/luts',d+'/'+f,f'{A}/luts/{d}/{f}') for f in sorted(os.listdir(f'{A}/luts/{d}'))]
    o='#pragma clang diagnostic ignored "-Wc23-extensions"\nstruct EmbeddedFile { const char* folder; const char* name; const unsigned char* data; unsigned int size; };\n'
    for i,f in enumerate(F): o+=f'static const unsigned char f{i}[] = {{\n#embed "{f[2]}" suffix(,)\n0 }};\n'
    o+='const struct EmbeddedFile embeddedFiles[] = {\n'+''.join(f'{{"{f[0]}", "{f[1]}", f{i}, sizeof(f{i}) - 1}},\n' for i,f in enumerate(F))+'};\nconst unsigned int embeddedFilesCount = %d;\n'%len(F)
    open(W+'/gen/assets.c','w').write(o)
prepare()

out=open(W+'/build.ninja','w')
def pr(*a): print(*a,file=out)
pr('rule cc\n  command = $c -MMD -MF $out.d $f -c $in -o $out\n  depfile = $out.d\n  deps = gcc\n  description = $in')
pr('rule ar\n  command = rm -f $out && %s ar rcs $out $in'%ZIG)
pr('rule ld\n  command = $c -o $out $in $l')
for T in ('linux','windows'):
    win=T=='windows'
    tgt='x86_64-windows-gnu' if win else 'x86_64-linux-gnu.2.28'
    cc=f'{ZIG} cc -target {tgt}'; cxx=f'{ZIG} c++ -target {tgt}'
    B=f'{W}/{T}'
    plat='WIN32' if win else 'GLX'; gplat='Win32' if win else 'GLX'
    base='-O2 -DNDEBUG -w -fno-sanitize=all -fno-strict-aliasing -fsigned-char -msse2 -mcpu=x86_64_v2' + (' -DWIN32 -D_WIN32_WINNT=0x0601 -Wno-narrowing -Wno-c++11-narrowing' if win else f' -I{W}/xinc/linux')
    std=f' -std=gnu++11 -fexceptions -ferror-limit=0 -include {P}/online/shim/traits.h'
    ogre=f' -I{W}/gen -I{P}/online/shim -I{O}/OgreMain/include -I{O}/OgreMain/include/{plat} -I{O}/OgreMain/include/Threading -I{O}/OgreMain/src/nedmalloc -I{O}/Components/Overlay/include -I{O}/PlugIns/ParticleFX/include -I{O}/RenderSystems/GL/include -I{O}/RenderSystems/GL/include/{gplat} -I{O}/RenderSystems/GL/src/{gplat} -I{O}/RenderSystems/GL/src/GLSL/include -I{O}/RenderSystems/GL/src/atifs/include -I{O}/RenderSystems/GL/src/nvparse -I{O}/RenderSystems/GL/src/StateCacheManager -DGLEW_STATIC -DGLEW_NO_GLU'+(f' -I{O}/RenderSystems/GL/src/nvparse/winheaders' if win else '')
    objs={}
    def lib(name,srcs,flags):
        l=[]
        for s in srcs:
            o=f'{B}/{name}/'+s.replace(W+'/','').replace(P+'/','').replace('/','_')+'.o'
            c=cc if s.endswith('.c') else cxx
            f=base+flags+('' if s.endswith('.c') else std)
            pr(f'build {o}: cc {s}\n  c = {c}\n  f = {f}'); l.append(o)
        pr(f'build {B}/lib{name}.a: ar '+' '.join(l)); objs[name]=f'{B}/lib{name}.a'
    G=glob.glob
    ex={'OgreFreeImageCodec','OgreDDSCodec','OgrePVRTCCodec','OgreETCCodec','OgreZip','OgreAPKZipArchive','OgreSearchOps','OgreFileSystemLayerNoOp'}
    s=[x for x in sorted(G(O+'/OgreMain/src/*.cpp')) if os.path.basename(x)[:-4] not in ex]+[O+'/OgreMain/src/Threading/OgreDefaultWorkQueueStandard.cpp']
    s+=[x for x in G(f'{O}/OgreMain/src/{plat}/*.cpp') if not any(k in x for k in ('ConfigDialog','ErrorDialog','WinRT','DirectXMath'))]
    s+=[P+'/online/shim/ogre_shim.cpp']+([] if win else [O+'/OgreMain/src/OgreSearchOps.cpp'])
    lib('ogre',s,ogre+f' -I{W}/stb')
    lib('overlay',G(O+'/Components/Overlay/src/*.cpp'),ogre+f' -I{W}/ft/include')
    gl=O+'/RenderSystems/GL/src'
    lib('gl',[x for x in G(gl+'/*.cpp')+G(gl+'/GLSL/src/*.cpp')+G(gl+'/atifs/*.cpp')+G(gl+'/atifs/src/*.cpp')+G(gl+'/nvparse/*.cpp')+G(f'{gl}/{gplat}/*.cpp') if 'test_main' not in x and 'EngineDll' not in x]+[gl+'/StateCacheManager/OgreGLNullStateCacheManagerImp.cpp',gl+'/StateCacheManager/OgreGLNullUniformCacheImp.cpp'],ogre)
    lib('pfx',[x for x in G(O+'/PlugIns/ParticleFX/src/*.cpp') if 'Dll' not in x],ogre)
    F=W+'/ft/src/'
    lib('ft',[F+x for x in 'base/ftsystem.c base/ftinit.c base/ftdebug.c base/ftbase.c base/ftbitmap.c base/ftglyph.c base/ftmm.c autofit/autofit.c truetype/truetype.c sfnt/sfnt.c smooth/smooth.c raster/raster.c psnames/psnames.c cff/cff.c psaux/psaux.c pshinter/pshinter.c type1/type1.c cid/type1cid.c pfr/pfr.c type42/type42.c winfonts/winfnt.c pcf/pcf.c bdf/bdf.c gzip/ftgzip.c lzw/ftlzw.c sdf/sdf.c svg/svg.c'.split()],f' -DFT2_BUILD_LIBRARY -I{W}/ft/include')
    sf=P+'/sfml/src/SFML'; plt='Win32' if win else 'Unix'
    mt=lambda l:[x for x in l]
    lib('sfml',G(sf+'/System/*.cpp')+G(f'{sf}/System/{plt}/*.cpp')+G(sf+'/Network/*.cpp')+G(f'{sf}/Network/{plt}/*.cpp'),f' -DSFML_STATIC -I{P}/sfml/include -I{P}/sfml/src')
    lib('lua',[x for x in G(P+'/lua/src/*.c')+G(P+'/lua/src/*.cpp') if os.path.basename(x) not in('lua.c','luac.c')],f' -I{P}/lua/src')
    lib('misc',G(P+'/tools/jsonxx/src/*.cpp')+G(P+'/tools/jsonxx/src/*.cc')+G(P+'/multislider/client/source/*.cpp')+[x for x in G(P+'/simpleini/src/*.c')+G(P+'/simpleini/src/*.cpp') if 'snippets' not in x],f' -DSFML_STATIC -I{P}/sfml/include -I{P}/tools/jsonxx/src -I{P}/multislider/client/source -I{P}/simpleini/src')
    lib('audio',G(sf+'/Audio/*.cpp'),f' -DSFML_STATIC -DAL_LIBTYPE_STATIC -I{P}/sfml/include -I{P}/sfml/src -I{W}/openal/include -I{W}/openal/include/AL -I{P}/ogg_vorbis/libogg/include -I{P}/ogg_vorbis/libvorbis/include')
    V=P+'/ogg_vorbis'
    lib('vorbis',G(V+'/libogg/src/*.c')+[x for x in G(V+'/libvorbis/lib/*.c') if os.path.basename(x) not in ('psytune.c','tone.c','barkmel.c','misc.c')],f' -I{V}/libogg/include -I{V}/libvorbis/include -I{V}/libvorbis/lib')
    src=[]
    for r,d,fs in os.walk(P+'/ogre/src'):
        if '/res' in r: continue
        src+=[r+'/'+f for f in fs if f.endswith('.cpp') and f!='pcheader.cpp']
    game=ogre+f' -include {P}/ogre/src/pcheader.h -DSFML_STATIC -I{W}/gen/sub -I{W}/ois/includes -I{P}/ogre/src -I{P}/sfml/include -I{P}/lua/src -I{P}/tools/jsonxx/src -I{P}/multislider/client/source -I{P}/simpleini/src'
    lib('game',sorted(src)+[W+'/ois/src/'+x for x in ('OISException.cpp','OISKeyboard.cpp','OISObject.cpp','OISInputManager_core.cpp') if os.path.exists(W+'/ois/src/'+x)],game)
    lib('assets',[W+'/gen/assets.c'],'')
    order=['game','assets','audio','vorbis','overlay','gl','pfx','ogre','ft','misc','lua','sfml']
    L='/usr/lib/x86_64-linux-gnu/'
    l=('-Wl,--subsystem,windows -lopengl32 -lglu32 -lgdi32 -luser32 -lws2_32 -lwinmm -lole32 -lshell32 -ladvapi32 -luuid -lavrt -lksuser' if win else f'{L}libX11.so.6 {L}libXrandr.so.2 {L}libXext.so.6 {L}libGL.so.1 -lm -ldl -lpthread -lrt -Wl,--allow-shlib-undefined -Wl,-z,noexecstack')
    if win: l=W+'/gen/app.res '+l
    exe=f'{W}/{T}/PowerslideOnline'+('.exe' if win else '')
    pr(f'build {exe}: ld '+' '.join(objs[k] for k in order)+f'\n  c = {cxx} -s\n  l = -Wl,--start-group '+f'{W}/openal-{T}/'+('libOpenAL32.a' if win else 'libopenal.a')+' '+' '.join(objs[k] for k in order)+f' -Wl,--end-group {l}')
    for k in objs: pr(f'build {T}-{k}: phony {objs[k]}')
    pr(f'build {T}: phony {exe}')

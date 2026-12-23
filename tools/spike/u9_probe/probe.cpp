// SPIKE (THROWAWAY): U9 capability probe.
// Logs GL driver strings, limits and extensions, and runs small
// conformance-style checks for every feature the renderer spike uses.
// Uses synthetic data only. Output goes to the log and to u9_probe.txt
// in the app's preference path.
#include <SDL.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static std::string g_out;
static std::vector<std::string> g_ext;

static void line(const std::string& s) {
    SDL_Log("%s", s.c_str());
    g_out += s + "\n";
}

static void report(const char* name, bool ok, const std::string& detail) {
    line(std::string(ok ? "[PASS] " : "[FAIL] ") + name + ": " + detail);
}

static bool hasExt(const char* e) {
    for (const auto& x : g_ext) if (x == e) return true;
    return false;
}

static std::string getStr(GLenum e) {
    const GLubyte* s = glGetString(e);
    return s ? reinterpret_cast<const char*>(s) : "(null)";
}

static GLint getInt(GLenum e) {
    GLint v = 0;
    glGetIntegerv(e, &v);
    return v;
}

static GLuint compile(GLenum type, const char* src, std::string& log) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512] = {0};
        glGetShaderInfoLog(s, sizeof(buf) - 1, nullptr, buf);
        log = buf;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* win = SDL_CreateWindow("u9_probe", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, 400, 240,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
    SDL_GLContext ctx = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!ctx) {
        line(std::string("[FAIL] context: could not create GL ES 3.0 context: ") + SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // ---- Identity (answers A1: actual GPU vendor/model) ----
    line("== IDENTITY ==");
    line("GL_VENDOR=" + getStr(GL_VENDOR));
    line("GL_RENDERER=" + getStr(GL_RENDERER));
    line("GL_VERSION=" + getStr(GL_VERSION));
    line("GLSL_VERSION=" + getStr(GL_SHADING_LANGUAGE_VERSION));

    GLint n = getInt(GL_NUM_EXTENSIONS);
    for (GLint i = 0; i < n; ++i) {
        const GLubyte* e = glGetStringi(GL_EXTENSIONS, i);
        if (e) g_ext.emplace_back(reinterpret_cast<const char*>(e));
    }
    line("EXTENSION_COUNT=" + std::to_string(g_ext.size()));
    for (const auto& e : g_ext) line("EXT " + e);

    // ---- Limits ----
    line("== LIMITS ==");
    line("MAX_TEXTURE_SIZE=" + std::to_string(getInt(GL_MAX_TEXTURE_SIZE)));
    line("MAX_TEXTURE_IMAGE_UNITS=" + std::to_string(getInt(GL_MAX_TEXTURE_IMAGE_UNITS)));
    line("MAX_FRAGMENT_UNIFORM_VECTORS=" + std::to_string(getInt(GL_MAX_FRAGMENT_UNIFORM_VECTORS)));
    line("MAX_VERTEX_UNIFORM_VECTORS=" + std::to_string(getInt(GL_MAX_VERTEX_UNIFORM_VECTORS)));
    line("MAX_VARYING_VECTORS=" + std::to_string(getInt(GL_MAX_VARYING_VECTORS)));
    line("MAX_COLOR_ATTACHMENTS=" + std::to_string(getInt(GL_MAX_COLOR_ATTACHMENTS)));
    line("MAX_UNIFORM_BLOCK_SIZE=" + std::to_string(getInt(GL_MAX_UNIFORM_BLOCK_SIZE)));
    line("NUM_PROGRAM_BINARY_FORMATS=" + std::to_string(getInt(GL_NUM_PROGRAM_BINARY_FORMATS)));

    // ---- Checks ----
    line("== CHECKS ==");

    // C1: ES 3.0 or newer
    std::string ver = getStr(GL_VERSION);
    report("C1_es3", ver.find("OpenGL ES 3") != std::string::npos, ver);

    // C2: highp float in the fragment stage (feeds U4)
    {
        GLint range[2] = {0, 0}, prec = 0;
        glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &prec);
        report("C2_fragment_highp", prec != 0,
               "range=[" + std::to_string(range[0]) + "," + std::to_string(range[1]) +
                   "] precision_bits=" + std::to_string(prec));
        glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_MEDIUM_FLOAT, range, &prec);
        line("INFO fragment_mediump range=[" + std::to_string(range[0]) + "," +
             std::to_string(range[1]) + "] precision_bits=" + std::to_string(prec));
    }

    // C3: combiner-style shader (3 samplers + uniform block) compiles and links (feeds U1, U6)
    {
        const char* vs =
            "#version 300 es\n"
            "layout(location=0) in vec3 aPos;\n"
            "layout(location=1) in vec2 aUV;\n"
            "layout(std140) uniform Mats { mat4 mvp; };\n"
            "out vec2 vUV;\n"
            "void main(){ vUV=aUV; gl_Position=mvp*vec4(aPos,1.0); }\n";
        const char* fs =
            "#version 300 es\n"
            "precision highp float;\n"
            "in vec2 vUV;\n"
            "uniform sampler2D t0; uniform sampler2D t1; uniform sampler2D t2;\n"
            "layout(std140) uniform Comb { vec4 constColor; };\n"
            "out vec4 o;\n"
            "void main(){\n"
            "  vec4 a=texture(t0,vUV), b=texture(t1,vUV), c=texture(t2,vUV);\n"
            "  o = mix(a*b, c, constColor.a);\n"
            "}\n";
        std::string log;
        GLuint v = compile(GL_VERTEX_SHADER, vs, log);
        GLuint f = v ? compile(GL_FRAGMENT_SHADER, fs, log) : 0;
        bool linked = false;
        if (v && f) {
            GLuint p = glCreateProgram();
            glAttachShader(p, v);
            glAttachShader(p, f);
            Uint64 t0 = SDL_GetPerformanceCounter();
            glLinkProgram(p);
            GLint ok = 0;
            glGetProgramiv(p, GL_LINK_STATUS, &ok);
            Uint64 t1 = SDL_GetPerformanceCounter();
            linked = ok != 0;
            double ms = 1000.0 * double(t1 - t0) / double(SDL_GetPerformanceFrequency());
            report("C3_combiner_shader", linked, "link_ms=" + std::to_string(ms));
            glDeleteProgram(p);
        } else {
            report("C3_combiner_shader", false, log);
        }
        if (v) glDeleteShader(v);
        if (f) glDeleteShader(f);
    }

    // C4: offscreen RGBA8 + depth24 (and depth16) framebuffer, with readback (feeds U5, U7)
    for (GLenum depthFmt : {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT16}) {
        GLuint tex = 0, rb = 0, fbo = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 400, 240, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenRenderbuffers(1, &rb);
        glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorage(GL_RENDERBUFFER, depthFmt, 400, 240);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb);
        bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        bool readOk = false;
        if (complete) {
            glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            unsigned char px[4] = {0, 0, 0, 0};
            glReadPixels(10, 10, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            readOk = px[0] == 255 && px[1] == 0 && px[2] == 0 && px[3] == 255;
        }
        report(depthFmt == GL_DEPTH_COMPONENT24 ? "C4_fbo_depth24" : "C4_fbo_depth16",
               complete && readOk,
               std::string("complete=") + (complete ? "1" : "0") + " readback=" + (readOk ? "1" : "0"));
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteRenderbuffers(1, &rb);
        glDeleteTextures(1, &tex);
    }

    // C5: LUT textures (lighting tables are sampled from a 256x1 texture) (feeds U2)
    {
        std::vector<unsigned char> lut(256);
        for (int i = 0; i < 256; ++i) lut[i] = static_cast<unsigned char>(i);
        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 256, 1, 0, GL_RED, GL_UNSIGNED_BYTE, lut.data());
        GLenum err = glGetError();
        report("C5_lut_r8", err == GL_NO_ERROR, "glError=" + std::to_string(err));
        glDeleteTextures(1, &tex);
    }

    // C6: GPU timer queries (needed for S1 GPU time) (feeds U7)
    report("C6_timer_query", hasExt("GL_EXT_disjoint_timer_query"),
           hasExt("GL_EXT_disjoint_timer_query") ? "GL_EXT_disjoint_timer_query present"
                                                 : "missing: use CPU frame times only");

    // C7: program binary support (shader cache) (feeds U6)
    report("C7_program_binary", getInt(GL_NUM_PROGRAM_BINARY_FORMATS) > 0,
           "formats=" + std::to_string(getInt(GL_NUM_PROGRAM_BINARY_FORMATS)));

    // C8: informational compression/extension support
    line(std::string("INFO ASTC_LDR=") + (hasExt("GL_KHR_texture_compression_astc_ldr") ? "1" : "0"));
    line("INFO ETC2=1 (core in ES 3.0)");
    line(std::string("INFO ANISOTROPIC=") + (hasExt("GL_EXT_texture_filter_anisotropic") ? "1" : "0"));

    // Write results next to the app's preferences.
    char* pref = SDL_GetPrefPath("onengine", "u9_probe");
    if (pref) {
        std::string path = std::string(pref) + "u9_probe.txt";
        if (FILE* f = std::fopen(path.c_str(), "w")) {
            std::fwrite(g_out.data(), 1, g_out.size(), f);
            std::fclose(f);
            SDL_Log("results written to %s", path.c_str());
        }
        SDL_free(pref);
    }

    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

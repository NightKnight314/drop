// Draws the pet with OpenGL 3.3 into memory, for Windows and Linux. Reading the picture back costs
// little at this size, and handing the system finished pixels is the one way to a see-through
// window that works the same with every graphics driver.

// The few parts of OpenGL used here, declared by hand because Windows has no header for them.
typedef unsigned GLenum, GLuint;
typedef int GLint, GLsizei;
#ifdef _WIN32
#define GLCALL __stdcall
#else
#define GLCALL
#endif
#define GL_CALLS(X)                                                                                  \
    X(void, ActiveTexture, (GLenum))                                                                 \
    X(void, AttachShader, (GLuint, GLuint))                                                          \
    X(void, BindBuffer, (GLenum, GLuint))                                                            \
    X(void, BindBufferBase, (GLenum, GLuint, GLuint))                                                \
    X(void, BindFramebuffer, (GLenum, GLuint))                                                       \
    X(void, BindTexture, (GLenum, GLuint))                                                           \
    X(void, BindVertexArray, (GLuint))                                                               \
    X(void, BlendFunc, (GLenum, GLenum))                                                             \
    X(void, BufferData, (GLenum, ptrdiff_t, const void *, GLenum))                                   \
    X(GLenum, CheckFramebufferStatus, (GLenum))                                                      \
    X(void, Clear, (unsigned))                                                                       \
    X(void, ClearColor, (float, float, float, float))                                                \
    X(void, CompileShader, (GLuint))                                                                 \
    X(GLuint, CreateProgram, (void))                                                                 \
    X(GLuint, CreateShader, (GLenum))                                                                \
    X(void, Disable, (GLenum))                                                                       \
    X(void, DrawArrays, (GLenum, GLint, GLsizei))                                                    \
    X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei))                                  \
    X(void, Enable, (GLenum))                                                                        \
    X(void, EnableVertexAttribArray, (GLuint))                                                       \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))                           \
    X(void, GenBuffers, (GLsizei, GLuint *))                                                         \
    X(void, GenFramebuffers, (GLsizei, GLuint *))                                                    \
    X(void, GenTextures, (GLsizei, GLuint *))                                                        \
    X(void, GenVertexArrays, (GLsizei, GLuint *))                                                    \
    X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei *, char *))                                 \
    X(void, GetProgramiv, (GLuint, GLenum, GLint *))                                                 \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, char *))                                  \
    X(void, GetShaderiv, (GLuint, GLenum, GLint *))                                                  \
    X(GLuint, GetUniformBlockIndex, (GLuint, const char *))                                          \
    X(void, LinkProgram, (GLuint))                                                                   \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))                    \
    X(void, PixelStorei, (GLenum, GLint))                                                            \
    X(void, Scissor, (GLint, GLint, GLsizei, GLsizei))                                               \
    X(void, ShaderSource, (GLuint, GLsizei, const char *const *, const GLint *))                     \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint))                                                  \
    X(void, UniformBlockBinding, (GLuint, GLuint, GLuint))                                           \
    X(void, UseProgram, (GLuint))                                                                    \
    X(void, VertexAttribDivisor, (GLuint, GLuint))                                                   \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, uint8_t, GLsizei, const void *))            \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei))
#define X(result, name, args) static result(GLCALL *gl##name) args;
GL_CALLS(X)
#undef X
enum {
    GL_TRIANGLES = 4, GL_TRIANGLE_STRIP = 5, GL_ONE = 1, GL_BLEND = 0x0BE2, GL_SCISSOR_TEST = 0x0C11, GL_PACK_ROW_LENGTH = 0x0D02,
    GL_TEXTURE_2D = 0x0DE1,
    GL_UNSIGNED_BYTE = 0x1401, GL_FLOAT = 0x1406, GL_LINEAR = 0x2601, GL_TEXTURE_MAG_FILTER = 0x2800,
    GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803,
    GL_COLOR_BUFFER_BIT = 0x4000, GL_RGBA8 = 0x8058, GL_BGRA = 0x80E1, GL_CLAMP_TO_BORDER = 0x812D,
    GL_RG = 0x8227, GL_RG32F = 0x8230, GL_TEXTURE0 = 0x84C0, GL_ARRAY_BUFFER = 0x8892, GL_STREAM_DRAW = 0x88E0,
    GL_UNIFORM_BUFFER = 0x8A11, GL_FRAGMENT_SHADER = 0x8B30, GL_VERTEX_SHADER = 0x8B31,
    GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82, GL_FRAMEBUFFER_COMPLETE = 0x8CD5,
    GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_FRAMEBUFFER = 0x8D40,
};

static bool openContext(void);           // the host's: make an OpenGL 3.3 context current
static void *findCall(const char *name);  // and look up its functions
static void complain(const char *what, const char *why);

static GLuint gBlobs, gDrop, gLookBuffer, gDotBuffer, gBlobShape, gNoShape, gField, gFieldInto, gPicture, gPictureInto;
static int gFieldSide, gPictureSide;

static GLuint shader(GLenum kind, const char *code) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &code, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok) return s;
    char log[1024] = "";
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    complain("the graphics driver refused the shader", log);
    return 0;
}

static GLuint program(const char *vertex, const char *fragment) {
    GLuint v = shader(GL_VERTEX_SHADER, vertex), f = shader(GL_FRAGMENT_SHADER, fragment);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok) {
        GLuint look = glGetUniformBlockIndex(p, "Look");
        if (look != ~0u) glUniformBlockBinding(p, look, 0);
        return p;
    }
    char log[1024] = "";
    glGetProgramInfoLog(p, sizeof log, NULL, log);
    complain("the graphics driver refused the shaders together", log);
    return 0;
}

static bool openDrawing(void) {
    if (gDrop) return true;
    if (!openContext()) return false;
#define X(result, name, args)                                                             \
    if (!(gl##name = (result(GLCALL *) args)findCall("gl" #name))) {                      \
        complain("this computer's graphics driver has no OpenGL 3.3", "gl" #name);        \
        return false;                                                                     \
    }
    GL_CALLS(X)
#undef X
    gBlobs = program(kBlobVertex, kBlobFragment);
    if (gBlobs) gDrop = program(kDropVertex, kDropFragment);
    if (!gDrop) return false;
    glGenBuffers(1, &gLookBuffer);
    glGenBuffers(1, &gDotBuffer);
    glGenVertexArrays(1, &gNoShape);
    glGenVertexArrays(1, &gBlobShape);
    glBindVertexArray(gBlobShape);
    glBindBuffer(GL_ARRAY_BUFFER, gDotBuffer);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, NULL);
    // Each particle is drawn twice: its tight blob, then its broad one.
    glVertexAttribDivisor(0, 2);
    glBlendFunc(GL_ONE, GL_ONE);
    glClearColor(0, 0, 0, 0);
    return true;
}

// Make `texture` a `side` square that `into` draws to.
static bool sized(GLuint *texture, GLuint *into, int *was, int side, GLint format, GLenum parts, GLenum type) {
    if (*was == side) return true;
    if (!*texture) {
        glGenTextures(1, texture);
        glGenFramebuffers(1, into);
    }
    glBindTexture(GL_TEXTURE_2D, *texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format, side, side, 0, parts, type, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glBindFramebuffer(GL_FRAMEBUFFER, *into);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
    *was = side;
    return true;
}

static int pictureSide(const float *u) { return (int)lround((double)u[0] * u[1]); }

/// Draw into `px`: premultiplied BGRA, top row first, `pictureSide(u)` pixels square.
static bool drawPet(const float *u, size_t n, const float *dots, size_t m, uint8_t *px) {
    int points = (int)u[0], side = pictureSide(u);
    // One texel a point: the field is smooth, and the shader samples it bicubically.
    if (!sized(&gField, &gFieldInto, &gFieldSide, points, GL_RG32F, GL_RG, GL_FLOAT)) return false;
    if (!sized(&gPicture, &gPictureInto, &gPictureSide, side, GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE)) return false;
    glBindBuffer(GL_UNIFORM_BUFFER, gLookBuffer);
    glBufferData(GL_UNIFORM_BUFFER, (ptrdiff_t)(n * sizeof(float)), u, GL_STREAM_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, gLookBuffer);
    glActiveTexture(GL_TEXTURE0);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, gFieldInto);
    glViewport(0, 0, points, points);
    glClear(GL_COLOR_BUFFER_BIT);
    if (m >= 2) {
        glEnable(GL_BLEND);
        glUseProgram(gBlobs);
        glBindVertexArray(gBlobShape);
        glBindBuffer(GL_ARRAY_BUFFER, gDotBuffer);
        glBufferData(GL_ARRAY_BUFFER, (ptrdiff_t)(m * sizeof(float)), dots, GL_STREAM_DRAW);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)m);
        glDisable(GL_BLEND);
    }
    memset(px, 0, (size_t)side * (size_t)side * 4);
    if (m < 2) return true;
    // Most of the window is empty, so draw and read back only what the liquid and its shadow reach.
    float reach = u[6] + u[2], lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (size_t i = 0; i < m; i++) {
        lo[i & 1] = fminf(lo[i & 1], dots[i] - reach);
        hi[i & 1] = fmaxf(hi[i & 1], dots[i] + reach);
    }
    int x = (int)clampTo(floor(lo[0] * u[1]), 0, side), w = (int)clampTo(ceil(hi[0] * u[1]), 0, side) - x;
    int y = (int)clampTo(floor((u[0] - hi[1]) * u[1]), 0, side), h = (int)clampTo(ceil((u[0] - lo[1]) * u[1]), 0, side) - y;
    if (w <= 0 || h <= 0) return true;
    glBindFramebuffer(GL_FRAMEBUFFER, gPictureInto);
    glViewport(0, 0, side, side);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w, h);
    glUseProgram(gDrop);
    glBindVertexArray(gNoShape);
    glBindTexture(GL_TEXTURE_2D, gField);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);
    glPixelStorei(GL_PACK_ROW_LENGTH, side);
    glReadPixels(x, y, w, h, GL_BGRA, GL_UNSIGNED_BYTE, px + ((size_t)y * (size_t)side + (size_t)x) * 4);
    return true;
}

// A PNG without compression, which needs no library.
static uint32_t gCrc;
static void putPng(FILE *f, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        gCrc ^= p[i];
        for (int k = 0; k < 8; k++) gCrc = gCrc >> 1 ^ (gCrc & 1 ? 0xEDB88320u : 0);
    }
    fwrite(p, 1, n, f);
}
static void put32(FILE *f, uint32_t v) {
    putPng(f, (uint8_t[]){(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}, 4);
}
static void startPart(FILE *f, const char *name, uint32_t size) {
    put32(f, size);
    gCrc = ~0u;
    putPng(f, (const uint8_t *)name, 4);
}
static bool writePng(const char *path, const uint8_t *bgra, uint32_t w, uint32_t h) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    uint32_t row = w * 3 + 1, a = 1, b = 0;
    uint8_t *line = malloc(row);
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    startPart(f, "IHDR", 13);
    put32(f, w);
    put32(f, h);
    putPng(f, (uint8_t[]){8, 2, 0, 0, 0}, 5);
    put32(f, ~gCrc);
    startPart(f, "IDAT", 2 + h * (5 + row) + 4);
    putPng(f, (uint8_t[]){0x78, 1}, 2);
    for (uint32_t y = 0; y < h; y++) {
        line[0] = 0;
        for (uint32_t x = 0; x < w; x++)
            for (int k = 0; k < 3; k++) line[1 + 3 * x + k] = bgra[((size_t)y * w + x) * 4 + 2 - k];
        // One stored block a row; a row must stay under 64 KB.
        putPng(f, (uint8_t[]){y + 1 == h, (uint8_t)row, (uint8_t)(row >> 8), (uint8_t)~row, (uint8_t)(~row >> 8)}, 5);
        putPng(f, line, row);
        for (uint32_t i = 0; i < row; i++) a = (a + line[i]) % 65521, b = (b + a) % 65521;
    }
    put32(f, b << 16 | a);
    put32(f, ~gCrc);
    startPart(f, "IEND", 0);
    put32(f, ~gCrc);
    free(line);
    return !fclose(f);
}

/// Draw off screen into cell `cell` of a contact sheet over a sample desktop, and write the PNG
/// after the last cell. Returns 0 on success.
int32_t pet_shot(const float *u, size_t n, const float *dots, size_t m, uint32_t cell, uint32_t cols, uint32_t rows,
                 const char *path, size_t pathLen) {
    static uint8_t *sheet;
    static size_t sheetWide, sheetHigh;
    if (cell >= cols * rows || !openDrawing()) return 1;
    size_t side = (size_t)pictureSide(u), wide = side * cols, high = side * rows;
    if (!sheet || wide != sheetWide || high != sheetHigh) {
        free(sheet);
        sheet = calloc(wide * high, 4);
        sheetWide = wide, sheetHigh = high;
    }
    uint8_t *px = malloc(side * side * 4);
    if (!sheet || !px || !drawPet(u, n, dots, m, px)) {
        free(px);
        return 1;
    }
    for (size_t y = 0; y < side; y++)
        for (size_t x = 0; x < side; x++) {
            uint8_t *s = px + (y * side + x) * 4;
            uint8_t *t = sheet + ((cell / cols * side + y) * wide + cell % cols * side + x) * 4;
            bool ink = y % 36 > 24 && x > 40 && x < side - 90 && (x / 9 + y / 36) % 6;
            int page = cell % 2 ? (ink ? 120 : 34) : (ink ? 110 : 246);
            for (int k = 0; k < 3; k++) {
                int v = s[k] + page * (255 - s[3]) / 255;
                t[k] = (uint8_t)(v < 255 ? v : 255);
            }
        }
    free(px);
    if (cell + 1 < cols * rows) return 0;
    char *file = copyText(path, pathLen);
    bool ok = writePng(file, sheet, (uint32_t)wide, (uint32_t)high);
    free(file);
    free(sheet);
    sheet = NULL;
    return ok ? 0 : 2;
}

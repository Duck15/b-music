#include "ui/imgui/screens/account/QrCode.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiRender.h"

#include <qrcodegen.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace QrCode {

    namespace {
        constexpr int QUIET = 2;

        struct Code {
            std::string text;
            int size = 0;
            std::vector<uint8_t> dark;
        };

        const Code& codeOf(const std::string& text) {
            static Code cached;
            if (cached.text == text) {
                return cached;
            }
            cached = Code{text, 0, {}};
            std::vector<uint8_t> temp(qrcodegen_BUFFER_LEN_MAX);
            std::vector<uint8_t> qr(qrcodegen_BUFFER_LEN_MAX);
            if (!qrcodegen_encodeText(text.c_str(), temp.data(), qr.data(), qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                                      qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) {
                return cached;
            }
            cached.size = qrcodegen_getSize(qr.data());
            cached.dark.resize((size_t) cached.size * cached.size);
            for (int y = 0; y < cached.size; y++) {
                for (int x = 0; x < cached.size; x++) {
                    cached.dark[(size_t) y * cached.size + x] = qrcodegen_getModule(qr.data(), x, y) ? 1 : 0;
                }
            }
            return cached;
        }

        struct CodeTexture {
            std::string text;
            int pixels = 0;
            uint32_t id = 0;
        };

        CodeTexture codeTexture;

        void releaseTexture() {
            if (codeTexture.id != 0) {
                GLuint id = codeTexture.id;
                UiGL::DeleteTextures(1, &id);
            }
            codeTexture = {};
        }

        uint32_t codeImage(const Code& code, int module) {
            int cells = code.size + QUIET * 2;
            int pixels = module * cells;
            if (codeTexture.id != 0 && codeTexture.text == code.text && codeTexture.pixels == pixels) {
                return codeTexture.id;
            }
            releaseTexture();
            std::vector<unsigned char> rgba((size_t) pixels * pixels * 4, 255);
            for (int row = 0; row < code.size; row++) {
                for (int col = 0; col < code.size; col++) {
                    if (code.dark[(size_t) row * code.size + col] == 0) {
                        continue;
                    }
                    for (int py = 0; py < module; py++) {
                        size_t line = (size_t) ((row + QUIET) * module + py) * pixels;
                        for (int px = 0; px < module; px++) {
                            unsigned char* p = &rgba[(line + (size_t) ((col + QUIET) * module + px)) * 4];
                            p[0] = 0;
                            p[1] = 0;
                            p[2] = 0;
                        }
                    }
                }
            }
            uint32_t id = UiImages::upload(rgba.data(), pixels, pixels);
            if (id != 0) {
                UiGL::BindTexture(UGL_TEXTURE_2D, id);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_NEAREST);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_NEAREST);
            }
            codeTexture = {code.text, pixels, id};
            return id;
        }
    }

    void draw(const std::string& text, float x, float y, float box) {
        UiRender::roundRect(x, y, box, box, 8.0f, UiRender::color(255, 255, 255));
        const Code& code = codeOf(text);
        if (code.size == 0) {
            return;
        }
        float k = UiRender::uiScale * UiRender::pixelScale();
        int cells = code.size + QUIET * 2;
        int module = std::max(1, (int) std::floor(box * k) / cells);
        uint32_t id = codeImage(code, module);
        if (id == 0) {
            return;
        }
        float shown = (float) (module * cells) / k;
        float dx = x + (box - shown) * 0.5f;
        float dy = y + (box - shown) * 0.5f;
        if (UiRender::scaleFactor == 1.0f) {
            dx = UiRender::snapLayout(dx);
            dy = UiRender::snapLayout(dy);
        }
        UiRender::texture(id, dx, dy, shown, shown);
    }

    void release() {
        releaseTexture();
    }
}

#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/EmbeddedImages.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

namespace Logo {

    namespace {
        constexpr unsigned int MID = 0x6366F1u;
        constexpr unsigned int DARK = 0x3730A3u;
        constexpr unsigned int LIGHT = 0xA5B4FCu;
        constexpr size_t CACHE_SIZE = 8;

        struct Clip {
            bool active = false;
            float cx = 0.0f;
            float cy = 0.0f;
            float r = 0.0f;
        };

        struct Entry {
            int pixels = 0;
            uint32_t accent = 0;
            uint32_t texture = 0;
        };

        std::vector<Entry> cache;
        NSVGimage* image = nullptr;
        NSVGrasterizer* rasterizer = nullptr;
        std::vector<bool> clipped;
        Clip clip;
        bool tried = false;

        float attribute(const std::string& tag, const char* name) {
            std::string key = std::string(" ") + name + "=\"";
            size_t at = tag.find(key);
            if (at == std::string::npos) {
                return NAN;
            }
            return std::strtof(tag.c_str() + at + key.size(), nullptr);
        }

        std::string hideClipped(const std::string& text, Clip& found) {
            size_t start = text.find("<clipPath");
            if (start == std::string::npos) {
                return text;
            }
            size_t close = text.find("</clipPath>", start);
            size_t idAt = text.find("id=\"", start);
            size_t circle = text.find("<circle", start);
            if (close == std::string::npos || idAt == std::string::npos || idAt > close ||
                circle == std::string::npos || circle > close) {
                return text;
            }
            size_t idEnd = text.find('"', idAt + 4);
            size_t tagEnd = text.find('>', circle);
            if (idEnd == std::string::npos || tagEnd == std::string::npos) {
                return text;
            }
            std::string tag = text.substr(circle, tagEnd - circle);
            float cx = attribute(tag, "cx");
            float cy = attribute(tag, "cy");
            float r = attribute(tag, "r");
            std::string reference = "clip-path=\"url(#" + text.substr(idAt + 4, idEnd - idAt - 4) + ")\"";
            size_t use = text.find(reference, close);
            if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(r) || r <= 0.0f ||
                use == std::string::npos) {
                return text;
            }
            found = {true, cx, cy, r};
            std::string marked = text;
            marked.insert(use, "display=\"none\" ");
            return marked;
        }

        NSVGimage* parse(std::string text) {
            return nsvgParse(text.data(), "px", 96.0f);
        }

        bool load() {
            if (tried) {
                return image != nullptr && rasterizer != nullptr;
            }
            tried = true;
            std::string text((const char*) EmbeddedImages::logoSvg, EmbeddedImages::logoSvgSize);
            Clip found;
            std::string marked = hideClipped(text, found);
            image = parse(marked);
            rasterizer = nsvgCreateRasterizer();
            if (image == nullptr || rasterizer == nullptr || image->shapes == nullptr || image->width <= 0.0f) {
                return false;
            }
            if (found.active) {
                NSVGimage* plain = parse(text);
                std::vector<bool> marks;
                NSVGshape* original = plain != nullptr ? plain->shapes : nullptr;
                NSVGshape* shape = image->shapes;
                for (; shape != nullptr && original != nullptr; shape = shape->next, original = original->next) {
                    marks.push_back((original->flags & NSVG_FLAGS_VISIBLE) != 0 &&
                                    (shape->flags & NSVG_FLAGS_VISIBLE) == 0);
                }
                if (shape == nullptr && original == nullptr &&
                    std::find(marks.begin(), marks.end(), true) != marks.end()) {
                    clipped = std::move(marks);
                    clip = found;
                }
                if (plain != nullptr) {
                    nsvgDelete(plain);
                }
            }
            return true;
        }

        void composite(std::vector<unsigned char>& base, const std::vector<unsigned char>& layer, int pixels,
                       float scale) {
            float cx = clip.cx * scale;
            float cy = clip.cy * scale;
            float r = clip.r * scale;
            for (int y = 0; y < pixels; y++) {
                for (int x = 0; x < pixels; x++) {
                    size_t i = ((size_t) y * pixels + x) * 4;
                    if (layer[i + 3] == 0) {
                        continue;
                    }
                    float dx = x + 0.5f - cx;
                    float dy = y + 0.5f - cy;
                    float cover = std::clamp(r - std::sqrt(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
                    float sa = layer[i + 3] / 255.0f * cover;
                    if (sa <= 0.0f) {
                        continue;
                    }
                    float da = base[i + 3] / 255.0f;
                    float oa = sa + da * (1.0f - sa);
                    for (int c = 0; c < 3; c++) {
                        float mixed = (layer[i + c] * sa + base[i + c] * da * (1.0f - sa)) / oa;
                        base[i + c] = (unsigned char) std::lround(std::clamp(mixed, 0.0f, 255.0f));
                    }
                    base[i + 3] = (unsigned char) std::lround(oa * 255.0f);
                }
            }
        }

        uint32_t swapRedBlue(uint32_t color) {
            return (color & 0xFF00FF00u) | (color & 0xFFu) << 16 | (color >> 16 & 0xFFu);
        }

        void recolor(NSVGpaint& paint, uint32_t mid, uint32_t dark, uint32_t light) {
            if (paint.type != NSVG_PAINT_COLOR) {
                return;
            }
            uint32_t rgb = swapRedBlue(paint.color) & 0x00FFFFFFu;
            uint32_t target = rgb == MID ? mid : rgb == DARK ? dark : rgb == LIGHT ? light : rgb;
            paint.color = (paint.color & 0xFF000000u) | (swapRedBlue(target) & 0x00FFFFFFu);
        }

        std::vector<unsigned char> paintLayers(int pixels) {
            float scale = (float) pixels / image->width;
            size_t bytes = (size_t) pixels * pixels * 4;
            std::vector<unsigned char> rgba(bytes, 0);
            nsvgRasterize(rasterizer, image, 0.0f, 0.0f, scale, rgba.data(), pixels, pixels, pixels * 4);
            if (!clip.active) {
                return rgba;
            }
            std::vector<unsigned char> flags;
            size_t index = 0;
            for (NSVGshape* shape = image->shapes; shape != nullptr; shape = shape->next, index++) {
                flags.push_back(shape->flags);
                shape->flags = clipped[index] ? (unsigned char) (shape->flags | NSVG_FLAGS_VISIBLE)
                                              : (unsigned char) (shape->flags & ~NSVG_FLAGS_VISIBLE);
            }
            std::vector<unsigned char> layer(bytes, 0);
            nsvgRasterize(rasterizer, image, 0.0f, 0.0f, scale, layer.data(), pixels, pixels, pixels * 4);
            index = 0;
            for (NSVGshape* shape = image->shapes; shape != nullptr; shape = shape->next, index++) {
                shape->flags = flags[index];
            }
            composite(rgba, layer, pixels, scale);
            return rgba;
        }

        std::vector<unsigned char> rasterize(int pixels, uint32_t accent) {
            uint32_t dark = UiRender::mix(accent, 0xFF000000u, 0.42f);
            uint32_t light = UiRender::mix(accent, 0xFFFFFFFFu, 0.45f);
            std::vector<std::pair<unsigned int, unsigned int>> originals;
            for (NSVGshape* shape = image->shapes; shape != nullptr; shape = shape->next) {
                originals.emplace_back(shape->fill.color, shape->stroke.color);
                recolor(shape->fill, accent, dark, light);
                recolor(shape->stroke, accent, dark, light);
            }
            std::vector<unsigned char> rgba = paintLayers(pixels);
            size_t index = 0;
            for (NSVGshape* shape = image->shapes; shape != nullptr; shape = shape->next, index++) {
                if (shape->fill.type == NSVG_PAINT_COLOR) {
                    shape->fill.color = originals[index].first;
                }
                if (shape->stroke.type == NSVG_PAINT_COLOR) {
                    shape->stroke.color = originals[index].second;
                }
            }
            return rgba;
        }

        uint32_t texture(int pixels, uint32_t accent) {
            for (size_t i = 0; i < cache.size(); i++) {
                if (cache[i].pixels == pixels && cache[i].accent == accent) {
                    Entry hit = cache[i];
                    cache.erase(cache.begin() + (long long) i);
                    cache.push_back(hit);
                    return hit.texture;
                }
            }
            std::vector<unsigned char> rgba = rasterize(pixels, accent);
            uint32_t id = UiImages::upload(rgba.data(), pixels, pixels);
            if (id == 0) {
                return 0;
            }
            if (cache.size() >= CACHE_SIZE) {
                GLuint old = cache.front().texture;
                UiGL::DeleteTextures(1, &old);
                cache.erase(cache.begin());
            }
            cache.push_back({pixels, accent, id});
            return id;
        }
    }

    std::vector<unsigned char> pixels(int size) {
        if (size <= 0 || !load()) {
            return {};
        }
        return rasterize(size, UiTheme::accent() | 0xFF000000u);
    }

    void draw(float x, float y, float size, float alpha) {
        if (size <= 0.0f || alpha <= 0.0f || !load()) {
            return;
        }
        float step = UiRender::pixelScale();
        float k = UiRender::uiScale * step;
        int pixels = std::clamp((int) std::lround(size * k / step) * (int) step, (int) step, 1024);
        uint32_t id = texture(pixels, UiTheme::accent() | 0xFF000000u);
        if (id == 0) {
            return;
        }
        float shown = (float) pixels / k;
        float dx = x + (size - shown) * 0.5f;
        float dy = y + (size - shown) * 0.5f;
        if (UiRender::scaleFactor == 1.0f) {
            dx = UiRender::snapLayout(dx);
            dy = UiRender::snapLayout(dy);
        }
        float saved = UiRender::alphaMul;
        UiRender::alphaMul = saved * alpha;
        UiRender::texture(id, dx, dy, shown, shown);
        UiRender::alphaMul = saved;
    }

    void shutdown() {
        for (const Entry& entry : cache) {
            GLuint id = entry.texture;
            UiGL::DeleteTextures(1, &id);
        }
        cache.clear();
        if (rasterizer != nullptr) {
            nsvgDeleteRasterizer(rasterizer);
            rasterizer = nullptr;
        }
        if (image != nullptr) {
            nsvgDelete(image);
            image = nullptr;
        }
        clipped.clear();
        clip = {};
        tried = false;
    }
}

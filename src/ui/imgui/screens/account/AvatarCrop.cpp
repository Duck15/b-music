#include "ui/imgui/screens/account/AvatarCrop.h"
#include "app/system/AsyncTasks.h"
#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/SliderWidget.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace AvatarCrop {

    namespace {
        constexpr float VIEW_H = 300.0f;
        constexpr float CROP = 240.0f;
        constexpr float ZOOM_MAX = 4.0f;
        constexpr float ZOOM_ROW = 28.0f;
        constexpr float ZOOM_GAP = 14.0f;
        constexpr float ICON_HIT = 24.0f;
        constexpr int DISPLAY_MAX = 1600;

        struct Loaded {
            std::shared_ptr<const Pixels> source;
            std::shared_ptr<const Pixels> display;
            std::string problem;
        };

        std::unique_ptr<AsyncTasks> tasks;
        bool opened = false;
        bool loading = false;
        int serial = 0;
        std::string problem;
        std::shared_ptr<const Pixels> source;
        std::shared_ptr<const Pixels> display;
        uint32_t texture = 0;
        float scale = 1.0f;
        float minScale = 1.0f;
        float centerX = 0.0f;
        float centerY = 0.0f;
        bool dragging = false;
        float grabX = 0.0f;
        float grabY = 0.0f;
        float grabCenterX = 0.0f;
        float grabCenterY = 0.0f;

        Loaded load(const std::filesystem::path& path) {
            Loaded out;
            std::ifstream in(path, std::ios::binary);
            std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (bytes.empty()) {
                out.problem = "无法读取图片";
                return out;
            }
            out.source = Pixels::decode(bytes.data(), bytes.size());
            if (!out.source || out.source->width <= 0 || out.source->height <= 0) {
                out.source.reset();
                out.problem = "不支持这种图片";
                return out;
            }
            int longest = std::max(out.source->width, out.source->height);
            if (longest <= DISPLAY_MAX) {
                out.display = out.source;
                return out;
            }
            float k = (float) DISPLAY_MAX / (float) longest;
            int w = std::max(1, (int) std::lround(out.source->width * k));
            int h = std::max(1, (int) std::lround(out.source->height * k));
            out.display = std::make_shared<const Pixels>(
                    Pixels::resized(*out.source, 0, 0, out.source->width, out.source->height, w, h));
            return out;
        }

        void releaseTexture() {
            if (texture != 0) {
                GLuint id = texture;
                UiGL::DeleteTextures(1, &id);
            }
            texture = 0;
        }

        void clampView() {
            if (!display) {
                return;
            }
            float w = (float) display->width;
            float h = (float) display->height;
            scale = std::clamp(scale, minScale, minScale * ZOOM_MAX);
            float half = CROP * 0.5f / scale;
            centerX = half * 2.0f >= w ? w * 0.5f : std::clamp(centerX, half, w - half);
            centerY = half * 2.0f >= h ? h * 0.5f : std::clamp(centerY, half, h - half);
        }

        void apply(const Loaded& loaded) {
            loading = false;
            if (!loaded.problem.empty() || !loaded.display) {
                problem = loaded.problem.empty() ? std::string("无法读取图片") : loaded.problem;
                return;
            }
            source = loaded.source;
            display = loaded.display;
            releaseTexture();
            texture = UiImages::upload(display->rgba.data(), display->width, display->height);
            if (texture == 0) {
                problem = "无法显示图片";
                return;
            }
            minScale = CROP / (float) std::min(display->width, display->height);
            scale = minScale;
            centerX = display->width * 0.5f;
            centerY = display->height * 0.5f;
            clampView();
        }

        void zoomTo(float next, float anchorX, float anchorY, float viewCenterX, float viewCenterY) {
            float pointX = centerX + (anchorX - viewCenterX) / scale;
            float pointY = centerY + (anchorY - viewCenterY) / scale;
            scale = std::clamp(next, minScale, minScale * ZOOM_MAX);
            centerX = pointX - (anchorX - viewCenterX) / scale;
            centerY = pointY - (anchorY - viewCenterY) / scale;
            clampView();
        }

        bool iconButton(int glyph, float cx, float cy, bool blocked) {
            float x = cx - ICON_HIT * 0.5f;
            float y = cy - ICON_HIT * 0.5f;
            bool hovered = !blocked && NewUi::hit(x, y, ICON_HIT, ICON_HIT);
            UiWidgets::icon(Ui::glyph(glyph), cx, cy, hovered ? UiTheme::textPrimary() : UiTheme::textMuted(), 12.0f);
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, ICON_HIT, ICON_HIT)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        void image(float viewX, float viewY, float viewW, float viewCenterX, float viewCenterY) {
            float imageW = display->width * scale;
            float imageH = display->height * scale;
            float left = viewCenterX - centerX * scale;
            float top = viewCenterY - centerY * scale;
            float x0 = std::max(viewX, left);
            float y0 = std::max(viewY, top);
            float x1 = std::min(viewX + viewW, left + imageW);
            float y1 = std::min(viewY + VIEW_H, top + imageH);
            if (x1 > x0 && y1 > y0) {
                UiRender::texture(texture, x0, y0, x1 - x0, y1 - y0, (x0 - left) / imageW, (y0 - top) / imageH,
                                  (x1 - left) / imageW, (y1 - top) / imageH, UiRender::color(96, 96, 96));
            }
            float cropX = viewCenterX - CROP * 0.5f;
            float cropY = viewCenterY - CROP * 0.5f;
            UiRender::textureRound(texture, cropX, cropY, CROP, CROP, CROP * 0.5f, (cropX - left) / imageW,
                                   (cropY - top) / imageH, (cropX + CROP - left) / imageW,
                                   (cropY + CROP - top) / imageH, 0xFFFFFFFFu, 0xF);
            UiRender::outline(cropX, cropY, CROP, CROP, CROP * 0.5f, UiRender::color(255, 255, 255, 170));
        }
    }

    void open(const std::filesystem::path& path) {
        close();
        if (!tasks) {
            tasks = std::make_unique<AsyncTasks>();
        }
        opened = true;
        loading = true;
        problem.clear();
        int id = ++serial;
        tasks->run(
                [path, id](std::stop_token) -> AsyncTasks::Continuation {
                    auto loaded = std::make_shared<Loaded>(load(path));
                    return [loaded, id] {
                        if (id == serial && opened) {
                            apply(*loaded);
                        }
                    };
                },
                [id](const std::string&) -> AsyncTasks::Continuation {
                    return [id] {
                        if (id == serial && opened) {
                            loading = false;
                            problem = "无法读取图片";
                        }
                    };
                });
    }

    bool active() {
        return opened;
    }

    bool ready() {
        return opened && !loading && texture != 0 && source && display;
    }

    float height() {
        return VIEW_H + ZOOM_GAP + ZOOM_ROW;
    }

    void draw(float x, float y, float w, bool blocked) {
        if (tasks) {
            tasks->poll();
        }
        float viewCenterX = x + w * 0.5f;
        float viewCenterY = y + VIEW_H * 0.5f;
        UiRender::roundRect(x, y, w, VIEW_H, 8.0f, UiRender::color(14, 14, 14));
        if (!ready()) {
            dragging = false;
            if (loading) {
                Page::spinner(viewCenterX, viewCenterY, 10.0f, UiTheme::accent());
            } else if (!problem.empty()) {
                Page::centredText(problem, viewCenterX, viewCenterY - 10.0f, 20.0f, UiTheme::textMuted(),
                                  UiWidgets::TEXT_CONTROL);
            }
            return;
        }
        if (!blocked && NewUi::press(x, y, w, VIEW_H)) {
            dragging = true;
            grabX = NewUi::mouseX;
            grabY = NewUi::mouseY;
            grabCenterX = centerX;
            grabCenterY = centerY;
        }
        if (dragging) {
            if (!NewUi::mouseDown || blocked) {
                dragging = false;
            } else {
                centerX = grabCenterX - (NewUi::mouseX - grabX) / scale;
                centerY = grabCenterY - (NewUi::mouseY - grabY) / scale;
                clampView();
            }
        }
        bool inside = !blocked && NewUi::hit(x, y, w, VIEW_H);
        if (inside || dragging) {
            UiCursor::hand();
        }
        if (inside && NewUi::wheel() != 0.0f) {
            zoomTo(scale * std::pow(1.15f, NewUi::wheel()), NewUi::mouseX, NewUi::mouseY, viewCenterX, viewCenterY);
        }

        UiRender::scissor(x, y, w, VIEW_H);
        image(x, y, w, viewCenterX, viewCenterY);
        UiRender::unscissor();

        float rowY = y + VIEW_H + ZOOM_GAP;
        float rowCenter = rowY + ZOOM_ROW * 0.5f;
        float trackW = std::min(240.0f, w - ICON_HIT * 2.0f - 24.0f);
        float trackX = viewCenterX - trackW * 0.5f;
        float step = minScale * 0.25f;
        if (iconButton(Icon::MINUS, trackX - 12.0f - ICON_HIT * 0.5f, rowCenter, blocked)) {
            zoomTo(scale - step, viewCenterX, viewCenterY, viewCenterX, viewCenterY);
        }
        if (iconButton(Icon::PLUS, trackX + trackW + 12.0f + ICON_HIT * 0.5f, rowCenter, blocked)) {
            zoomTo(scale + step, viewCenterX, viewCenterY, viewCenterX, viewCenterY);
        }
        auto zoom = std::make_shared<NumberBinding>(
                "avatarCrop#zoom", [] { return (double) (scale / minScale); },
                [viewCenterX, viewCenterY](double value) {
                    zoomTo(minScale * (float) value, viewCenterX, viewCenterY, viewCenterX, viewCenterY);
                },
                1.0, (double) ZOOM_MAX, 0.0, std::string());
        SliderWidget slider("avatarCrop#zoom", zoom);
        slider.compactTrack(trackX, rowCenter - 2.0f, trackW).block(blocked);
        slider.paint();
    }

    Selection selection() {
        Selection out;
        if (!ready()) {
            return out;
        }
        float factor = (float) source->width / (float) display->width;
        float side = CROP / scale * factor;
        int length = std::max(1, std::min({(int) std::lround(side), source->width, source->height}));
        int left = (int) std::lround((centerX - CROP * 0.5f / scale) * factor);
        int top = (int) std::lround((centerY - CROP * 0.5f / scale) * factor);
        out.image = source;
        out.side = length;
        out.x = std::clamp(left, 0, source->width - length);
        out.y = std::clamp(top, 0, source->height - length);
        return out;
    }

    void close() {
        ++serial;
        opened = false;
        loading = false;
        dragging = false;
        problem.clear();
        releaseTexture();
        source.reset();
        display.reset();
    }
}

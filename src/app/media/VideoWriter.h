#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

class VideoWriter {
public:
    struct Format {
        int width = 1920;
        int height = 1080;
        int fps = 60;
        int videoBitrate = 12000000;
        int audioRate = 48000;
    };

    static bool supported();

    VideoWriter();
    ~VideoWriter();
    VideoWriter(const VideoWriter&) = delete;
    VideoWriter& operator=(const VideoWriter&) = delete;

    bool open(const std::filesystem::path& path, const Format& format);
    bool video(const std::uint8_t* rgba, std::int64_t index);
    bool audio(const std::int16_t* stereo, int frames);
    bool finish();
    void abort();

private:
    struct State;
    std::unique_ptr<State> state;
};

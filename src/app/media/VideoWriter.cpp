#include "app/media/VideoWriter.h"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <windows.h>

#include <codecapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

#ifdef _WIN32

namespace {
    constexpr LONGLONG TICKS = 10000000;
    constexpr UINT32 AUDIO_BYTES = 24000;

    template <class T>
    void drop(T*& pointer) {
        if (pointer != nullptr) {
            pointer->Release();
            pointer = nullptr;
        }
    }

    void convert(const std::uint8_t* rgba, int width, int height, BYTE* out) {
        BYTE* chroma = out + (size_t) width * (size_t) height;
        for (int y = 0; y < height; y += 2) {
            const std::uint8_t* upper = rgba + (size_t) (height - 1 - y) * (size_t) width * 4;
            const std::uint8_t* lower = rgba + (size_t) (height - 2 - y) * (size_t) width * 4;
            BYTE* lumaUpper = out + (size_t) y * (size_t) width;
            BYTE* lumaLower = lumaUpper + width;
            BYTE* pair = chroma + (size_t) (y / 2) * (size_t) width;
            for (int x = 0; x < width; x += 2) {
                int red = 0;
                int green = 0;
                int blue = 0;
                for (int k = 0; k < 2; k++) {
                    const std::uint8_t* a = upper + (size_t) (x + k) * 4;
                    const std::uint8_t* b = lower + (size_t) (x + k) * 4;
                    lumaUpper[x + k] = (BYTE) (((47 * a[0] + 157 * a[1] + 16 * a[2] + 128) >> 8) + 16);
                    lumaLower[x + k] = (BYTE) (((47 * b[0] + 157 * b[1] + 16 * b[2] + 128) >> 8) + 16);
                    red += a[0] + b[0];
                    green += a[1] + b[1];
                    blue += a[2] + b[2];
                }
                pair[x] = (BYTE) std::clamp(((-26 * red - 86 * green + 112 * blue + 512) >> 10) + 128, 16, 240);
                pair[x + 1] = (BYTE) std::clamp(((112 * red - 102 * green - 10 * blue + 512) >> 10) + 128, 16, 240);
            }
        }
    }
}

struct VideoWriter::State {
    IMFSinkWriter* writer = nullptr;
    DWORD videoStream = 0;
    DWORD audioStream = 0;
    Format format;
    std::int64_t audioFrames = 0;
    bool com = false;
    bool started = false;

    bool begin(const std::filesystem::path& path, bool hardware) {
        IMFAttributes* attributes = nullptr;
        IMFMediaType* videoOut = nullptr;
        IMFMediaType* videoIn = nullptr;
        IMFMediaType* audioOut = nullptr;
        IMFMediaType* audioIn = nullptr;
        UINT32 width = (UINT32) format.width;
        UINT32 height = (UINT32) format.height;
        UINT32 rate = (UINT32) format.audioRate;
        HRESULT result = MFCreateAttributes(&attributes, 1);
        if (SUCCEEDED(result)) {
            attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware ? TRUE : FALSE);
            result = MFCreateSinkWriterFromURL(path.c_str(), nullptr, attributes, &writer);
        }
        if (SUCCEEDED(result)) {
            result = MFCreateMediaType(&videoOut);
        }
        if (SUCCEEDED(result)) {
            videoOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            videoOut->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
            videoOut->SetUINT32(MF_MT_AVG_BITRATE, (UINT32) format.videoBitrate);
            videoOut->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            videoOut->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
            MFSetAttributeSize(videoOut, MF_MT_FRAME_SIZE, width, height);
            MFSetAttributeRatio(videoOut, MF_MT_FRAME_RATE, (UINT32) format.fps, 1);
            MFSetAttributeRatio(videoOut, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            result = writer->AddStream(videoOut, &videoStream);
        }
        if (SUCCEEDED(result)) {
            result = MFCreateMediaType(&videoIn);
        }
        if (SUCCEEDED(result)) {
            videoIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            videoIn->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
            videoIn->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            videoIn->SetUINT32(MF_MT_DEFAULT_STRIDE, width);
            videoIn->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
            videoIn->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
            videoIn->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
            videoIn->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
            MFSetAttributeSize(videoIn, MF_MT_FRAME_SIZE, width, height);
            MFSetAttributeRatio(videoIn, MF_MT_FRAME_RATE, (UINT32) format.fps, 1);
            MFSetAttributeRatio(videoIn, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            result = writer->SetInputMediaType(videoStream, videoIn, nullptr);
        }
        if (SUCCEEDED(result)) {
            result = MFCreateMediaType(&audioOut);
        }
        if (SUCCEEDED(result)) {
            audioOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            audioOut->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
            audioOut->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            audioOut->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
            audioOut->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            audioOut->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, AUDIO_BYTES);
            result = writer->AddStream(audioOut, &audioStream);
        }
        if (SUCCEEDED(result)) {
            result = MFCreateMediaType(&audioIn);
        }
        if (SUCCEEDED(result)) {
            audioIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            audioIn->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            audioIn->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            audioIn->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
            audioIn->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            audioIn->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
            audioIn->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * 4);
            audioIn->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
            result = writer->SetInputMediaType(audioStream, audioIn, nullptr);
        }
        if (SUCCEEDED(result)) {
            result = writer->BeginWriting();
        }
        drop(attributes);
        drop(videoOut);
        drop(videoIn);
        drop(audioOut);
        drop(audioIn);
        if (FAILED(result)) {
            drop(writer);
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            return false;
        }
        return true;
    }

    bool write(DWORD stream, IMFMediaBuffer* buffer, LONGLONG time, LONGLONG duration) {
        IMFSample* sample = nullptr;
        HRESULT result = MFCreateSample(&sample);
        if (SUCCEEDED(result)) {
            result = sample->AddBuffer(buffer);
        }
        if (SUCCEEDED(result)) {
            sample->SetSampleTime(time);
            sample->SetSampleDuration(duration);
            result = writer->WriteSample(stream, sample);
        }
        drop(sample);
        return SUCCEEDED(result);
    }

    void close() {
        drop(writer);
        if (started) {
            MFShutdown();
            started = false;
        }
        if (com) {
            CoUninitialize();
            com = false;
        }
    }
};

bool VideoWriter::supported() {
    return true;
}

VideoWriter::VideoWriter() : state(std::make_unique<State>()) {
}

VideoWriter::~VideoWriter() {
    state->close();
}

bool VideoWriter::open(const std::filesystem::path& path, const Format& format) {
    if (format.width <= 0 || format.height <= 0 || format.width % 2 != 0 || format.height % 2 != 0 ||
        format.fps <= 0 || format.audioRate <= 0) {
        return false;
    }
    state->close();
    state->format = format;
    state->audioFrames = 0;
    state->com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        state->close();
        return false;
    }
    state->started = true;
    if (state->begin(path, true) || state->begin(path, false)) {
        return true;
    }
    state->close();
    return false;
}

bool VideoWriter::video(const std::uint8_t* rgba, std::int64_t index) {
    if (state->writer == nullptr || rgba == nullptr) {
        return false;
    }
    const Format& format = state->format;
    DWORD bytes = (DWORD) ((size_t) format.width * (size_t) format.height * 3 / 2);
    IMFMediaBuffer* buffer = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer))) {
        return false;
    }
    BYTE* data = nullptr;
    bool written = false;
    if (SUCCEEDED(buffer->Lock(&data, nullptr, nullptr))) {
        convert(rgba, format.width, format.height, data);
        buffer->Unlock();
        buffer->SetCurrentLength(bytes);
        LONGLONG time = index * TICKS / format.fps;
        LONGLONG next = (index + 1) * TICKS / format.fps;
        written = state->write(state->videoStream, buffer, time, next - time);
    }
    drop(buffer);
    return written;
}

bool VideoWriter::audio(const std::int16_t* stereo, int frames) {
    if (state->writer == nullptr || stereo == nullptr || frames <= 0) {
        return false;
    }
    DWORD bytes = (DWORD) frames * 4;
    IMFMediaBuffer* buffer = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer))) {
        return false;
    }
    BYTE* data = nullptr;
    bool written = false;
    if (SUCCEEDED(buffer->Lock(&data, nullptr, nullptr))) {
        std::memcpy(data, stereo, bytes);
        buffer->Unlock();
        buffer->SetCurrentLength(bytes);
        LONGLONG time = state->audioFrames * TICKS / state->format.audioRate;
        LONGLONG next = (state->audioFrames + frames) * TICKS / state->format.audioRate;
        written = state->write(state->audioStream, buffer, time, next - time);
        state->audioFrames += frames;
    }
    drop(buffer);
    return written;
}

bool VideoWriter::finish() {
    if (state->writer == nullptr) {
        return false;
    }
    bool done = SUCCEEDED(state->writer->Finalize());
    state->close();
    return done;
}

void VideoWriter::abort() {
    state->close();
}

#else

struct VideoWriter::State {};

bool VideoWriter::supported() {
    return false;
}

VideoWriter::VideoWriter() = default;

VideoWriter::~VideoWriter() = default;

bool VideoWriter::open(const std::filesystem::path&, const Format&) {
    return false;
}

bool VideoWriter::video(const std::uint8_t*, std::int64_t) {
    return false;
}

bool VideoWriter::audio(const std::int16_t*, int) {
    return false;
}

bool VideoWriter::finish() {
    return false;
}

void VideoWriter::abort() {
}

#endif

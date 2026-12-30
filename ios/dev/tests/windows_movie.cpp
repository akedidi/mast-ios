// SPDX-License-Identifier: AGPL-3.0-only
// Encode and read back a synthetic H.264 clip through Media Foundation.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static constexpr UINT width = 64, height = 48, frames = 15;
static constexpr UINT luma = width * height, bytes = luma * 3 / 2;
static constexpr LONGLONG step = 10000000 / 30;
static const wchar_t *path = L"C:\\mast-video-test.mp4";

#define OK(call) do { HRESULT hr = (call); if (FAILED(hr)) { std::printf("%s failed: %08lx\n", #call, (long)hr); std::exit(1); } } while (0)

static IMFMediaType *video(REFGUID format) {
    IMFMediaType *type;
    OK(MFCreateMediaType(&type));
    OK(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    OK(type->SetGUID(MF_MT_SUBTYPE, format));
    OK(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    OK(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height));
    OK(MFSetAttributeRatio(type, MF_MT_FRAME_RATE, 30, 1));
    return type;
}

int main(int argc, char **argv) {
    bool abandon = argc > 1 && !std::strcmp(argv[1], "abandon");
    bool hevc = argc > 1 && !std::strcmp(argv[1], "hevc");
    OK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    OK(MFStartup(MF_VERSION));
    DeleteFileW(path);
    IMFSinkWriter *writer;
    OK(MFCreateSinkWriterFromURL(path, nullptr, nullptr, &writer));
    auto *format = video(hevc ? MFVideoFormat_HEVC : MFVideoFormat_H264);
    OK(format->SetUINT32(MF_MT_AVG_BITRATE, 150000));
    DWORD track;
    OK(writer->AddStream(format, &track));
    format->Release();
    format = video(MFVideoFormat_NV12);
    OK(writer->SetInputMediaType(track, format, nullptr));
    format->Release();
    OK(writer->BeginWriting());
    for (UINT index = 0; index < frames; ++index) {
        IMFMediaBuffer *buffer;
        IMFSample *sample;
        BYTE *data;
        OK(MFCreateMemoryBuffer(bytes, &buffer));
        OK(MFCreateSample(&sample));
        OK(buffer->Lock(&data, nullptr, nullptr));
        std::memset(data, index < 7 ? 60 : 170, luma);
        std::memset(data + luma, 128, bytes - luma);
        OK(buffer->Unlock());
        OK(buffer->SetCurrentLength(bytes));
        OK(sample->AddBuffer(buffer));
        OK(sample->SetSampleTime(index * step));
        OK(sample->SetSampleDuration(step));
        OK(writer->WriteSample(track, sample));
        sample->Release();
        buffer->Release();
    }
    if (abandon) {
        std::puts("MEDIA: guest exited with a writer still open");
        return 0;
    }
    OK(writer->Finalize());
    writer->Release();

    IMFSourceReader *reader;
    OK(MFCreateSourceReaderFromURL(path, nullptr, &reader));
    format = video(MFVideoFormat_NV12);
    OK(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, format));
    format->Release();
    UINT count = 0;
    for (UINT attempt = 0; attempt < 30; ++attempt) {
        IMFSample *sample = nullptr;
        DWORD flags = 0;
        OK(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, nullptr, &sample));
        if (sample) {
            IMFMediaBuffer *buffer;
            BYTE *data;
            DWORD length;
            OK(sample->ConvertToContiguousBuffer(&buffer));
            OK(buffer->Lock(&data, nullptr, &length));
            if (length < luma || std::abs(int(data[0]) - (count < 7 ? 60 : 170)) > 10) return 2;
            OK(buffer->Unlock());
            buffer->Release();
            sample->Release();
            ++count;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    reader->Release();
    OK(MFShutdown());
    CoUninitialize();
    std::printf("MEDIA: decoded %u encoded %s frames\n", count, hevc ? "HEVC" : "H.264");
    return count == frames ? 0 : 3;
}

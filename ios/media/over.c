// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What bridges/media has open in FFmpeg. All of that library's copies share the one FFmpeg, which isn't made anew for the
// next program, and a decoder has threads of its own there. So what a program leaves open is closed when it has ended
// (ios/ends.c). bridges/media/core.cpp looks FFmpeg's functions up with this file's mast_media_symbol in place of dlsym,
// see ios/build.sh; those that make or free something are these, and know what there is.
#include <dlfcn.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// In the order in which they are closed: a stream is read through its Io, and a decoder's threads hold frames.
typedef enum { FILTER, PARSER, DECODER, STREAM, IO, FRAME, PACKET, SCALER, SOUND, KINDS } Kind;
typedef struct Open { struct Open *next; Kind kind; void *what; } Open;
#define ROWS 256
static Open *rows[ROWS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void *made(Kind kind, void *what) {
    Open *o = what ? malloc(sizeof *o) : 0;
    if (!o) return what;
    Open **row = &rows[(uintptr_t)what >> 4 & (ROWS - 1)];
    pthread_mutex_lock(&lock);
    *o = (Open){*row, kind, what};
    *row = o;
    pthread_mutex_unlock(&lock);
    return what;
}
// Whether it was there.
static int freed(Kind kind, void *what) {
    Open *o = 0;
    if (!what) return 0;
    pthread_mutex_lock(&lock);
    for (Open **at = &rows[(uintptr_t)what >> 4 & (ROWS - 1)]; *at; at = &(*at)->next)
        if ((*at)->what == what && (*at)->kind == kind) { o = *at; *at = o->next; break; }
    pthread_mutex_unlock(&lock);
    free(o);
    return o != 0;
}

// Streams are read by functions of bridges/media, which may ask the program, and a thread that is in there as the program ends
// goes no further. FFmpeg then never comes back from it, so such a stream is in nobody's hands and stays as it is: these
// take it off the list for as long.
#define READS(c, call) ({ freed(STREAM, c); __typeof__(call) r = call; made(STREAM, c); r; })

// Each `the_` is FFmpeg's own, and the one without it is what core.cpp gets.
#define THESE(X) X(av_bsf_alloc) X(av_bsf_free) X(av_parser_init) X(av_parser_close) X(avcodec_alloc_context3) X(avcodec_free_context) \
    X(avformat_alloc_context) X(avformat_open_input) X(avformat_close_input) \
    X(avformat_find_stream_info) X(avformat_seek_file) X(av_read_frame) X(avio_alloc_context) X(avio_context_free) X(av_frame_alloc) \
    X(av_frame_free) X(av_packet_alloc) X(av_packet_free) X(sws_getCachedContext) X(sws_freeContext) X(swr_alloc_set_opts2) X(swr_free)
#define X(name) static __typeof__(&name) the_##name;
THESE(X)
#undef X
static __typeof__(&av_free) the_av_free;

static int my_av_bsf_alloc(const AVBitStreamFilter *f, AVBSFContext **to) { int e = the_av_bsf_alloc(f, to); if (e >= 0) made(FILTER, *to); return e; }
static void my_av_bsf_free(AVBSFContext **c) { if (c) freed(FILTER, *c); the_av_bsf_free(c); }
static AVCodecParserContext *my_av_parser_init(__typeof__(((AVCodecContext *)0)->codec_id) id) { return made(PARSER, the_av_parser_init(id)); }
static void my_av_parser_close(AVCodecParserContext *c) { freed(PARSER, c); the_av_parser_close(c); }
static AVCodecContext *my_avcodec_alloc_context3(const AVCodec *codec) { return made(DECODER, the_avcodec_alloc_context3(codec)); }
static void my_avcodec_free_context(AVCodecContext **c) { if (c) freed(DECODER, *c); the_avcodec_free_context(c); }
static AVFormatContext *my_avformat_alloc_context(void) { return made(STREAM, the_avformat_alloc_context()); }
// It makes the stream if there is none, and frees the one it was given if it can't be opened.
static int my_avformat_open_input(AVFormatContext **c, const char *url, const AVInputFormat *format, AVDictionary **options) {
    freed(STREAM, *c);
    int e = the_avformat_open_input(c, url, format, options);
    made(STREAM, *c);
    return e;
}
static void my_avformat_close_input(AVFormatContext **c) { if (c) freed(STREAM, *c); the_avformat_close_input(c); }
static int my_avformat_find_stream_info(AVFormatContext *c, AVDictionary **options) { return READS(c, the_avformat_find_stream_info(c, options)); }
static int my_avformat_seek_file(AVFormatContext *c, int stream, int64_t least, int64_t at, int64_t most, int flags) { return READS(c, the_avformat_seek_file(c, stream, least, at, most, flags)); }
static int my_av_read_frame(AVFormatContext *c, AVPacket *p) { return READS(c, the_av_read_frame(c, p)); }
static AVIOContext *my_avio_alloc_context(unsigned char *buffer, int size, int writes, void *with, int (*read)(void *, uint8_t *, int),
    int (*write)(void *, const uint8_t *, int), int64_t (*seek)(void *, int64_t, int)) {
    return made(IO, the_avio_alloc_context(buffer, size, writes, with, read, write, seek));
}
static void my_avio_context_free(AVIOContext **c) { if (c) freed(IO, *c); the_avio_context_free(c); }
static AVFrame *my_av_frame_alloc(void) { return made(FRAME, the_av_frame_alloc()); }
static void my_av_frame_free(AVFrame **f) { if (f) freed(FRAME, *f); the_av_frame_free(f); }
static AVPacket *my_av_packet_alloc(void) { return made(PACKET, the_av_packet_alloc()); }
static void my_av_packet_free(AVPacket **p) { if (p) freed(PACKET, *p); the_av_packet_free(p); }
// Each thread of the program keeps one, and lets go of it as it ends. That can be after mast_engine_over has closed it.
static SwsContext *my_sws_getCachedContext(SwsContext *c, int w, int h, enum AVPixelFormat from, int to_w, int to_h, enum AVPixelFormat to, int flags,
    SwsFilter *a, SwsFilter *b, const double *more) {
    if (!freed(SCALER, c)) c = 0;
    return made(SCALER, the_sws_getCachedContext(c, w, h, from, to_w, to_h, to, flags, a, b, more));
}
static void my_sws_freeContext(SwsContext *c) { if (freed(SCALER, c)) the_sws_freeContext(c); }
static int my_swr_alloc_set_opts2(SwrContext **c, const AVChannelLayout *to, enum AVSampleFormat to_kind, int to_rate, const AVChannelLayout *from,
    enum AVSampleFormat from_kind, int from_rate, int offset, void *log) {
    freed(SOUND, *c);
    int e = the_swr_alloc_set_opts2(c, to, to_kind, to_rate, from, from_kind, from_rate, offset, log);
    made(SOUND, *c);
    return e;
}
static void my_swr_free(SwrContext **c) { if (c) freed(SOUND, *c); the_swr_free(c); }

void *mast_media_symbol(void *library, const char *name) {
    void *at = dlsym(library, name);
    if (!the_av_free) the_av_free = (__typeof__(the_av_free))dlsym(library, "av_free");
#define X(mine) if (at && !strcmp(name, #mine)) { the_##mine = (__typeof__(the_##mine))at; __typeof__(the_##mine) f = my_##mine; return (void *)f; }
    THESE(X)
#undef X
    return at;
}

static void close_one(Kind kind, void *what) {
    switch (kind) {
    case FILTER: the_av_bsf_free((AVBSFContext **)&what); break;
    case PARSER: the_av_parser_close(what); break;
    case DECODER: the_avcodec_free_context((AVCodecContext **)&what); break;
    // What it is read with was the program's: closing doesn't read, and leaves an Io that wasn't its own.
    case STREAM: ((AVFormatContext *)what)->flags |= AVFMT_FLAG_CUSTOM_IO; the_avformat_close_input((AVFormatContext **)&what); break;
    case IO: the_av_free(((AVIOContext *)what)->buffer); the_avio_context_free((AVIOContext **)&what); break;
    case FRAME: the_av_frame_free((AVFrame **)&what); break;
    case PACKET: the_av_packet_free((AVPacket **)&what); break;
    case SCALER: the_sws_freeContext(what); break;
    case SOUND: the_swr_free((SwrContext **)&what); break;
    case KINDS: break;
    }
}
// None of the engine's threads is left, so nobody uses any of it.
#ifdef MAST_APPLE_SDK
extern int mast_movie_engine_over(void);
#endif
int mast_engine_over(void) {
    for (Kind kind = 0; kind < KINDS; kind++)
        for (int i = 0; i < ROWS; i++)
            for (Open **at = &rows[i]; *at;) {
                Open *o = *at;
                if (o->kind != kind) { at = &o->next; continue; }
                *at = o->next;
                close_one(kind, o->what);
                free(o);
            }
#ifdef MAST_APPLE_SDK
    return mast_movie_engine_over();
#else
    return 1;
#endif
}

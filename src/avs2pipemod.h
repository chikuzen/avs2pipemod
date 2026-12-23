
/*
 * Copyright (C) 2012-2016 Oka Motofumi <chikuzen.mo at gmail dot com>
 *
 * This file is part of avs2pipemod.
 *
 * avs2pipemod is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * avs2pipemod is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with avs2pipemod.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef AVS2PIPEMOD_H
#define AVS2PIPEMOD_H

#if defined (_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#include <windows.h>
#include <avisynth.h>
#else
#include <avisynth/avisynth.h>
#endif

#define A2PM_VERSION "1.3.1"

enum action_t {
    A2PM_ACT_NOTHING = 0,
    A2PM_ACT_INFO,
    A2PM_ACT_BENCHMARK,
    A2PM_ACT_AUDIO,
    A2PM_ACT_VIDEO,
    A2PM_ACT_DUMP_PIXEL_VALUES_AS_TXT,
    A2PM_ACT_DUMP_FRAME_PROPERTIES_AS_JSON,
    A2PM_ACT_FILTERS,
#if 0
    A2PM_ACT_X264BD,
    A2PM_ACT_X264RAW,
#endif
};

enum format_type_t{
    FMT_NOTHING = 0,
    FMT_RAWVIDEO,
    FMT_RAWVIDEO_VFLIP,
    FMT_YUV4MPEG2,
    FMT_RAWAUDIO,
    FMT_WAVEFORMATEX,
    FMT_WAVEFORMATEXTENSIBLE,
#if 0
    FMT_HDBD,
    FMT_SDBD,
    FMT_WITHOUT_TCFILE,
    FMT_WITH_TCFILE,
#endif
};


struct Params {
    action_t action;
    format_type_t format_type;
    int sarnum;
    int sarden;
    int trimstart;
    int trimend;
    char frame_type;
    bool force10Bit = false;
    char* bit;
    int yuv_depth;
    const char* dll_path;
    uint32_t channel_mask;
    int colorrange;
    int colorprim;
    int transfer;
    int colormatrix;
    int chromaloc;
    Params() : action(A2PM_ACT_NOTHING), format_type(FMT_NOTHING), sarnum(0),
        sarden(0), trimstart(0), trimend(0), frame_type(0), bit(nullptr),
        yuv_depth(0), dll_path(nullptr), channel_mask(0),
        colorrange(-1), colorprim(2), transfer(2), colormatrix(2),
        chromaloc(-1) { }
};


typedef IScriptEnvironment ise_t;

class Avs2PipeMod {
    HMODULE dll;
    Params& params;
    ise_t* env;
    const int interfaceVersion;
    PClip clip;
    VideoInfo vi;
    float version;
    const char* versionString;
    const char* input;
    int sampleBits;
    int numPlanes;

    void invokeFilter(const char* filter, AVSValue args, const char** names=nullptr);
    void trim();
    void prepareY4MOut();
    template <bool y4mout> int writeFrames();
    template <typename T> int writePixValuesAsText();
public:
    Avs2PipeMod(HMODULE dll, ise_t* env, PClip clip, const char* input,
        Params& p, int apiVersion);
    ~Avs2PipeMod();
    void info(bool act_info);
    void benchmark();
    void outAudio();
    void outVideo();
    void dumpPixValues();
    void dumpPluginFiltersList();
    void dumpFrameProps();
/*
    void x264bd(Params& params);
    void x264raw(Params& params);
*/
    static Avs2PipeMod* create(const char* input, Params& p);
};

#endif /* AVS2PIPEMOD_H */

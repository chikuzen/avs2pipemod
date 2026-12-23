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


#include <sys/timeb.h>
#include <ctime>
#include <io.h>
#include <fcntl.h>
#include <cstdio>
#include <cinttypes>
#include <format>
#include <sstream>
#include <vector>
#include <algorithm>
#include "avs2pipemod.h"
#include "utils.h"
#include "wave.h"


const AVS_Linkage* AVS_linkage = nullptr;

static inline int64_t get_current_time(void)
{
    timeb tb;
    ftime(&tb);
    return (static_cast<int64_t>(tb.time) * 1000 + static_cast<int64_t>(tb.millitm)) * 1000;
}


Avs2PipeMod::Avs2PipeMod(HMODULE d, ise_t* e, PClip c, const char* in,
    Params& p, int apiVersion) :
    dll(d), params(p), env(e), interfaceVersion(apiVersion), clip(c),
    versionString("unknown"), input(in)
{
    vi = clip->GetVideoInfo();

    auto v = env->Invoke("VersionNumber", AVSValue(nullptr, 0));
    validate(!v.IsFloat(), "VersionNumber did not return a float value.\n");
    version = static_cast<float>(v.AsFloat());

    v = env->Invoke("VersionString", AVSValue(nullptr, 0));
    validate(!v.IsString(), "VersionString did not return string.\n");
    versionString = v.AsString();

    sampleBits = get_sample_bits(vi.pixel_type);
    numPlanes = get_num_planes(vi.pixel_type);
    params.channel_mask = 0;
    if (version > 3.72 && vi.IsChannelMaskKnown()) {
        params.channel_mask = vi.GetChannelMask();
    }
}


Avs2PipeMod::~Avs2PipeMod()
{    
    //clip.~PClip();//manual destructor call: 
    clip = nullptr;  // Force destruction of clip while the environment and DLL are still valid
    AVS_linkage = nullptr;
    env->DeleteScriptEnvironment();
    FreeLibrary(dll);
}


void Avs2PipeMod::
invokeFilter(const char* filter, AVSValue args, const char** names)
{
    a2pm_log(LOG_INFO, "invoking %s ...\n", filter);
    try {
        clip = env->Invoke(filter, args, names).AsClip();
        vi = clip->GetVideoInfo();
    } catch (AvisynthError& e) {
        throw std::runtime_error(e.msg);
    }
}


void Avs2PipeMod::trim()
{
    if (params.trimstart == 0 && params.trimend == 0) {
        return;
    }

    AVSValue array[] = { clip, params.trimstart, params.trimend };
    invokeFilter("Trim", AVSValue(array, 3));
}


void Avs2PipeMod::info(bool act_info)
{
    printf("\navisynth_version %.3f / %s\n", version, versionString);
    printf("script_name      %s\n\n", input);

    if (vi.HasVideo()) {
        printf("v:width            %d\n", vi.width);
        printf("v:height           %d\n", vi.height);
        printf("v:image_type       %s\n",
               vi.IsFieldBased() ? "fieldbased" : "framebased");
        printf("v:field_order      %s\n",
               vi.IsBFF() ? "assumed bottom field first" :
               vi.IsTFF() ? "assumed top field first" : "not specified");
        printf("v:pixel_type       %s\n", get_string_info(vi.pixel_type));
        printf("v:bit_depth        %d\n", sampleBits);
        printf("v:number of planes %d\n", numPlanes);
        printf("v:fps              %u/%u\n", vi.fps_numerator, vi.fps_denominator);
        printf("v:frames           %d\n", vi.num_frames);
        printf("v:duration[sec]    %.3f\n\n",
               1.0 * vi.num_frames * vi.fps_denominator / vi.fps_numerator);
    }

    if (vi.HasAudio() && act_info) {
        printf("a:sample_rate    %d\n", vi.audio_samples_per_second);
        printf("a:format         %s\n",
               vi.sample_type == SAMPLE_FLOAT ? "float" : "integer");
        printf("a:bit_depth      %d\n", vi.BytesPerChannelSample() * 8);
        printf("a:channels       %d\n", vi.AudioChannels());
        printf("a:samples        %" PRIi64 "\n", vi.num_audio_samples);
        printf("a:channel_mask    %u\n\n", params.channel_mask);
        printf("a:duration[sec]  %.3f\n\n",
               1.0 * vi.num_audio_samples / vi.audio_samples_per_second);
        
    }
}


void Avs2PipeMod::benchmark()
{
    constexpr int FRAMES_PER_OUT = 50;
    validate(!vi.HasVideo(), "clip has no video.\n");
    trim();
    info(false);

    int surplus = vi.num_frames % FRAMES_PER_OUT;
    int passed = 0;

    a2pm_log(LOG_INFO, "benchmarking %d frames video.\n", vi.num_frames);

    int64_t start = get_current_time();
    int64_t elapsed;

    while (passed < surplus) {
        clip->GetFrame(passed++, env);
    }

    while (passed < vi.num_frames) {
        elapsed = get_current_time() - start;
        double de = elapsed * 0.000001;
        fprintf(stderr, "\r"
                "avs2pipemod[info]: [elapsed %.3f sec] %d/%d frames "
                "[%3d%%][%.3ffps]",
                de, passed, vi.num_frames, passed * 100 / vi.num_frames,
                passed / de);
        for (int n = 0; n < FRAMES_PER_OUT; ++n) {
            clip->GetFrame(passed++, env);
        }
    }

    elapsed = get_current_time() - start;

    fprintf(stderr, "\n");
    printf("benchmark result: total elapsed time is %.3f sec [%.3ffps]\n",
            elapsed / 1000000.0, passed * 1000000.0 / elapsed);
    fflush(stdout);

    validate(passed != vi.num_frames,
        std::format("only passed {} of {} frames.\n", passed, vi.num_frames));
}


static void write_audio_file_header(Params& pr, const VideoInfo& vi,
    float version)
{
    WaveFormatType format = vi.sample_type == SAMPLE_FLOAT ?
        WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
    wave_args_t args = {
        format,
        vi.nchannels,
        vi.audio_samples_per_second,
        vi.BytesPerChannelSample(),
        vi.num_audio_samples,
        pr.channel_mask,
    };

    if (pr.format_type == FMT_WAVEFORMATEXTENSIBLE) {
        auto header = WaveRiffExtHeader(args);
        fwrite(&header, sizeof(header), 1, stdout);
        return;
    }
    if (pr.format_type == FMT_WAVEFORMATEX) {
        auto header = WaveRiffHeader(args);
        fwrite(&header, sizeof(header), 1, stdout);
    }
}


void Avs2PipeMod::outAudio()
{
    validate(!vi.HasAudio(), "clip has no audio.\n");
    trim();

    validate(_setmode(_fileno(stdout), _O_BINARY) == -1,
             "cannot switch stdout to binary mode.\n");

    if (params.bit) {
        auto filter = std::string("ConvertAudioTo") + params.bit;
        invokeFilter(filter.c_str(), clip);
    }

    size_t step = 0;
    size_t count = vi.audio_samples_per_second;
    size_t size = vi.BytesPerChannelSample() * vi.nchannels;
    uint64_t target = vi.num_audio_samples;
    auto buff = Buffer(size * count);
    void* data = buff.data();
    if (version > 3.72 && vi.IsChannelMaskKnown()) {
        params.channel_mask = vi.GetChannelMask();
    }

    a2pm_log(LOG_INFO, "writing %.3f seconds of %zu Hz, %d channel%s, %d Bits [channelmask=%u] audio stream.\n",
             1.0 * target / count, count, vi.nchannels, vi.nchannels > 1 ? "s" : "",
             vi.BytesPerChannelSample() * 8, params.channel_mask);

    int64_t elapsed = get_current_time();

    if (params.format_type != FMT_RAWAUDIO) {
        write_audio_file_header(params, vi, version);
    }

    clip->GetAudio(data, 0, target % count, env);
    uint64_t wrote = fwrite(data, size, target % count, stdout);

    while (wrote < target) {
        clip->GetAudio(data, wrote, count, env);
        step = fwrite(data, size, count, stdout);
        if (step != count) break;
        wrote += step;
        a2pm_log(LOG_REPEAT, "wrote %.3f seconds [%" PRIu64 "%%]",
                 1.0 * wrote / count, (100 * wrote) / target);
    }

    fflush(stdout);

    elapsed = get_current_time() - elapsed;

    fprintf(stderr, "%s", "\n");

    a2pm_log(LOG_INFO, "total elapsed time is %.3f sec.\n",
             elapsed / 1000000.0);

    validate(wrote != target,
        std::format("only wrote {} of {} samples.\n", wrote, target));
}


void Avs2PipeMod::prepareY4MOut()
{
    if (vi.IsFieldBased()) {
        a2pm_log(LOG_WARNING,
                 "clip is FieldBased.\n"
                 "%19s yuv4mpeg2's spec doesn't support fieldbased clip.\n"
                 "%19s choose what you want.\n"
                 "%19s 1:add AssumeFrameBased()  2:add Weave()  others:exit\n"
                 "%19s input a number and press enter : ",
                 "", "", "", "");
        int k = fgetc(stdin);
        validate(k != '1' && k != '2', "good bye...\n");
        invokeFilter(k == '1' ? "AssumeFrameBased" : "Weave", clip);
    }

    if (vi.IsYUY2()) {
        invokeFilter("ConvertToYV16", clip);
    }
    if (vi.IsRGB24() || vi.IsRGB32()) {
        const char* names[] = {nullptr, "interlaced", "matrix"};
        AVSValue args[] = {
            clip,
            params.frame_type != 'p',
            vi.height < 720 ? "Rec601" : "Rec709"
        };
        invokeFilter("ConvertToYV24", AVSValue(args, 3), names);
    }
    if (vi.IsRGB48() || vi.IsRGB64() || vi.IsPlanarRGB()) {
        throw std::runtime_error("unsupported format.");
    }
    if (params.force10Bit) {
        if (get_sample_bits(vi.pixel_type) != 10) {
            AVSValue args[] = { clip, 10 };
            invokeFilter("ConvertBits", AVSValue(args, 2));
        }
        validate(get_sample_bits(vi.pixel_type) != 10, "failed to convert video to 10-bit.\n");
    } else if (sampleBits == 32 || (vi.IsY() && sampleBits >= 10 && sampleBits < 16)) {
        invokeFilter("ConvertTo16bit", clip);
    }

    // Packed RGB and YUY2 become planar during Y4M preparation.
    numPlanes = vi.IsY() ? 1 : get_num_planes(vi.pixel_type);
}


static void set_frame_props(Params& p, PVideoFrame& vf, ise_t* env)
{
    auto map = env->getFramePropsRO(vf);
    auto set_prop = [env, map](int& var, const char* key) {
        if (env->propGetType(map, key) == 'i') {
            var = env->propGetInt(map, key, 0, nullptr);
        }
    };

    if (p.sarnum == 0) {
        set_prop(p.sarnum, "_SARNum");
        set_prop(p.sarden, "_SARDen");
    }
    set_prop(p.colorrange, "_ColorRange");
    set_prop(p.colorprim, "_Primaries");
    set_prop(p.transfer, "_Transfer");
    set_prop(p.colormatrix, "_Matrix");
    set_prop(p.chromaloc, "_ChromaLocation");
}


template <bool Y4MOUT>
int Avs2PipeMod::writeFrames()
{
    const int planes[] = {
        0,
        vi.IsYUV() ? PLANAR_U : PLANAR_B,
        vi.IsYUV() ? PLANAR_V : PLANAR_R,
        PLANAR_A
    };

    const size_t buffsize = vi.BitsPerPixel() * vi.width * vi.height / 8;
    auto b = Buffer(buffsize, 64);
    uint8_t* buff = reinterpret_cast<uint8_t*>(b.data());

    auto frame = clip->GetFrame(0, env);
    int wrote = 0;

    if constexpr (Y4MOUT) {
        if (version >= 3.70) {
            set_frame_props(params, frame, env);
        }
        const char* range = "";
        if (params.colorrange == 0) {
            range = " XCOLORRANGE=FULL";
        } else if (params.colorrange == 1) {
            range = " XCOLORRANGE=LIMITED";
        }
        const char* color = get_string_y4mheader(vi.pixel_type, params.chromaloc);
        validate(!color, "unsupported pixel format for YUV4MPEG2 output.\n");
        auto header = std::format(
            "YUV4MPEG2 W{} H{} F{}:{} I{} A{}:{} C{}{}"
            " XCOLORPRIMARIES={} XTRANSFER={} XCOLORMATRIX={}",
            vi.width, vi.height, vi.fps_numerator, vi.fps_denominator,
            params.frame_type, params.sarnum, params.sarden, color, range,
            params.colorprim, params.transfer, params.colormatrix);
        puts(header.c_str());
    }

    while (true) {
        if constexpr (Y4MOUT) {
            puts("FRAME");
        }
        for (int p = 0; p < numPlanes; ++p) {
            int plane = planes[p];
            const uint8_t* srcp = frame->GetReadPtr(plane);
            int rowsize = frame->GetRowSize(plane);
            int pitch = frame->GetPitch(plane);
            int height = frame->GetHeight(plane);
            size_t count = rowsize * height;
            size_t step = 0;

            if (rowsize == pitch) {
                step = fwrite(srcp, 1, count, stdout);
            } else {
                env->BitBlt(buff, rowsize, srcp, pitch, rowsize, height);
                step = fwrite(buff, 1, count, stdout);
            }
            if (step != count) {
                goto finish;
            }
        }
        if (++wrote >= vi.num_frames) break;
        frame = clip->GetFrame(wrote, env);
    }

finish:
    fflush(stdout);
    return wrote;
}


void Avs2PipeMod::outVideo()
{
    validate(!vi.HasVideo(), "clip has no video.\n");
    trim();

    validate(_setmode(_fileno(stdout), _O_BINARY) == -1,
        "cannot switch stdout to binary mode.\n");

    if (params.format_type == FMT_RAWVIDEO_VFLIP) {
        invokeFilter("FlipVertical", clip);
    }

    bool y4mout = params.format_type == FMT_YUV4MPEG2;
    std::string msg;
    if (y4mout) {
        prepareY4MOut();
        const char* type = params.frame_type == 'p' ? "progressive" :
                           params.frame_type == 't' ? "tff" : "bff";
        msg = std::format("writing {} frames of {}/{} fps, {}x{},\n",
            vi.num_frames, vi.fps_numerator, vi.fps_denominator, vi.width,
            vi.height);
        msg += std::format("{:18} sar {}:{}, {} {} video.\n", "", params.sarnum,
            params.sarden, get_string_video_out(vi.pixel_type), type);
    } else {
        msg = std::format("writing {} frames of {}x{} {} rawvideo.\n",
             vi.num_frames, vi.width, vi.height,
            get_string_video_out(vi.pixel_type));
    }
    a2pm_log(LOG_INFO, msg.c_str());

    int64_t elapsed = get_current_time();

    int wrote = y4mout ? writeFrames<true>() : writeFrames<false>();

    elapsed = get_current_time() - elapsed;

    a2pm_log(LOG_INFO, "finished, wrote %d frames [%d%%].\n",
             wrote, 100 * wrote / vi.num_frames);
    a2pm_log(LOG_INFO, "total elapsed time is %.3f sec.\n",
             elapsed / 1000000.0);

    validate(wrote != vi.num_frames,
        std::format("only wrote {} of {} frames.\n", wrote, vi.num_frames));
}


template <typename T>
int Avs2PipeMod::writePixValuesAsText()
{
    const int planes[] = {
        0,
        vi.IsYUV() ? PLANAR_U : PLANAR_B,
        vi.IsYUV() ? PLANAR_V : PLANAR_R,
        PLANAR_A
    };

    int wrote = 0;
    while (wrote < vi.num_frames) {
        auto frame = clip->GetFrame(wrote, env);
        fprintf(stdout, "frame %d\n", wrote);

        for (int p = 0; p < numPlanes; ++p) {
            int plane = planes[p];
            const uint8_t* srcp = frame->GetReadPtr(plane);
            int width = frame->GetRowSize(plane) / sizeof(T);
            int height = frame->GetHeight(plane);
            int pitch = frame->GetPitch(plane);

            if (numPlanes > 1) {
                if (vi.IsYUV()) {
                    puts(p == 0 ? "Y-plane" : p == 1 ? "U-plane" : p == 2 ? "V-plane" : "Alpha");
                } else {
                    puts(p == 0 ? "G-plane" : p == 1 ? "B-plane" : p == 2 ? "R-plane" : "Alpha");
                }
            }

            for (int y = 0; y < height; ++y) {
                const T* s0 = reinterpret_cast<const T*>(srcp);
                for (int x = 0; x < width; ++x) {
                    if (sizeof(T) != 4) {
                        fprintf(stdout, "%u\t", static_cast<unsigned>(s0[x]));
                    } else {
                        fprintf(stdout, "%.8f\t", static_cast<float>(s0[x]));
                    }
                }
                fputc('\n', stdout);
                srcp += pitch;
            }
            fputc('\n', stdout);
        }
        ++wrote;
    }
    fflush(stdout);
    return wrote;
}


void Avs2PipeMod::dumpPixValues()
{
    validate(!vi.HasVideo(), "clip has no video.\n");
    trim();

    a2pm_log(LOG_INFO,
             "writing pixel values of %dx%dx%dframes to stdout as text.\n",
             vi.width, vi.height, vi.num_frames);

    info(false);
    puts("\n");

    int wrote = 0;
    if (sampleBits == 8) {
        wrote = writePixValuesAsText<uint8_t>();
    } else if (sampleBits != 32) {
        wrote = writePixValuesAsText<uint16_t>();
    } else {
        wrote = writePixValuesAsText<float>();
    }

    a2pm_log(LOG_INFO, "finished, wrote %d frames [%d%%].\n",
             wrote, 100 * wrote / vi.num_frames);

    validate(wrote != vi.num_frames, std::format("only wrote {} of {} frames.\n",
             wrote, vi.num_frames));
}


void Avs2PipeMod::dumpPluginFiltersList()
{
    printf("\navisynth_version %.3f / %s\n", version, versionString);
    printf("script_name      %s\n\n", input);

    try {
        auto filters = std::string(env->GetVar("$PluginFunctions$").AsString(""));
        size_t pos = filters.find(' ');
        while (pos != std::string::npos) {
            filters.replace(pos, 1, "\n");
            pos = filters.find(' ');
        }
        printf("%s\n", filters.c_str());
    } catch (...) {
        throw std::runtime_error("plugin funtions/filters not found.");
    }
}

static inline void procIntProp(std::stringstream& ss, const AVSMap* map,
    ise_t* env, const char* key)
{
    auto elms = env->propNumElements(map, key);
    if (elms > 1) {
        ss << "[";
        for (auto i = 0; i < elms; ++i) {
            ss << env->propGetInt(map, key, i, nullptr);
            ss << (i < elms - 1 ? ", " : "]");
        }
    } else {
        ss << env->propGetInt(map, key, 0, nullptr);
    }
}

static inline void procFloatProp(std::stringstream& ss, const AVSMap* map,
    ise_t* env, const char* key)
{
    auto elms = env->propNumElements(map, key);
    if (elms > 1) {
        ss << "[";
        for (auto i = 0; i < elms; ++i) {
            ss << std::format("{:.07f}",
                env->propGetFloat(map, key, i, nullptr))
                << (i < elms - 1 ? ", " : "]");
        }
    } else {
        ss << std::format("{:.07f}",
            env->propGetFloat(map, key, 0, nullptr));
    }
}


static inline void
setData(std::stringstream& ss,  const AVSMap* map, const char* key, int idx,
    ise_t* env, bool hasDataHint)
{
    auto data = env->propGetData(map, key, idx, nullptr);
    // Interface 10 cannot distinguish binary buffers from strings.
    if (!hasDataHint || env->propGetDataTypeHint(map, key, idx, nullptr) ==
            AVSPropDataTypeHint::PROPDATATYPEHINT_BINARY) {
        auto size = env->propGetDataSize(map, key, idx, nullptr);
        auto length = std::min(size, 16);
        std::vector<uint8_t> v(data, data + length);
        ss << "\"";
        for (auto j = 0; j < length; ++j) {
            ss << std::format("{:02x} ", v[j]);
        }
        ss << (length < size ? "...\"" : "\"");
    } else {
        ss << std::format("\"{}\"", data);
    }
}


static inline void procDataProp(std::stringstream& ss, const AVSMap* map,
    ise_t* env, const char* key, bool hasDataHint)
{
    auto elms = env->propNumElements(map, key);
    if (elms > 1) {
        ss << "[";
        for (auto i = 0; i < elms; ++i) {
            setData(ss, map, key, i, env, hasDataHint);
            ss << (i < elms - 1 ? ", " : "]");
        }
    } else {
        setData(ss, map, key, 0, env, hasDataHint);
    }
}


void Avs2PipeMod::dumpFrameProps()
{
    validate(version < 3.70, "frame properties does not exists.\n");
    validate(!vi.HasVideo(), "clip has no video.\n");
    trim();

    auto setProp = [](const char* key, const std::stringstream& val,
        const char* comma, std::stringstream& line) {
        line << std::format("\"{}\": {}{}", key, val.str(), comma);
    };

    int passed = 0;
    fputs("[\n", stdout);
    while (passed < vi.num_frames) {
        auto frame = clip->GetFrame(passed++, env);
        auto map = env->getFramePropsRO(frame);
        auto num = env->propNumKeys(map);

        std::stringstream line;
        line << "\t{";
        for (auto i = 0; i < num; ++i) {
            auto key = env->propGetKey(map, i);
            auto t = env->propGetType(map, key);
            auto comma = i == num - 1 ? "" : ", ";
            std::stringstream ss;
            if (t == 'i') {
                procIntProp(ss, map, env, key);
                setProp(key, ss, comma, line);
                continue;
            }
            if (t == 'f') {
                procFloatProp(ss, map, env, key);
                setProp(key, ss, comma, line);
                continue;
            }
            if (t == 's') {
                procDataProp(ss, map, env, key, interfaceVersion >= 11);
                setProp(key, ss, comma, line);
            }
        }
        if (vi.num_frames == passed) {
            line << "}\n";
        } else {
            line << "},\n";
        }
        fputs(line.str().c_str(), stdout);

        fprintf(stderr, "\ravs2pipemod[info]: output %d/%d frame properties.",
            passed, vi.num_frames);
    }
    fputs("]\n", stdout);
    fputs("\n", stderr);
    fflush(stdout);

    validate(passed != vi.num_frames,
        std::format("only output {} of {} frame properties.\n", passed,
            vi.num_frames));
}


Avs2PipeMod* Avs2PipeMod::create(const char* input, Params& p)
{
    typedef ise_t* (__stdcall *cse_t)(int);

    HMODULE dll = nullptr;
    ise_t* env = nullptr;

    try {
        const char* d = p.dll_path ? p.dll_path : "avisynth";
        dll = LoadLibraryExA(d , nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        validate(!dll, "failed to load avisynth.dll\n");

        auto pa = GetProcAddress(dll, "CreateScriptEnvironment");
        validate(!pa, "failed to load avisynth.dll\n");
        cse_t create_env = reinterpret_cast<cse_t>(pa);

        int apiVersion = 11;
        env = create_env(apiVersion);
        if (!env) {
            apiVersion = 10;  // AviSynth+ 3.7.3
            env = create_env(apiVersion);
        }
        validate(!env, "failed to create AviSynth environment (interface 11 or 10 required).\n");

        AVS_linkage = env->GetAVSLinkage();

        AVSValue res = env->Invoke("Import", AVSValue(input));
        validate(!res.IsClip(), "Script didn't return a clip.\n");

        return new Avs2PipeMod(dll, env, res.AsClip(), input, p, apiVersion);

    } catch (const std::exception&) {
        AVS_linkage = nullptr;
        if (env) {
            env->DeleteScriptEnvironment();
        }
        if (dll) {
            FreeLibrary(dll);
        }
        throw;
    } catch (AvisynthError e) {
        fprintf(stderr, "avs2pipemod64[error]: %s\n", e.msg);
        AVS_linkage = nullptr;
        env->DeleteScriptEnvironment();
        FreeLibrary(dll);
        exit(-1);
    } catch (...) {
        throw std::runtime_error("unkown exception.\n");
    }

    return nullptr;
}


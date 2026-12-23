avs2pipemod is a modified version of avs2pipe basically only for my purpose.
Thanks to Chris Beswick who released avs2pipe under GPL 3.

source code : https://github.com/chikuzen/avs2pipemod

Differences with original
* Display total elapsed time.
* contents of 'info'
* New option 'benchmark'.
* New option 'trim'.
* New option 'dumptxt'
* New option 'filters'
* New option 'dumpprops'
* 'y4mp', 'y4mq', 'y4mt', 'y4mb' and 'rawvideo' options instead of 'video'.
* FieldBased input will be corrected to framebased on yuv4mpeg2 output modes.
* Colorspace conversion that takes colormatrix and interlace into consideration.
* 'wav', 'extwav' and 'rawaudio' option instead of 'audio'.
* Convert bit depth function in audio output mode.


Usage
    Run avs2pipemod64.exe without arguments to display all options.
    For 32-bit builds, use avs2pipemod.exe.

Progressive 10-bit Y4M output
    avs2pipemod64 -y4mq input.avs > output.y4m
    avs2pipemod64 -q=4:3 input.avs > output.y4m

    -q and -y4mq mark the output as progressive (Ip). They use AviSynth+
    ConvertBits to convert supported input to 10 bits per sample when needed.
    YUV 4:2:0, 4:2:2 and 4:4:4 keep their chroma subsampling. Deinterlace
    interlaced footage in the script before using this option.

    The optional ratio sets the sample aspect ratio (SAR). If omitted,
    the first frame's SAR is used when available. The legacy -y4mbits
    option has no effect. For other depths, use ConvertBits in the script
    and select -y4mp for progressive YUV output.

Audio channel mask
    avs2pipemod64 -info input.avs

    For clips with audio, a:channel_mask reports the decimal speaker mask
    supplied by AviSynth+. A value of 0 means no mask was reported.
    In that case, -extwav uses a default layout for 1 to 8 channels.

Windows filenames and paths
    On Windows 10 version 1903 and later, the executable requests UTF-8
    for the process code page so script filenames can include Unicode.
    AviSynth+ handles the encoding of the script contents.

    On Windows 10 version 1607 and later, the executable opts in to long
    paths. Enable "Enable Win32 long paths" in Group Policy or set
    LongPathsEnabled to 1 under HKLM\SYSTEM\CurrentControlSet\Control\FileSystem.
    AviSynth+ and any plugins that open files must also support those paths.

Requirements:
	- AviSynth+ 3.7.3 or later.
	- Windows 7 sp1 or later.
	- Microsoft Visual C++ Redistributable v14.


                                        written by Oka Motofumi

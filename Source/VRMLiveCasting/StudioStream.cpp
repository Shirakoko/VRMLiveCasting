#include "StudioLiveInternal.h"
#include "Async/Async.h"
#include "Misc/ScopeLock.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

bool FStudioStreamSettings::Validate(FString& Reason) const
{
    if(!Server.StartsWith(TEXT("rtmp://"),ESearchCase::CaseSensitive)&&
       !Server.StartsWith(TEXT("rtmps://"),ESearchCase::CaseSensitive))
    { Reason=TEXT("服务器地址必须以 rtmp:// 或 rtmps:// 开头。"); return false; }
    const int32 Start=Server.StartsWith(TEXT("rtmps://"))?8:7;
    const FString Host=Server.Mid(Start).Left( Server.Mid(Start).Find(TEXT("/"))==INDEX_NONE?
        Server.Len()-Start:Server.Mid(Start).Find(TEXT("/")));
    const auto Invalid=[](const FString& Value){
        for(TCHAR C:Value) if(C<=32||C==127||C==TEXT('#')||C==TEXT('\\')) return true;
        return false;
    };
    if(Host.IsEmpty()||Host.Contains(TEXT("@"))||Server.Contains(TEXT("?"))||Invalid(Server)||Server.Len()>1024)
    { Reason=TEXT("请填写不含账号、查询参数或推流码的服务器地址。"); return false; }
    if(Key.IsEmpty()||Key.StartsWith(TEXT("/"))||Key.Len()>2048||Invalid(Key))
    { Reason=TEXT("请输入平台提供的推流码，不要包含空格或换行。"); return false; }
    if((Height!=720&&Height!=1080)||(Fps!=30&&Fps!=60)||Kbps<500||Kbps>30000)
    { Reason=TEXT("请选择有效的分辨率、帧率及 500–30000 kbps 码率。"); return false; }
    Reason.Reset();
    return true;
}

namespace StudioLiveInternal
{
namespace
{
struct FAttempt
{
    FAtomicStop& Quit;
    double Deadline=0;
    bool bPublishing=false,bDraining=false;
    explicit FAttempt(FAtomicStop& In):Quit(In){}
    static int Interrupt(void* Opaque)
    {
        const auto& Self=*static_cast<FAttempt*>(Opaque);
        return (!Self.bPublishing&&Self.Quit.load())||(Self.Deadline>0&&FPlatformTime::Seconds()>Self.Deadline);
    }
    void Limit(double Seconds){ Deadline=FPlatformTime::Seconds()+Seconds; }
    AVFormatContext* Format=nullptr;
    AVCodecContext* Video=nullptr;
    AVCodecContext* Audio=nullptr;
    AVStream* VideoTrack=nullptr;
    AVStream* AudioTrack=nullptr;
    AVFrame* VideoFrame=nullptr;
    AVFrame* AudioFrame=nullptr;
    AVPacket* Packet=nullptr;
    SwsContext* Scale=nullptr;
    FString Encoder;
    int64 Bytes=0;
    const FVideoFrame* Scaled=nullptr;
    TSharedPtr<const FVideoFrame,ESPMode::ThreadSafe> LastVideo;
    ~FAttempt()
    {
        if(Format&&Format->pb)
        {
            // In the failed or stopped case an interrupted socket must not prolong shutdown.
            Limit(.5);
            avio_closep(&Format->pb);
        }
        avformat_free_context(Format);
        sws_freeContext(Scale);
        av_frame_free(&VideoFrame);
        av_frame_free(&AudioFrame);
        av_packet_free(&Packet);
        avcodec_free_context(&Video);
        avcodec_free_context(&Audio);
    }
    bool TryVideo(const FStudioStreamSettings& S,const char* Name,bool bHardware)
    {
        const auto* Codec=avcodec_find_encoder_by_name(Name);
        if(!Codec) return false;
        Video=avcodec_alloc_context3(Codec);
        if(!Video) return false;
        Video->width=S.Height==720?1280:1920;
        Video->height=S.Height;
        Video->pix_fmt=AV_PIX_FMT_YUV420P;
        Video->time_base={1,S.Fps};
        Video->framerate={S.Fps,1};
        Video->bit_rate=int64(S.Kbps)*1000;
        Video->rc_max_rate=Video->bit_rate;
        Video->rc_buffer_size=int32(Video->bit_rate);
        Video->max_b_frames=0;
        Video->gop_size=S.Fps*2;
        Video->color_primaries=AVCOL_PRI_BT709;
        Video->color_trc=AVCOL_TRC_BT709;
        Video->colorspace=AVCOL_SPC_BT709;
        Video->color_range=AVCOL_RANGE_MPEG;
        Video->flags|=AV_CODEC_FLAG_GLOBAL_HEADER|AV_CODEC_FLAG_LOW_DELAY;
        AVDictionary* Options=nullptr;
        if(!FCStringAnsi::Strcmp(Name,"h264_nvenc"))
        {
            av_dict_set(&Options,"preset","p4",0);
            av_dict_set(&Options,"tune","ll",0);
            av_dict_set(&Options,"rc","cbr",0);
            av_dict_set(&Options,"zerolatency","1",0);
        }
        else if(!FCStringAnsi::Strcmp(Name,"h264_mf"))
        {
            av_dict_set(&Options,"hw_encoding",bHardware?"1":"0",0);
            av_dict_set(&Options,"rate_control","cbr",0);
            av_dict_set(&Options,"scenario","live_streaming",0);
        }
        const int Result=avcodec_open2(Video,Codec,&Options);
        av_dict_free(&Options);
        if(Result<0){ avcodec_free_context(&Video); return false; }
        Encoder=FString(UTF8_TO_TCHAR(Name));
        if(!FCStringAnsi::Strcmp(Name,"h264_mf")) Encoder+=bHardware?TEXT(" (硬件)"):TEXT(" (软件)");
        return true;
    }
    bool Initialize(const FStudioStreamSettings& S,FString& Error,bool bTestSoftware)
    {
        if((bTestSoftware||!TryVideo(S,"h264_nvenc",true))&&
           (bTestSoftware||!TryVideo(S,"h264_mf",true))&&!TryVideo(S,"h264_mf",false)&&!TryVideo(S,"libopenh264",false))
        { Error=TEXT("没有可用的 H.264 编码器。请检查显卡驱动或 Windows 媒体功能。"); return false; }
        const auto* Codec=avcodec_find_encoder_by_name("aac");
        if(!Codec||(Audio=avcodec_alloc_context3(Codec))==nullptr)
        { Error=TEXT("无法初始化 AAC 编码器。"); return false; }
        Audio->sample_rate=Rate;
        Audio->sample_fmt=AV_SAMPLE_FMT_FLTP;
        Audio->time_base={1,Rate};
        Audio->bit_rate=160000;
        Audio->ch_layout=AV_CHANNEL_LAYOUT_STEREO;
        Audio->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;
        if(avcodec_open2(Audio,Codec,nullptr)<0||Audio->frame_size!=Samples)
        { Error=TEXT("无法初始化 AAC 编码器。"); return false; }
        if(avformat_alloc_output_context2(&Format,nullptr,"flv",nullptr)<0||!Format)
        { Error=TEXT("无法初始化直播封装。"); return false; }
        VideoTrack=avformat_new_stream(Format,nullptr);
        AudioTrack=avformat_new_stream(Format,nullptr);
        if(!VideoTrack||!AudioTrack||
           avcodec_parameters_from_context(VideoTrack->codecpar,Video)<0||
           avcodec_parameters_from_context(AudioTrack->codecpar,Audio)<0)
        { Error=TEXT("无法初始化直播封装。"); return false; }
        VideoTrack->time_base=Video->time_base;
        VideoTrack->avg_frame_rate=Video->framerate;
        AudioTrack->time_base=Audio->time_base;
        Format->interrupt_callback={&Interrupt,this};
        Format->max_interleave_delta=100000;
        VideoFrame=av_frame_alloc();
        AudioFrame=av_frame_alloc();
        Packet=av_packet_alloc();
        Scale=sws_getContext(VideoWidth,VideoHeight,AV_PIX_FMT_BGRA,Video->width,Video->height,
            Video->pix_fmt,SWS_FAST_BILINEAR,nullptr,nullptr,nullptr);
        if(!VideoFrame||!AudioFrame||!Scale||!Packet)
        { Error=TEXT("无法分配直播缓冲区。"); return false; }
        const int* Coefficients=sws_getCoefficients(SWS_CS_ITU709);
        sws_setColorspaceDetails(Scale,Coefficients,1,Coefficients,0,0,1<<16,1<<16);
        VideoFrame->format=Video->pix_fmt;
        VideoFrame->width=Video->width;
        VideoFrame->height=Video->height;
        VideoFrame->color_range=Video->color_range;
        VideoFrame->color_primaries=Video->color_primaries;
        VideoFrame->color_trc=Video->color_trc;
        VideoFrame->colorspace=Video->colorspace;
        AudioFrame->format=Audio->sample_fmt;
        AudioFrame->sample_rate=Rate;
        AudioFrame->ch_layout=AV_CHANNEL_LAYOUT_STEREO;
        AudioFrame->nb_samples=Samples;
        if(av_frame_get_buffer(VideoFrame,32)<0||av_frame_get_buffer(AudioFrame,0)<0)
        { Error=TEXT("无法分配直播帧。"); return false; }
        return true;
    }
    bool Connect(const FStudioStreamSettings& S)
    {
        AVDictionary* Options=nullptr;
        av_dict_set(&Options,"rw_timeout","5000000",0);
        if(S.Server.StartsWith(TEXT("rtmps://"))) av_dict_set(&Options,"tls_verify","1",0);
        FString Url=S.Server;
        if(!Url.EndsWith(TEXT("/"))) Url+=TEXT("/");
        Url+=S.Key;
        const FTCHARToUTF8 Address(*Url);
        const AVIOInterruptCB InterruptCb={&Interrupt,this};
        Limit(8);
        int Result=avio_open2(&Format->pb,Address.Get(),AVIO_FLAG_WRITE,&InterruptCb,&Options);
        av_dict_free(&Options);
        if(Result<0) return false;
        av_dict_set(&Options,"flvflags","no_duration_filesize",0);
        Limit(5);
        Result=avformat_write_header(Format,&Options);
        av_dict_free(&Options);
        bPublishing=Result>=0;
        return bPublishing;
    }
    bool Write(AVCodecContext* EncoderContext,AVStream* Track,AVFrame* Frame)
    {
        if(avcodec_send_frame(EncoderContext,Frame)<0) return false;
        for(;;)
        {
            const int Result=avcodec_receive_packet(EncoderContext,Packet);
            if(Result==AVERROR(EAGAIN)||Result==AVERROR_EOF) return true;
            if(Result<0) return false;
            Packet->stream_index=Track->index;
            av_packet_rescale_ts(Packet,EncoderContext->time_base,Track->time_base);
            const int32 PacketSize=Packet->size;
            if(!bDraining) Limit(3);
            const int Written=av_interleaved_write_frame(Format,Packet);
            av_packet_unref(Packet);
            if(Written<0||Format->pb->error<0) return false;
            Bytes+=PacketSize;
        }
    }
    bool SendVideo(const TSharedPtr<const FVideoFrame,ESPMode::ThreadSafe>& Frame,int64 Pts,int32 Fps)
    {
        if(!LastVideo&&!Frame) return false;
        if(Frame&&Frame.Get()!=Scaled)
        {
            if(av_frame_make_writable(VideoFrame)<0) return false;
            const uint8* Pixels[]={Frame->Pixels.GetData()};
            const int Stride[]={VideoWidth*4};
            if(sws_scale(Scale,Pixels,Stride,0,VideoHeight,VideoFrame->data,VideoFrame->linesize)!=Video->height) return false;
            LastVideo=Frame;
            Scaled=Frame.Get();
        }
        VideoFrame->pts=Pts;
        VideoFrame->pict_type=Pts%(Fps*2)==0?AV_PICTURE_TYPE_I:AV_PICTURE_TYPE_NONE;
        return Write(Video,VideoTrack,VideoFrame);
    }
    bool SendAudio(const FAudioBlock& Block,int64 Pts)
    {
        if(av_frame_make_writable(AudioFrame)<0) return false;
        auto* Left=reinterpret_cast<float*>(AudioFrame->data[0]);
        auto* Right=reinterpret_cast<float*>(AudioFrame->data[1]);
        for(int32 I=0;I<Samples;++I){ Left[I]=Block.Data[2*I]; Right[I]=Block.Data[2*I+1]; }
        AudioFrame->pts=Pts;
        return Write(Audio,AudioTrack,AudioFrame);
    }
    void Drain()
    {
        if(!Format->pb||Format->pb->error<0||Bytes<=0) return;
        // Media Foundation and AAC can retain frames. On an intentional stop,
        // deliver their tails and unpublish, while bounding a slow socket.
        bDraining=true;
        Limit(.8);
        if(Write(Video,VideoTrack,nullptr)&&Write(Audio,AudioTrack,nullptr))
            av_write_trailer(Format);
    }
};
}

FStream::~FStream(){ Stop(); if(Worker.IsValid()) Worker.Wait(); }
bool FStream::Start(const FStudioStreamSettings& Settings,FString& Reason)
{
    if(Worker.IsValid()&&!Worker.IsReady()){ Reason=TEXT("上一次推流尚未停止。"); return false; }
    if(!Settings.Validate(Reason)) return false;
    Quit.store(false);
    {
        FScopeLock Guard(&Lock);
        State={};
        State.State=EStudioLiveState::Connecting;
    }
    {
        FScopeLock Guard(&Bus->Lock);
        Bus->Audio.Reset();
        Bus->Video.Reset();
    }
    Bus->Dropped.store(0);
    Bus->bStreaming.store(true);
    Worker=Async(EAsyncExecution::Thread,[this,Settings]{Run(Settings);});
    return true;
}
void FStream::Stop()
{
    FScopeLock Guard(&Lock);
    if(State.State==EStudioLiveState::Idle||State.State==EStudioLiveState::Failed) return;
    Quit.store(true);
    Bus->bStreaming.store(false);
    State.State=EStudioLiveState::Stopping;
}
FStudioLiveStatus FStream::Status() const
{
    FScopeLock Guard(&Lock);
    auto S=State;
    S.Dropped=Bus->Dropped.load();
    return S;
}
void FStream::Run(FStudioStreamSettings Settings)
{
    bool bWasLive=false;
    double LiveStart=0;
    FString Error;
    const bool bTestSoftware=FParse::Param(FCommandLine::Get(),TEXT("StudioTestStream"))&&
        FParse::Param(FCommandLine::Get(),TEXT("StudioTestSoftwareEncoder"));
    for(int32 Retry=0;Retry<=10&&!Quit.load();++Retry)
    {
        if(Retry)
        {
            {
                FScopeLock Guard(&Lock);
                if(Quit.load()) break;
                State.State=EStudioLiveState::Reconnecting;
                State.Retry=Retry;
                State.Kbps=0;
                State.Error=Error;
            }
            const double Until=FPlatformTime::Seconds()+5;
            while(!Quit.load()&&FPlatformTime::Seconds()<Until) FPlatformProcess::SleepNoStats(.025f);
            if(Quit.load()) break;
        }
        FAttempt Attempt(Quit);
        if(!Attempt.Initialize(Settings,Error,bTestSoftware)) break;
        if(!Attempt.Connect(Settings))
        {
            Error=TEXT("无法连接推流服务器。请检查地址、推流码、网络以及 RTMPS 证书。");
            if(bWasLive) continue;
            break;
        }
        int64 Start=0,NextAudio=0,NextVideo=0,LastBytes=0;
        constexpr double BlockSeconds=double(Samples)/Rate;
        constexpr int64 LookAheadBlocks=3; // Gives async GPU readback 64 ms to arrive before frame selection.
        double LastStats=FPlatformTime::Seconds(),LastMedia=LastStats;
        while(!Quit.load())
        {
            FAudioBlock Block;
            bool bHaveBlock=false, bOverrun=false;
            {
                FScopeLock Guard(&Bus->Lock);
                auto& Blocks=Bus->Audio;
                if((Start||!Bus->Video.IsEmpty())&&Blocks.Num()>LookAheadBlocks)
                {
                    if(!Start)
                    {
                        Start=Blocks.Last().Number-LookAheadBlocks;
                        NextAudio=Start;
                    }
                    int32 Skip=0;
                    while(Skip<Blocks.Num()&&Blocks[Skip].Number<NextAudio) ++Skip;
                    if(Skip) Blocks.RemoveAt(0,Skip,EAllowShrinking::No);
                    if(Blocks.Num()&&Blocks.Last().Number>=NextAudio+LookAheadBlocks)
                    {
                        bOverrun=Blocks.Last().Number-NextAudio>24;
                        bHaveBlock=true;
                        if(Blocks[0].Number==NextAudio)
                        {
                            Block=Blocks[0];
                            Blocks.RemoveAt(0,1,EAllowShrinking::No);
                        }
                        else Block.Number=NextAudio;
                    }
                }
            }
            const double Now=FPlatformTime::Seconds();
            if(!bHaveBlock)
            {
                if(Now-LastMedia>5){ Error=TEXT("没有收到可用的直播画面或音频时钟。"); break; }
                FPlatformProcess::SleepNoStats(.002f);
                continue;
            }
            if(bOverrun){ Error=TEXT("编码或网络未能跟上直播，请降低画质或码率。"); break; }
            LastMedia=Now;
            const int64 AudioPts=(Block.Number-Start)*Samples;
            bool bVideoOK=true;
            while(NextVideo*Rate<(AudioPts+Samples)*Settings.Fps)
            {
                TSharedPtr<const FVideoFrame,ESPMode::ThreadSafe> Frame;
                const double Target=Start*BlockSeconds+(double(NextVideo)+.5)/Settings.Fps;
                {
                    FScopeLock Guard(&Bus->Lock);
                    auto& Frames=Bus->Video;
                    int32 Best=0;
                    // Use each recent capture once. A narrow timing tolerance absorbs
                    // render jitter without inventing motion or queuing stale imagery.
                    while(Best+1<Frames.Num()&&Frames[Best]->At<Target-.035) ++Best;
                    if(Best<Frames.Num()&&(!Attempt.LastVideo||Frames[Best]->At<=Target+.018))
                    {
                        Frame=Frames[Best];
                        Frames.RemoveAt(0,Best+1,EAllowShrinking::No);
                    }
                }
                if(!Frame) Frame=Attempt.LastVideo;
                if(Frame.Get()==Attempt.Scaled) Bus->Dropped.fetch_add(1);
                bVideoOK=Attempt.SendVideo(Frame,NextVideo++,Settings.Fps);
                if(!bVideoOK) break;
            }
            if(!bVideoOK||!Attempt.SendAudio(Block,AudioPts))
            { Error=TEXT("编码或网络发送已中断。"); break; }
            ++NextAudio;
            if(Attempt.Bytes>0&&(!bWasLive||Now-LastStats>=1||NextAudio==Start+1))
            {
                FScopeLock Guard(&Lock);
                if(Quit.load()) break;
                if(!bWasLive){ bWasLive=true; LiveStart=Now; }
                State.State=EStudioLiveState::Live;
                State.Encoder=Attempt.Encoder;
                State.Error.Reset();
                State.Seconds=Now-LiveStart;
                if(Now-LastStats>=1)
                {
                    State.Kbps=FMath::RoundToInt32((Attempt.Bytes-LastBytes)*.008/FMath::Max(.001,Now-LastStats));
                    LastBytes=Attempt.Bytes;
                    LastStats=Now;
                }
            }
            // Keep packet timestamps constrained by the same clock used by the mixer.
            if(NextAudio*BlockSeconds>Now+.05) FPlatformProcess::SleepNoStats(.002f);
        }
        if(Quit.load()) Attempt.Drain();
        if(!bWasLive) break;
    }
    Bus->bStreaming.store(false);
    {
        FScopeLock BusGuard(&Bus->Lock);
        Bus->Audio.Reset();
        Bus->Video.Reset();
    }
    FScopeLock Guard(&Lock);
    State.Kbps=0;
    if(Quit.load()) State={};
    else { State.State=EStudioLiveState::Failed; State.Error=Error.IsEmpty()?TEXT("直播输出中止。"):Error; }
}
}

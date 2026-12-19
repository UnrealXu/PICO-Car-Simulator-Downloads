#include "CarGuide.h"

#include "Async/Async.h"
#include "Audio.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Components/AudioComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/ConfigCacheIni.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"
#if PLATFORM_ANDROID
#include "Android/AndroidApplication.h"
#include "Android/AndroidJNI.h"
#include "Android/AndroidJavaEnv.h"
#endif

#define LOCTEXT_NAMESPACE "CarGuide"

namespace
{
#if PLATFORM_ANDROID
TWeakObjectPtr<UCarGuide> ActiveCarGuide;
int32 NextSpeechId = 0;

void GuideSpeechCommand(int32 Operation, int32 Id)
{
    if (JNIEnv* Env = FAndroidApplication::GetJavaEnv())
    {
        static jmethodID Method = FJavaWrapper::FindMethod(Env, FJavaWrapper::GameActivityClassID,
            "AndroidThunkJava_CarGuideSpeech", "(II)V", false);
        FJavaWrapper::CallVoidMethod(Env, FJavaWrapper::GameActivityThis, Method, Operation, Id);
    }
}
#endif

constexpr TCHAR LocalGuide[] = TEXT("http://127.0.0.1:17836/");

const TCHAR* ChatUrl = TEXT("https://dashscope.aliyuncs.com/compatible-mode/v1/chat/completions");

FString DeviceKey()
{
#if PLATFORM_ANDROID
    if (JNIEnv* Env = FAndroidApplication::GetJavaEnv())
    {
        static jmethodID Method = FJavaWrapper::FindMethod(Env, FJavaWrapper::GameActivityClassID,
            "AndroidThunkJava_CarGuideKey", "()Ljava/lang/String;", false);
        return FJavaHelper::FStringFromLocalRef(Env, (jstring)Env->CallObjectMethod(FJavaWrapper::GameActivityThis, Method));
    }
#endif
    return {};
}

TSharedPtr<FJsonObject> Message(const FString& Role, const FString& Content)
{
    auto Value = MakeShared<FJsonObject>();
    Value->SetStringField(TEXT("role"), Role);
    Value->SetStringField(TEXT("content"), Content);
    return Value;
}

FString ChatText(const TSharedPtr<FJsonObject>& Body)
{
    const TArray<TSharedPtr<FJsonValue>>* Choices;
    if (!Body || !Body->TryGetArrayField(TEXT("choices"), Choices) || Choices->IsEmpty()) { return {}; }
    const TSharedPtr<FJsonObject>* Choice;
    const TSharedPtr<FJsonObject>* Msg;
    FString Text;
    if ((*Choices)[0]->TryGetObject(Choice) && (*Choice)->TryGetObjectField(TEXT("message"), Msg))
    {
        (*Msg)->TryGetStringField(TEXT("content"), Text);
    }
    return Text.TrimStartAndEnd();
}

void SetCloudBody(FHttpRequestPtr Req, const FString& Url, const FString& Key, const TSharedRef<FJsonObject>& Body)
{
    FString Json;
    FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Json));
    Req->SetURL(Url);
    Req->SetVerb(TEXT("POST"));
    Req->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Req->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Key);
    Req->SetContentAsString(Json);
}

FString GuideEndpoint()
{
    FString Url;
    GConfig->GetString(TEXT("CarProject.Guide"), TEXT("Endpoint"), Url, GGameIni);
    Url.TrimStartAndEndInline();
    return Url.StartsWith(TEXT("https://")) ? Url : FString(LocalGuide) + TEXT("guide");
}

FHttpRequestPtr VoiceRequest(const TCHAR* Path, const TCHAR* Type)
{
    FHttpRequestPtr NewRequest = FHttpModule::Get().CreateRequest();
    NewRequest->SetURL(FString(LocalGuide) + Path);
    NewRequest->SetVerb(TEXT("POST"));
    NewRequest->SetHeader(TEXT("Content-Type"), Type);
    NewRequest->SetTimeout(11.0f);
    return NewRequest;
}
}

#if PLATFORM_ANDROID
extern "C" JNIEXPORT void JNICALL Java_com_epicgames_unreal_GameActivity_nativeCarGuideSpeech(
    JNIEnv*, jobject, jint Id, jint Event)
{
    AsyncTask(ENamedThreads::GameThread, [Id, Event]
    {
        if (UCarGuide* Guide = ActiveCarGuide.Get())
        {
            Guide->SpeechResult(Id, Event);
        }
    });
}

extern "C" JNIEXPORT void JNICALL Java_com_epicgames_unreal_GameActivity_nativeCarGuideAudio(
    JNIEnv* Env, jobject, jint Id, jbyteArray Audio)
{
    TArray<uint8> Pcm;
    if (Audio)
    {
        Pcm.SetNumUninitialized(Env->GetArrayLength(Audio));
        Env->GetByteArrayRegion(Audio, 0, Pcm.Num(), reinterpret_cast<jbyte*>(Pcm.GetData()));
    }
    AsyncTask(ENamedThreads::GameThread, [Id, Pcm = MoveTemp(Pcm)]() mutable
    {
        if (UCarGuide* Guide = ActiveCarGuide.Get())
        {
            Guide->Transcribe(Id, MoveTemp(Pcm));
        }
    });
}
#endif

void UCarGuide::Open()
{
    if (bOpen)
    {
        return;
    }
    bOpen = true;
    Notice = PLATFORM_ANDROID ? LOCTEXT("VoiceReady", "点说话提问。停顿后，文字会自动发给百炼。") :
        LOCTEXT("Ready", "选择一个问题，或输入你想了解的内容。");
#if PLATFORM_ANDROID
    ActiveCarGuide = this;
#endif
}

ECarGuidePhase UCarGuide::GetPhase() const
{
    if (bListening)
    {
        return SpeechRequest ? ECarGuidePhase::Transcribing : ECarGuidePhase::Listening;
    }
    if (Request) { return ECarGuidePhase::Thinking; }
    if (SpeechRequest) { return ECarGuidePhase::PreparingSpeech; }
    if (SpokenAudio.IsValid() && SpokenAudio->IsPlaying()) { return ECarGuidePhase::Speaking; }
    return ECarGuidePhase::Idle;
}

void UCarGuide::Close()
{
    if (!bOpen)
    {
        return;
    }
    bOpen = false;
    NarrationClip = INDEX_NONE;
    StopListening();
    StopReading();
#if PLATFORM_ANDROID
    if (ActiveCarGuide.Get() == this)
    {
        ActiveCarGuide.Reset();
    }
#endif
    if (Request)
    {
        Request->OnProcessRequestComplete().Unbind();
        Request->CancelRequest();
        Request.Reset();
    }
    Answer = FText::GetEmpty();
    SubmittedQuestion = FText::GetEmpty();
    bOnlineReply = false;
    Draft.Reset();
    LastQuestion.Reset();
    LastAnswer.Reset();
}

void UCarGuide::Ask(FString Question, const FString& Context, const FText& LocalAnswer)
{
    Question = Question.TrimStartAndEnd().Left(160);
    if (!bOpen || IsBusy() || Question.IsEmpty())
    {
        return;
    }
    StopReading();
    NarrationClip = INDEX_NONE;
    Draft.Reset();
    SubmittedQuestion = FText::FromString(Question);
    Answer = FText::GetEmpty();
    bOnlineReply = false;
    const FString Url = GuideEndpoint();
    const auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("question"), Question);
    Body->SetStringField(TEXT("context"), Context.Left(850));
    Body->SetStringField(TEXT("previous_question"), LastQuestion);
    Body->SetStringField(TEXT("previous_answer"), LastAnswer);
    FString Json;
    FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Json));
    Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(Url);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Request->SetContentAsString(Json);
#if PLATFORM_ANDROID
    const FString Key = DeviceKey();
    if (Key.IsEmpty())
    {
        Request.Reset();
        Present(LocalAnswer, LOCTEXT("DeviceKeyMissing", "本机资料 · 头显尚未配置百炼"), false);
        return;
    }
    auto Payload = MakeShared<FJsonObject>();
    Payload->SetStringField(TEXT("model"), TEXT("qwen4-max"));
    Payload->SetBoolField(TEXT("enable_thinking"), false);
    Payload->SetNumberField(TEXT("max_tokens"), 320);
    Payload->SetArrayField(TEXT("messages"), {
        MakeShared<FJsonValueObject>(Message(TEXT("system"), TEXT("你是奥迪 A5 展厅中文讲解员。依据展品资料和上文回答当前问题，用五十至一百二十个汉字，不编造车型规格。"))),
        MakeShared<FJsonValueObject>(Message(TEXT("user"), Json))});
    SetCloudBody(Request, ChatUrl, Key, Payload);
#endif
    Request->SetTimeout(30.0f);
    Request->OnProcessRequestComplete().BindWeakLambda(this,
        [this, LocalAnswer, Question = MoveTemp(Question)](FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSucceeded)
        {
            if (!bOpen || Request != Completed)
            {
                return;
            }
            Complete(Completed, Response, bSucceeded, LocalAnswer);
            if (bOnlineReply)
            {
                LastQuestion = Question;
                LastAnswer = Answer.ToString();
            }
        });
    Notice = LOCTEXT("Asking", "正在向百炼提问…");
    if (!Request->ProcessRequest())
    {
        Complete(Request, nullptr, false, LocalAnswer);
    }
}

void UCarGuide::Complete(FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSucceeded, const FText& LocalAnswer)
{
    if (Request != Completed)
    {
        return;
    }
    Request.Reset();
    const int32 Code = Response ? Response->GetResponseCode() : 0;
    TSharedPtr<FJsonObject> Result;
    if (bSucceeded && Response && Response->GetContentLength() <= 8192)
    {
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Result);
    }
    FString Source, Reply, Error;
#if PLATFORM_ANDROID
    if (Code == 200 && !(Reply = ChatText(Result)).IsEmpty())
    {
        Present(FText::FromString(Reply.Left(550)), LOCTEXT("DeviceOnline", "头显直连 · 百炼"), true);
        return;
    }
#endif
    if (Code == 200 && Result && Result->TryGetStringField(TEXT("source"), Source) &&
        Result->TryGetStringField(TEXT("answer"), Reply) && !Reply.TrimStartAndEnd().IsEmpty())
    {
        if (Source == TEXT("qwen4-max"))
        {
            Present(FText::FromString(Reply.Left(550)), LOCTEXT("Qwen", "百炼 · Qwen4-Max"), true);
            return;
        }
#if !UE_BUILD_SHIPPING
        if (Source == TEXT("test"))
        {
            Present(FText::FromString(Reply.Left(550)), LOCTEXT("Test", "联调测试回复"), false);
            return;
        }
#endif
    }
    if (Result)
    {
        Result->TryGetStringField(TEXT("error"), Error);
    }
    const FText Status = Error == TEXT("missing_key") ? LOCTEXT("NoCredential", "本地资料 · 百炼尚未配置密钥") :
        Error == TEXT("cloud_auth") ? LOCTEXT("CredentialRejected", "本地资料 · 百炼鉴权失败") :
        LOCTEXT("Unavailable", "本地资料 · 云端讲解暂不可用");
    UE_LOG(LogTemp, Display, TEXT("CarGuide cloud unavailable http=%d missing_key=%d"), Code, Error == TEXT("missing_key"));
    Present(LocalAnswer, Status, false);
}

void UCarGuide::Present(FText Text, FText Status, bool bOnline)
{
    Answer = MoveTemp(Text);
    Notice = MoveTemp(Status);
    bOnlineReply = bOnline;
    UE_LOG(LogTemp, Display, TEXT("CarGuide reply online=%d chars=%d"), bOnline, Answer.ToString().Len());
    ReadAnswer();
}

void UCarGuide::Listen(FString Context, FText LocalAnswer)
{
#if PLATFORM_ANDROID
    if (!bOpen || IsBusy())
    {
        return;
    }
    const bool bInterruptedReading = SpokenAudio.IsValid() && SpokenAudio->IsPlaying();
    StopReading();
    VoiceContext = MoveTemp(Context);
    VoiceLocalAnswer = MoveTemp(LocalAnswer);
    bListening = true;
    RecognizerId = ++NextSpeechId;
    Notice = LOCTEXT("Listening", "正在听。说完停一下，就会自动发送。");
    UE_LOG(LogTemp, Display, TEXT("CarGuide voice listening interrupted=%d"), bInterruptedReading);
    GuideSpeechCommand(0, RecognizerId);
#endif
}

void UCarGuide::StopListening()
{
#if PLATFORM_ANDROID
    if (bListening)
    {
        bListening = false;
        GuideSpeechCommand(1, RecognizerId);
        CancelSpeechRequest();
        RecognizerId = 0;
        VoiceContext.Reset();
        VoiceLocalAnswer = FText::GetEmpty();
        Notice = LOCTEXT("ListenCancelled", "已取消语音输入。");
    }
#endif
}

void UCarGuide::NarrateModule(int32 Clip)
{
    if (!bOpen || Clip < 0) { return; }
    FString Json;
    TArray<TSharedPtr<FJsonValue>> Lines;
    if (!FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("CarConfigurator/GuideSpeech/Narration.json"))) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Lines) || !Lines.IsValidIndex(Clip)) { return; }
    StopListening();
    StopReading();
    if (Request)
    {
        Request->OnProcessRequestComplete().Unbind();
        Request->CancelRequest();
        Request.Reset();
    }
    NarrationClip = Clip;
    SubmittedQuestion = FText::GetEmpty();
    Present(FText::FromString(Lines[Clip]->AsString()), LOCTEXT("BuiltIn", "内置语音 · 零件讲解"), false);
}

void UCarGuide::DownloadSpeech(const FString& Url)
{
    SpeechRequest = FHttpModule::Get().CreateRequest();
    SpeechRequest->SetURL(Url);
    SpeechRequest->SetVerb(TEXT("GET"));
    SpeechRequest->SetTimeout(20.f);
    SpeechRequest->OnProcessRequestComplete().BindWeakLambda(this,
        [this](FHttpRequestPtr Done, FHttpResponsePtr Res, bool Ok)
        {
            if (SpeechRequest != Done) { return; }
            SpeechRequest.Reset();
            FWaveModInfo Info;
            if (Ok && Res && Res->GetResponseCode() == 200 && Res->GetContent().Num() <= 12000000 &&
                Info.ReadWaveInfo(Res->GetContent().GetData(), Res->GetContent().Num()) &&
                *Info.pChannels == 1 && *Info.pBitsPerSample == 16 && *Info.pFormatTag == 1)
            {
                PlaySpeech(TArray<uint8>(Info.SampleDataStart, Info.SampleDataSize), *Info.pSamplesPerSec);
                return;
            }
            Notice = LOCTEXT("CloudVoiceUnavailable", "语音暂不可用，可查看文字或重试朗读");
        });
    if (!SpeechRequest->ProcessRequest()) { CancelSpeechRequest(); }
}

void UCarGuide::ReadAnswer()
{
    if (!bOpen || !HasAnswer() || bListening)
    {
        return;
    }
    StopReading();
    const auto Body = MakeShared<FJsonObject>();
    if (NarrationClip != INDEX_NONE)
    {
        TArray<uint8> Audio;
        const FString File = FString::Printf(TEXT("CarConfigurator/GuideSpeech/%d.pcm"), NarrationClip);
        if (FFileHelper::LoadFileToArray(Audio, *(FPaths::ProjectContentDir() / File)))
        {
            UE_LOG(LogTemp, Display, TEXT("CarGuide built-in clip=%d bytes=%d"), NarrationClip, Audio.Num());
            PlaySpeech(Audio);
        }
        return;
    }
#if PLATFORM_ANDROID
    const FString Key = DeviceKey();
    if (Key.IsEmpty() || !bOnlineReply) { return; }
    SpeechRequest = FHttpModule::Get().CreateRequest();
    auto Input = MakeShared<FJsonObject>();
    Input->SetStringField(TEXT("text"), Answer.ToString());
    Input->SetStringField(TEXT("voice"), TEXT("Serena"));
    Input->SetStringField(TEXT("language_type"), TEXT("Chinese"));
    Body->SetStringField(TEXT("model"), TEXT("qwen3-tts-flash"));
    Body->SetObjectField(TEXT("input"), Input);
    SetCloudBody(SpeechRequest, TEXT("https://dashscope.aliyuncs.com/api/v1/services/aigc/multimodal-generation/generation"), Key, Body);
    SpeechRequest->SetTimeout(35.f);
    SpeechRequest->OnProcessRequestComplete().BindWeakLambda(this,
        [this](FHttpRequestPtr Done, FHttpResponsePtr Res, bool Ok)
        {
            if (SpeechRequest != Done) { return; }
            SpeechRequest.Reset();
            TSharedPtr<FJsonObject> Data;
            const TSharedPtr<FJsonObject> *Output, *Audio;
            FString Url;
            if (Ok && Res && Res->GetResponseCode() == 200 &&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Res->GetContentAsString()), Data) && Data &&
                Data->TryGetObjectField(TEXT("output"), Output) && (*Output)->TryGetObjectField(TEXT("audio"), Audio) &&
                (*Audio)->TryGetStringField(TEXT("url"), Url))
            {
                if (Url.StartsWith(TEXT("http://"))) { Url = TEXT("https://") + Url.Mid(7); }
                if (Url.StartsWith(TEXT("https://"))) { DownloadSpeech(Url); return; }
            }
            Notice = LOCTEXT("CloudVoiceUnavailable", "语音暂不可用，可查看文字或重试朗读");
        });
    if (!SpeechRequest->ProcessRequest()) { CancelSpeechRequest(); }
    return;
#endif
    Body->SetStringField(TEXT("text"), Answer.ToString().Left(240));
    FString Json;
    FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Json));
    SpeechRequest = VoiceRequest(TEXT("speak"), TEXT("application/json"));
    SpeechRequest->SetContentAsString(Json);
    SpeechRequest->OnProcessRequestComplete().BindWeakLambda(this,
        [this](FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSuccess)
        {
            if (SpeechRequest != Completed)
            {
                return;
            }
            SpeechRequest.Reset();
            if (bSuccess && Response && Response->GetResponseCode() == 200)
            {
                PlaySpeech(Response->GetContent());
            }
            else
            {
                UE_LOG(LogTemp, Display, TEXT("CarGuide speech playback unavailable"));
                const FText Unavailable = LOCTEXT("SpeechMissing", "电脑朗读未连接");
                if (!Notice.ToString().EndsWith(Unavailable.ToString()))
                {
                    Notice = FText::Format(LOCTEXT("SpeechStatus", "{0} · {1}"), Notice, Unavailable);
                }
            }
        });
    if (!SpeechRequest->ProcessRequest())
    {
        CancelSpeechRequest();
    }
}

void UCarGuide::PlaySpeech(const TArray<uint8>& Pcm, int32 Rate)
{
    if (Rate < 8000 || Rate > 96000) { return; }
    if (Pcm.IsEmpty() || Pcm.Num() % 2 || Pcm.Num() > Rate * 2 * 120)
    {
        return;
    }
    const float Duration = Pcm.Num() / (Rate * 2.0f);
    auto* Wave = NewObject<USoundWaveProcedural>(this);
    Wave->SetSampleRate(Rate);
    Wave->NumChannels = 1;
    Wave->Duration = Duration;
    Wave->QueueAudio(Pcm.GetData(), Pcm.Num());
    SpokenAudio = UGameplayStatics::SpawnSound2D(GetOuter(), Wave);
    UE_LOG(LogTemp, Display, TEXT("CarGuide speech playback playing=%d samples=%d"), SpokenAudio.IsValid(), Pcm.Num() / 2);
    if (UWorld* World = SpokenAudio.IsValid() ? SpokenAudio->GetWorld() : nullptr)
    {
        World->GetTimerManager().SetTimer(SpokenAudioTimer,
            FTimerDelegate::CreateWeakLambda(this, [this] { StopReading(); }), Duration + 0.2f, false);
    }
}

void UCarGuide::CancelSpeechRequest()
{
    if (SpeechRequest)
    {
        SpeechRequest->OnProcessRequestComplete().Unbind();
        SpeechRequest->CancelRequest();
        SpeechRequest.Reset();
    }
}

void UCarGuide::StopReading()
{
    if (!bListening)
    {
        CancelSpeechRequest();
    }
    if (UAudioComponent* Audio = SpokenAudio.Get())
    {
        if (UWorld* World = Audio->GetWorld())
        {
            World->GetTimerManager().ClearTimer(SpokenAudioTimer);
        }
        Audio->Stop();
        SpokenAudio.Reset();
    }
}

void UCarGuide::SpeechResult(int32 Id, int32 Event)
{
    if (Id != RecognizerId || !bListening)
    {
        return;
    }
    if (Event == 1)
    {
        UE_LOG(LogTemp, Display, TEXT("CarGuide speech microphone ready"));
        return;
    }
    RecognizerId = 0;
    bListening = false;
    VoiceContext.Reset();
    VoiceLocalAnswer = FText::GetEmpty();
    UE_LOG(LogTemp, Display, TEXT("CarGuide speech recognition event=%d"), Event);
    Notice = Event == 5 ? LOCTEXT("NoMicrophone", "需要麦克风权限才能说话。") :
        Event == 6 ? LOCTEXT("NoSpeech", "没有听到问题。点麦克风再试一次。") :
        LOCTEXT("SpeechRetry", "语音输入暂不可用，可以重试或手动输入。");
}

void UCarGuide::Transcribe(int32 Id, TArray<uint8> Pcm)
{
    if (!bListening || Id != RecognizerId)
    {
        return;
    }
    Notice = LOCTEXT("Transcribing", "正在识别语音…");
    UE_LOG(LogTemp, Display, TEXT("CarGuide speech captured bytes=%d"), Pcm.Num());
    SpeechRequest = VoiceRequest(TEXT("transcribe"), TEXT("application/octet-stream"));
#if PLATFORM_ANDROID
    const FString Key = DeviceKey();
    if (Key.IsEmpty())
    {
        CancelSpeechRequest(); SpeechResult(Id, 3); return;
    }
    TArray<uint8> Wav;
    SerializeWaveFile(Wav, Pcm.GetData(), Pcm.Num(), 1, 16000);
    auto Audio = MakeShared<FJsonObject>();
    Audio->SetStringField(TEXT("data"), TEXT("data:audio/wav;base64,") + FBase64::Encode(Wav));
    auto Block = MakeShared<FJsonObject>();
    Block->SetStringField(TEXT("type"), TEXT("input_audio"));
    Block->SetObjectField(TEXT("input_audio"), Audio);
    auto User = MakeShared<FJsonObject>();
    User->SetStringField(TEXT("role"), TEXT("user"));
    User->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Block)});
    auto Payload = MakeShared<FJsonObject>();
    Payload->SetStringField(TEXT("model"), TEXT("qwen3-asr-flash"));
    Payload->SetArrayField(TEXT("messages"), {MakeShared<FJsonValueObject>(User)});
    SetCloudBody(SpeechRequest, ChatUrl, Key, Payload);
    SpeechRequest->SetTimeout(30.f);
#else
    SpeechRequest->SetContent(MoveTemp(Pcm));
#endif
    SpeechRequest->OnProcessRequestComplete().BindWeakLambda(this,
        [this, Id, Context = MoveTemp(VoiceContext), LocalAnswer = MoveTemp(VoiceLocalAnswer)](
            FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSuccess)
        {
            if (SpeechRequest != Completed || RecognizerId != Id)
            {
                return;
            }
            SpeechRequest.Reset();
            RecognizerId = 0;
            bListening = false;
            TSharedPtr<FJsonObject> Result;
            if (bSuccess && Response && Response->GetResponseCode() == 200 && Response->GetContentLength() <= 8192 &&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Result) && Result)
            {
                FString Text = ChatText(Result);
                if (Text.IsEmpty()) { Result->TryGetStringField(TEXT("transcript"), Text); }
                if (!Text.TrimStartAndEnd().IsEmpty())
                {
                    UE_LOG(LogTemp, Display, TEXT("CarGuide speech auto-submit chars=%d"), Text.Len());
                    Ask(MoveTemp(Text), Context, LocalAnswer);
                    return;
                }
                Notice = LOCTEXT("NoTranscript", "没听清这段话，可以重试或输入问题。");
                UE_LOG(LogTemp, Display, TEXT("CarGuide speech no words"));
                return;
            }
            Notice = LOCTEXT("DictationOffline", "在线听写暂不可用，可以输入问题或选择零件收听。");
            UE_LOG(LogTemp, Display, TEXT("CarGuide speech transcribe unavailable"));
        });
    if (!SpeechRequest->ProcessRequest())
    {
        CancelSpeechRequest();
        SpeechResult(Id, 3);
    }
}

#if !UE_BUILD_SHIPPING
bool UCarGuide::SubmitVoiceTest(TArray<uint8> Pcm)
{
#if PLATFORM_ANDROID
    if (!bListening || SpeechRequest || Pcm.Num() < 1600 || Pcm.Num() > 400000 || Pcm.Num() % 2)
    {
        return false;
    }
    GuideSpeechCommand(1, RecognizerId);
    Transcribe(RecognizerId, MoveTemp(Pcm));
    return true;
#else
    return false;
#endif
}

void UCarGuide::LogState() const
{
    UE_LOG(LogTemp, Display, TEXT("CarGuide state open=%d busy=%d listening=%d answer=%d online=%d"),
        bOpen, IsBusy(), bListening, HasAnswer(), bOnlineReply);
}
#endif

#undef LOCTEXT_NAMESPACE

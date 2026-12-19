#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "Interfaces/IHttpRequest.h"
#include "UObject/Object.h"
#include "CarGuide.generated.h"

class UAudioComponent;

enum class ECarGuidePhase : uint8
{
    Idle, Listening, Transcribing, Thinking, PreparingSpeech, Speaking
};

UCLASS()
class UCarGuide final : public UObject
{
    GENERATED_BODY()

public:
    void Open();
    void Close();
    bool IsOpen() const { return bOpen; }
    bool IsBusy() const { return Request.IsValid() || bListening; }
    bool IsListening() const { return bListening; }
    bool HasAnswer() const { return !Answer.IsEmpty(); }
    ECarGuidePhase GetPhase() const;
    void Ask(FString Question, const FString& Context, const FText& LocalAnswer);
    void Listen(FString Context, FText LocalAnswer);
    void StopListening();
    void ReadAnswer();
    void NarrateModule(int32 Clip);
    void StopReading();
    void SpeechResult(int32 Id, int32 Event);
    void Transcribe(int32 Id, TArray<uint8> Pcm);
    FText GetAnswer() const { return Answer; }
    FText GetStatus() const { return Notice; }
    FText GetSubmittedQuestion() const { return SubmittedQuestion; }
    FText GetQuestion() const { return FText::FromString(Draft); }
    void SetQuestion(FString Value) { Draft = MoveTemp(Value); }
#if !UE_BUILD_SHIPPING
    void LogState() const;
    bool SubmitVoiceTest(TArray<uint8> Pcm);
#endif

private:
    void Complete(FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSucceeded, const FText& LocalAnswer);
    void Present(FText Text, FText Status, bool bOnline);
    void CancelSpeechRequest();
    void PlaySpeech(const TArray<uint8>& Pcm, int32 Rate = 16000);
    void DownloadSpeech(const FString& Url);
    int32 NarrationClip = INDEX_NONE;

    FHttpRequestPtr Request;
    FHttpRequestPtr SpeechRequest;
    TWeakObjectPtr<UAudioComponent> SpokenAudio;
    FTimerHandle SpokenAudioTimer;
    FString Draft;
    FString LastQuestion;
    FString LastAnswer;
    FString VoiceContext;
    FText VoiceLocalAnswer;
    FText SubmittedQuestion;
    FText Answer;
    FText Notice;
    int32 RecognizerId = 0;
    bool bOpen = false;
    bool bListening = false;
    bool bOnlineReply = false;
};

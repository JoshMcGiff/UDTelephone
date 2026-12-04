/*
 * LangApiSubsystem implementation.
 *
 * Layout of this file:
 *   - helpers:         small JSON read/write utilities (anonymous namespace = private to this file)
 *   - transport:       PostJson, the one place an HTTP request is made
 *   - JSON builders:   NPC / quest / beat -> the shapes in Docs/API_CONTRACT.md
 *   - endpoints:       the four public calls; each builds a request, sends it, parses the reply
 *   - offline:         mock versions of each endpoint
 *
 * Every endpoint follows the same pattern:
 *   1. Compute the mock result up front.
 *   2. If mock mode is on, deliver the mock result on a later tick and stop.
 *   3. Otherwise build the JSON body and PostJson it.
 *   4. On success parse the reply; on failure deliver the mock (if fallback is on) or report failure.
 */
#include "LangApiSubsystem.h"
#include "Character_NPC.h"
#include "QuestSubsystem.h"
#include "LearnerSubsystem.h"
#include "LangGameSettings.h"
#include "Async/Async.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace
{
	/** Runs a callback on the game thread on a later tick, so mock responses behave like real ones. */
	void Defer(TUniqueFunction<void()> Fn)
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(Fn));
	}

	/** Enum value -> lower-case name via Unreal reflection, e.g. ENPCTemperament::Stoic -> "stoic". */
	template <typename TEnum>
	FString EnumToApiString(TEnum Value)
	{
		return StaticEnum<TEnum>()->GetNameStringByValue(static_cast<int64>(Value)).ToLower();
	}

	TArray<TSharedPtr<FJsonValue>> StringsToJson(const TArray<FString>& Strings)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FString& S : Strings)
		{
			Out.Add(MakeShared<FJsonValueString>(S));
		}
		return Out;
	}

	TArray<FString> JsonToStrings(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		TArray<FString> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Json.IsValid() && Json->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				FString S;
				if (V.IsValid() && V->TryGetString(S))
				{
					Out.Add(S);
				}
			}
		}
		return Out;
	}

	FString GetString(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		FString Out;
		if (Json.IsValid())
		{
			Json->TryGetStringField(Field, Out);
		}
		return Out;
	}

	/** Optional "word_forms": [{ "word", "lemma", "pos", "form" }] -> FWordForm (see api_forms.py). Empty if absent. */
	TArray<FWordForm> ParseWordForms(const TSharedPtr<FJsonObject>& Json)
	{
		TArray<FWordForm> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Json.IsValid() && Json->TryGetArrayField(TEXT("word_forms"), Values))
		{
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (V.IsValid() && V->TryGetObject(Obj))
				{
					FWordForm& F = Out.AddDefaulted_GetRef();
					F.Word = GetString(*Obj, TEXT("word"));
					F.Lemma = GetString(*Obj, TEXT("lemma"));
					F.PartOfSpeech = GetString(*Obj, TEXT("pos"));
					F.Form = GetString(*Obj, TEXT("form"));
				}
			}
		}
		return Out;
	}

	EMeaningVerdict ParseVerdict(const FString& S)
	{
		if (S.Equals(TEXT("correct"), ESearchCase::IgnoreCase)) return EMeaningVerdict::Correct;
		if (S.Equals(TEXT("partial"), ESearchCase::IgnoreCase)) return EMeaningVerdict::Partial;
		return EMeaningVerdict::Incorrect;
	}

	/**
	 * Parses the /input/check response. Parsing is lenient: missing or malformed fields are simply left
	 * empty rather than failing the whole response (e.g. no "passed" field means bPassed stays false).
	 */
	FInputCheckResult ParseCheckResult(const TSharedPtr<FJsonObject>& Json)
	{
		FInputCheckResult R;
		Json->TryGetBoolField(TEXT("passed"), R.bPassed);

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Json->TryGetArrayField(TEXT("spelling"), Values))
		{
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (V.IsValid() && V->TryGetObject(Obj))
				{
					FSpellingIssue& Issue = R.Spelling.AddDefaulted_GetRef();
					Issue.Word = GetString(*Obj, TEXT("word"));
					Issue.Suggestion = GetString(*Obj, TEXT("suggestion"));
				}
			}
		}
		if (Json->TryGetArrayField(TEXT("rules"), Values))
		{
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (V.IsValid() && V->TryGetObject(Obj))
				{
					FGrammarRuleIssue& Issue = R.Rules.AddDefaulted_GetRef();
					Issue.RuleId = GetString(*Obj, TEXT("rule_id"));
					Issue.Message = GetString(*Obj, TEXT("message"));
					Issue.Excerpt = GetString(*Obj, TEXT("excerpt"));
				}
			}
		}
		for (const FString& Word : JsonToStrings(Json, TEXT("words")))
		{
			const FString Normalized = ULanguageLibrary::NormalizeWord(Word);
			if (!Normalized.IsEmpty())
			{
				R.Words.Add(Normalized);
			}
		}
		if (Json->TryGetArrayField(TEXT("meaning"), Values))
		{
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (V.IsValid() && V->TryGetObject(Obj))
				{
					FMeaningVerdict& Verdict = R.Meanings.AddDefaulted_GetRef();
					Verdict.Id = GetString(*Obj, TEXT("id"));
					Verdict.Verdict = ParseVerdict(GetString(*Obj, TEXT("verdict")));
					Verdict.Missing = JsonToStrings(*Obj, TEXT("missing"));
					Verdict.Conflict = GetString(*Obj, TEXT("conflict"));
				}
			}
		}
		return R;
	}

	/** Conversation lines from index First onwards -> [{ "speaker": "player"|"npc", "text": ... }]. */
	TArray<TSharedPtr<FJsonValue>> TurnsToJson(const TArray<FDialogueTurn>& Turns, int32 First = 0)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (int32 i = FMath::Max(0, First); i < Turns.Num(); ++i)
		{
			TSharedRef<FJsonObject> T = MakeShared<FJsonObject>();
			T->SetStringField(TEXT("speaker"), Turns[i].bFromPlayer ? TEXT("player") : TEXT("npc"));
			T->SetStringField(TEXT("text"), Turns[i].Text);
			Out.Add(MakeShared<FJsonValueObject>(T));
		}
		return Out;
	}

	/** Grammar results -> the "input_feedback" object sent to /dialogue/reply, so the NPC can react to mistakes. */
	TSharedRef<FJsonObject> IssuesToJson(const FInputCheckResult& Check)
	{
		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Spelling;
		for (const FSpellingIssue& I : Check.Spelling)
		{
			TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("word"), I.Word);
			O->SetStringField(TEXT("suggestion"), I.Suggestion);
			Spelling.Add(MakeShared<FJsonValueObject>(O));
		}
		TArray<TSharedPtr<FJsonValue>> Rules;
		for (const FGrammarRuleIssue& I : Check.Rules)
		{
			TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("rule_id"), I.RuleId);
			O->SetStringField(TEXT("message"), I.Message);
			O->SetStringField(TEXT("excerpt"), I.Excerpt);
			Rules.Add(MakeShared<FJsonValueObject>(O));
		}
		Out->SetBoolField(TEXT("passed"), Check.bPassed);
		Out->SetArrayField(TEXT("spelling"), Spelling);
		Out->SetArrayField(TEXT("rules"), Rules);
		return Out;
	}
}

// ---------------------------------------------------------------------------
// Settings / transport
// ---------------------------------------------------------------------------

void ULangApiSubsystem::RememberWordForms(const TArray<FWordForm>& Forms, ELearningLanguage Language) const
{
	if (Forms.IsEmpty())
	{
		return;
	}
	if (ULearnerSubsystem* Learner = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULearnerSubsystem>() : nullptr)
	{
		Learner->RememberWordForms(Forms, Language);
	}
}

bool ULangApiSubsystem::UseMock()
{
	return ULangGameSettings::Get()->bUseMockApi;
}

bool ULangApiSubsystem::FallbackOnError()
{
	return ULangGameSettings::Get()->bFallbackToMockOnError;
}

void ULangApiSubsystem::PostJson(const FString& Path, const TSharedRef<FJsonObject>& Body, TFunction<void(TSharedPtr<FJsonObject>)> OnDone)
{
	const ULangGameSettings* Settings = ULangGameSettings::Get();

	FString BodyString;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&BodyString);
	FJsonSerializer::Serialize(Body, Writer);

	FString Url = Settings->ApiBaseUrl;
	Url.RemoveFromEnd(TEXT("/"));
	Url += Path;

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetContentAsString(BodyString);
	Request->SetTimeout(Settings->RequestTimeoutSeconds);

	// Unreal's HTTP module runs the request in the background and calls this lambda on the game thread
	// when it finishes. The checks go from "did we reach the server" to "did it send usable JSON".
	// The request object keeps itself alive until then, so nothing here needs to hold on to it.
	Request->OnProcessRequestComplete().BindLambda(
		[Url, OnDone](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			if (!bConnected || !Response.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[API] %s: could not connect."), *Url);
				OnDone(nullptr);
				return;
			}
			if (!EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				UE_LOG(LogTemp, Warning, TEXT("[API] %s: HTTP %d %s"), *Url, Response->GetResponseCode(), *Response->GetContentAsString().Left(500));
				OnDone(nullptr);
				return;
			}
			TSharedPtr<FJsonObject> Json;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
			if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[API] %s: response was not a JSON object."), *Url);
				OnDone(nullptr);
				return;
			}
			OnDone(Json);
		});
	Request->ProcessRequest();
}

// ---------------------------------------------------------------------------
// JSON builders
// ---------------------------------------------------------------------------

TSharedRef<FJsonObject> ULangApiSubsystem::NpcToJson(const ACharacter_NPC* NPC)
{
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetStringField(TEXT("id"), NPC->GetNPCId());
	O->SetStringField(TEXT("name"), NPC->DisplayName);
	O->SetNumberField(TEXT("age"), NPC->Age);
	O->SetStringField(TEXT("gender"), NPC->Gender);
	O->SetStringField(TEXT("occupation"), NPC->Occupation);
	O->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(NPC->Language));
	O->SetStringField(TEXT("formality"), EnumToApiString(NPC->Formality));
	O->SetStringField(TEXT("language_difficulty"), EnumToApiString(NPC->LanguageDifficulty));
	O->SetStringField(TEXT("temperament"), EnumToApiString(NPC->Temperament));
	O->SetStringField(TEXT("mood"), EnumToApiString(NPC->Mood));
	O->SetStringField(TEXT("disposition"), EnumToApiString(NPC->Disposition));
	O->SetNumberField(TEXT("disposition_score"), FMath::RoundToInt(NPC->DispositionScore));
	O->SetStringField(TEXT("verbal_tics"), NPC->VerbalTics);

	TArray<TSharedPtr<FJsonValue>> Topics;
	for (const FNPCTopic& Topic : NPC->KnownTopics)
	{
		if (Topic.Topic.IsEmpty()) continue;
		TSharedRef<FJsonObject> T = MakeShared<FJsonObject>();
		T->SetStringField(TEXT("topic"), Topic.Topic);
		T->SetStringField(TEXT("facts"), Topic.Answer);
		Topics.Add(MakeShared<FJsonValueObject>(T));
	}
	O->SetArrayField(TEXT("known_topics"), Topics);
	return O;
}

TSharedRef<FJsonObject> ULangApiSubsystem::QuestToJson(const FNPCQuest& Quest)
{
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetNumberField(TEXT("id"), Quest.QuestId);
	O->SetStringField(TEXT("giver_id"), Quest.GiverId);
	O->SetStringField(TEXT("giver_name"), Quest.GiverName);
	O->SetStringField(TEXT("target_id"), Quest.TargetId);
	O->SetStringField(TEXT("target_name"), Quest.TargetName);
	O->SetStringField(TEXT("topic"), Quest.Topic.Topic);
	O->SetStringField(TEXT("ask_meaning"), Quest.AskMeaning);
	O->SetStringField(TEXT("answer_facts"), Quest.Topic.Answer);
	O->SetArrayField(TEXT("key_facts"), StringsToJson(Quest.Topic.AnswerKeywords));
	O->SetArrayField(TEXT("ask_keywords"), StringsToJson(Quest.Topic.AskKeywords));
	if (!Quest.FrameJson.IsEmpty())
	{
		TSharedPtr<FJsonObject> Frame;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Quest.FrameJson);
		if (FJsonSerializer::Deserialize(Reader, Frame) && Frame.IsValid())
		{
			O->SetObjectField(TEXT("frame"), Frame); // the quest's fixed key information, as /quest/generate made it
		}
	}
	O->SetStringField(TEXT("state"), EnumToApiString(Quest.State));
	return O;
}

FString ULangApiSubsystem::BeatToString(ENPCDialogueBeat Beat)
{
	switch (Beat)
	{
	case ENPCDialogueBeat::Greeting:       return TEXT("greeting");
	case ENPCDialogueBeat::SmallTalk:      return TEXT("small_talk");
	case ENPCDialogueBeat::OfferQuest:     return TEXT("offer_quest");
	case ENPCDialogueBeat::QuestReminder:  return TEXT("quest_reminder");
	case ENPCDialogueBeat::AwaitReport:    return TEXT("await_report");
	case ENPCDialogueBeat::ShareAnswer:    return TEXT("share_answer");
	case ENPCDialogueBeat::WithholdAnswer: return TEXT("withhold_answer");
	case ENPCDialogueBeat::ReportAccepted: return TEXT("report_accepted");
	case ENPCDialogueBeat::ReportPartial:  return TEXT("report_partial");
	case ENPCDialogueBeat::ReportRejected: return TEXT("report_rejected");
	case ENPCDialogueBeat::CorrectMistake: return TEXT("correct_mistake");
	case ENPCDialogueBeat::WrongQuestion:  return TEXT("wrong_question");
	}
	return TEXT("small_talk");
}

// ---------------------------------------------------------------------------
// Endpoints
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------

TArray<FString> ULangApiSubsystem::GetKnownNames() const
{
	// Small words inside names and their fun titles ("Seán na Fidle", "Lukas der Pünktliche", "Greta aux Abeilles"):
	// ordinary vocabulary, so they're not treated as names.
	static const TSet<FString> Particles = { TEXT("ní"), TEXT("nic"), TEXT("ó"), TEXT("ua"), TEXT("uí"), TEXT("mac"), TEXT("mic"),
		TEXT("mhic"), TEXT("bean"), TEXT("de"), TEXT("da"), TEXT("del"), TEXT("la"), TEXT("le"), TEXT("van"), TEXT("von"), TEXT("y"),
		TEXT("an"), TEXT("na"), TEXT("the"), TEXT("of"), TEXT("der"), TEXT("die"), TEXT("das"), TEXT("el"), TEXT("las"), TEXT("los"),
		TEXT("les"), TEXT("des"), TEXT("du"), TEXT("aux") };
	TArray<FString> Out;
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World)
	{
		return Out;
	}
	for (TActorIterator<ACharacter_NPC> It(World); It; ++It)
	{
		// Only the real name, not a fun title's words ("Lukas", not "Pünktliche"): see ACharacter_NPC::GetNameParts.
		for (const FString& Part : It->GetNameParts())
		{
			if (Part.Len() > 1 && !Particles.Contains(Part.ToLower()))
			{
				Out.AddUnique(Part);
			}
		}
	}
	return Out;
}

FString ULangApiSubsystem::RestoreNameCase(const FString& Text, ELearningLanguage Language) const
{
	if (Language == ELearningLanguage::English || Text.IsEmpty())
	{
		return Text;
	}
	TMap<FString, FString> ByLower; // "aoife" -> "Aoife"
	for (const FString& Name : GetKnownNames())
	{
		if (Name.Len() >= 3)
		{
			ByLower.Add(Name.ToLower(), Name);
		}
	}
	if (ByLower.IsEmpty())
	{
		return Text;
	}

	FString Out = Text;
	int32 i = 0;
	while (i < Out.Len())
	{
		if (!FChar::IsAlpha(Out[i]))
		{
			++i;
			continue;
		}
		int32 End = i;
		while (End < Out.Len() && FChar::IsAlpha(Out[End])) ++End;
		const FString Word = Out.Mid(i, End - i);
		if (const FString* Proper = ByLower.Find(Word.ToLower()))
		{
			if (!Word.Equals(*Proper, ESearchCase::CaseSensitive) && Word == Word.ToLower())
			{
				Out = Out.Left(i) + *Proper + Out.Mid(End); // Same length: only the case changes.
			}
		}
		i = End;
	}
	return Out;
}

void ULangApiSubsystem::GenerateQuest(ACharacter_NPC* Giver, const TArray<ACharacter_NPC*>& Candidates,
	const TArray<FNPCQuest>& Completed, ELearningLanguage Language, FQuestCallback Callback)
{
	// Computed up front so it can be used as a fallback without touching actors later.
	FGeneratedQuest Mock = MockGenerateQuest(Giver, Candidates, Completed);
	if (UseMock())
	{
		Defer([Callback, Mock]() { Callback(Mock); });
		return;
	}

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(Language));
	Body->SetObjectField(TEXT("giver"), NpcToJson(Giver));

	TArray<TSharedPtr<FJsonValue>> CandidateJson;
	for (const ACharacter_NPC* NPC : Candidates)
	{
		CandidateJson.Add(MakeShared<FJsonValueObject>(NpcToJson(NPC)));
	}
	Body->SetArrayField(TEXT("candidates"), CandidateJson);

	TArray<TSharedPtr<FJsonValue>> CompletedJson;
	for (const FNPCQuest& Q : Completed)
	{
		TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
		C->SetStringField(TEXT("target_id"), Q.TargetId);
		C->SetStringField(TEXT("topic"), Q.Topic.Topic);
		CompletedJson.Add(MakeShared<FJsonValueObject>(C));
	}
	Body->SetArrayField(TEXT("completed"), CompletedJson);
	Body->SetArrayField(TEXT("names"), StringsToJson(GetKnownNames()));

	PostJson(TEXT("/quest/generate"), Body, [Callback, Mock](TSharedPtr<FJsonObject> Json)
	{
		if (!Json.IsValid())
		{
			Callback(FallbackOnError() ? Mock : FGeneratedQuest());
			return;
		}
		FGeneratedQuest Out;
		Out.TargetId = GetString(Json, TEXT("target_id"));
		Out.bHasQuest = !Out.TargetId.IsEmpty();
		Out.Topic = GetString(Json, TEXT("topic"));
		Out.AskMeaning = GetString(Json, TEXT("ask_meaning"));
		Out.AnswerFacts = GetString(Json, TEXT("answer_facts"));
		Out.KeyFacts = JsonToStrings(Json, TEXT("key_facts"));
		Out.AskKeywords = JsonToStrings(Json, TEXT("ask_keywords"));
		Out.Objective = GetString(Json, TEXT("objective"));
		const TSharedPtr<FJsonObject>* Frame = nullptr;
		if (Json->TryGetObjectField(TEXT("frame"), Frame) && Frame && Frame->IsValid())
		{
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out.FrameJson);
			FJsonSerializer::Serialize(Frame->ToSharedRef(), Writer);
		}
		Callback(Out);
	});
}

// The mock behaves differently depending on why it's being used:
//   - mock mode:        the sentence counts as passing, so the word bank can be tested offline.
//   - fallback (error): the sentence counts as NOT passing, so no points are given for unchecked text.
// In both cases meaning is judged by keyword matching against FExpectedMeaning::FallbackKeywords.
void ULangApiSubsystem::CheckInput(ELearningLanguage Language, const FString& Text,
	const TArray<FExpectedMeaning>& Expected, FCheckCallback Callback)
{
	if (UseMock())
	{
		// Mock mode: nothing to check spelling against, so treat sentences as correct.
		FInputCheckResult Mock = MockCheckInput(Text, Expected, true);
		Defer([Callback, Mock]() { Callback(true, Mock); });
		return;
	}
	// Fallback never awards word points: the sentence wasn't actually checked.
	FInputCheckResult Fallback = MockCheckInput(Text, Expected, false);

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(Language));
	Body->SetStringField(TEXT("text"), Text);
	TArray<TSharedPtr<FJsonValue>> ExpectedJson;
	for (const FExpectedMeaning& E : Expected)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("id"), E.Id);
		O->SetStringField(TEXT("meaning"), E.Meaning);
		if (!E.Facts.IsEmpty())
		{
			O->SetStringField(TEXT("facts"), E.Facts);
			O->SetStringField(TEXT("target_name"), E.TargetName);
			O->SetStringField(TEXT("target_gender"), E.TargetGender);
		}
		if (!E.Question.IsEmpty())
		{
			O->SetStringField(TEXT("question"), E.Question);
		}
		// The quest's own words (as shown to the player): the API matches them mutation-aware, flags misspellings of
		// them, and tells the judge what they mean, so a shaky translation of the sentence can't change the topic.
		if (E.FallbackKeywords.Num() > 0)
		{
			O->SetArrayField(TEXT("keywords"), StringsToJson(E.FallbackKeywords));
		}
		ExpectedJson.Add(MakeShared<FJsonValueObject>(O));
	}
	Body->SetArrayField(TEXT("expected"), ExpectedJson);
	Body->SetArrayField(TEXT("names"), StringsToJson(GetKnownNames()));

	TWeakObjectPtr<ULangApiSubsystem> WeakThis(this);
	PostJson(TEXT("/input/check"), Body, [WeakThis, Language, Callback, Fallback](TSharedPtr<FJsonObject> Json)
	{
		if (!Json.IsValid())
		{
			if (FallbackOnError()) Callback(true, Fallback);
			else Callback(false, FInputCheckResult());
			return;
		}
		// Lemmas / verb forms first, so the word bank files the player's words under them when the callback registers them.
		if (ULangApiSubsystem* Self = WeakThis.Get()) Self->RememberWordForms(ParseWordForms(Json), Language);
		Callback(true, ParseCheckResult(Json));
	});
}

// Sends everything the API needs to write one line in character: the NPC's persona, the beat the game
// chose, the quest (if any), what the player just said, any missing facts (for report_partial), the
// recent conversation, and the grammar check (so the NPC can react to mistakes if it wants).
// An empty "reply" counts as a failure.
void ULangApiSubsystem::GenerateReply(const FDialogueRequest& Request, FReplyCallback Callback)
{
	FString Mock = MockReply(Request);
	if (UseMock() || !Request.NPC)
	{
		// No API tokenization offline: the widget falls back to splitting the line on spaces.
		Defer([Callback, Mock]() { Callback(true, Mock, TArray<FString>(), TMap<FString, FString>(), TMap<FString, FString>(), FString()); });
		return;
	}

	const ACharacter_NPC* NPC = Request.NPC;
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(NPC->Language));
	Body->SetObjectField(TEXT("npc"), NpcToJson(NPC));
	Body->SetStringField(TEXT("beat"), BeatToString(Request.Beat));
	if (Request.Quest.IsSet())
	{
		Body->SetObjectField(TEXT("quest"), QuestToJson(Request.Quest.GetValue()));
	}
	else
	{
		Body->SetField(TEXT("quest"), MakeShared<FJsonValueNull>());
	}
	Body->SetStringField(TEXT("player_message"), Request.PlayerMessage);
	Body->SetArrayField(TEXT("missing_facts"), StringsToJson(Request.MissingFacts));
	Body->SetArrayField(TEXT("names"), StringsToJson(GetKnownNames()));

	// Only the most recent lines are sent (the NPC stores many more); the summary covers older ones.
	const TArray<FDialogueTurn>& All = NPC->ConversationHistory;
	const int32 First = FMath::Max(0, All.Num() - ULangGameSettings::Get()->HistoryLinesSentToApi);
	Body->SetArrayField(TEXT("history"), TurnsToJson(All, First));
	Body->SetStringField(TEXT("memory_summary"), NPC->MemorySummary);

	if (Request.InputFeedback.IsSet())
	{
		Body->SetObjectField(TEXT("input_feedback"), IssuesToJson(Request.InputFeedback.GetValue()));
	}

	// The body-language reactions the NPC can play. The API may return one as "emotion" to match the
	// line it wrote; if it doesn't, the game picks one from the beat (ACharacter_NPC::ChooseEmote).
	TArray<FString> Emotions;
	const UEnum* EmoteEnum = StaticEnum<ECharacterEmote>();
	for (int32 i = 0; i < EmoteEnum->NumEnums() - 1; ++i)
	{
		Emotions.Add(ACharacter_NPC::EmoteToApiName(static_cast<ECharacterEmote>(EmoteEnum->GetValueByIndex(i))));
	}
	Body->SetArrayField(TEXT("emotions"), StringsToJson(Emotions));

	TWeakObjectPtr<ULangApiSubsystem> WeakThis(this);
	const ELearningLanguage Language = NPC->Language;
	PostJson(TEXT("/dialogue/reply"), Body, [WeakThis, Language, Callback, Mock](TSharedPtr<FJsonObject> Json)
	{
		const FString Reply = GetString(Json, TEXT("reply"));
		if (!Reply.IsEmpty())
		{
			// Lemmas / verb forms of the reply's words, so they're filed under their dictionary form when seen / tapped.
			if (ULangApiSubsystem* Self = WeakThis.Get()) Self->RememberWordForms(ParseWordForms(Json), Language);
			// Optional: the reply's words as tokenized by the API (proper names left out).
			TArray<FString> Words;
			for (const FString& W : JsonToStrings(Json, TEXT("words")))
			{
				const FString Normalized = ULanguageLibrary::NormalizeWord(W);
				if (!Normalized.IsEmpty()) Words.AddUnique(Normalized);
			}
			// Optional extension: "word_forms": [{"word", "lemma", "pos", "form", "gender"}, ...]. Part of speech and gender
			// colour the words on screen.
			TMap<FString, FString> WordPos;
			TMap<FString, FString> WordGender;
			const TArray<TSharedPtr<FJsonValue>>* Forms = nullptr;
			if (Json->TryGetArrayField(TEXT("word_forms"), Forms))
			{
				for (const TSharedPtr<FJsonValue>& Value : *Forms)
				{
					const TSharedPtr<FJsonObject>* Form = nullptr;
					if (Value.IsValid() && Value->TryGetObject(Form))
					{
						const FString W = ULanguageLibrary::NormalizeWord(GetString(*Form, TEXT("word")));
						const FString Pos = GetString(*Form, TEXT("pos")).ToLower();
						if (!W.IsEmpty() && !Pos.IsEmpty()) WordPos.Add(W, Pos);
						const FString Gender = GetString(*Form, TEXT("gender")).ToLower();
						if (!W.IsEmpty() && !Gender.IsEmpty()) WordGender.Add(W, Gender);
					}
				}
			}
			// Optional: which emote fits the line ("overjoyed", "head_shake", ...).
			Callback(true, Reply, Words, WordPos, WordGender, GetString(Json, TEXT("emotion")));
		}
		else if (FallbackOnError())
		{
			Callback(true, Mock, TArray<FString>(), TMap<FString, FString>(), TMap<FString, FString>(), FString());
		}
		else
		{
			Callback(false, FString(), TArray<FString>(), TMap<FString, FString>(), TMap<FString, FString>(), FString());
		}
	});
}

void ULangApiSubsystem::GenerateQuestLines(const FNPCQuest& Quest, const ACharacter_NPC* Giver, FQuestLinesCallback Callback)
{
	if (UseMock() || !Giver)
	{
		Defer([Callback]() { Callback(false, TMap<ENPCDialogueBeat, FApiLine>()); });
		return;
	}
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(Giver->Language));
	Body->SetObjectField(TEXT("npc"), NpcToJson(Giver));
	Body->SetObjectField(TEXT("quest"), QuestToJson(Quest));
	Body->SetArrayField(TEXT("names"), StringsToJson(GetKnownNames()));

	TWeakObjectPtr<ULangApiSubsystem> WeakThis(this);
	const ELearningLanguage Language = Giver->Language;
	PostJson(TEXT("/quest/lines"), Body, [WeakThis, Language, Callback](TSharedPtr<FJsonObject> Json)
	{
		TMap<ENPCDialogueBeat, FApiLine> Lines;
		const TSharedPtr<FJsonObject>* LinesJson = nullptr;
		if (!Json.IsValid() || !Json->TryGetObjectField(TEXT("lines"), LinesJson) || !LinesJson || !LinesJson->IsValid())
		{
			Callback(false, Lines);
			return;
		}
		const UEnum* BeatEnum = StaticEnum<ENPCDialogueBeat>();
		for (int32 i = 0; i < BeatEnum->NumEnums() - 1; ++i)
		{
			const ENPCDialogueBeat Beat = static_cast<ENPCDialogueBeat>(BeatEnum->GetValueByIndex(i));
			const TSharedPtr<FJsonObject>* LineJson = nullptr;
			if (!(*LinesJson)->TryGetObjectField(BeatToString(Beat), LineJson) || !LineJson || !LineJson->IsValid())
			{
				continue;
			}
			FApiLine Line;
			Line.Reply = GetString(*LineJson, TEXT("reply"));
			if (Line.Reply.IsEmpty())
			{
				continue;
			}
			if (ULangApiSubsystem* Self = WeakThis.Get()) Self->RememberWordForms(ParseWordForms(*LineJson), Language);
			for (const FString& W : JsonToStrings(*LineJson, TEXT("words")))
			{
				const FString Normalized = ULanguageLibrary::NormalizeWord(W);
				if (!Normalized.IsEmpty()) Line.Words.AddUnique(Normalized);
			}
			const TArray<TSharedPtr<FJsonValue>>* Forms = nullptr;
			if ((*LineJson)->TryGetArrayField(TEXT("word_forms"), Forms))
			{
				for (const TSharedPtr<FJsonValue>& Value : *Forms)
				{
					const TSharedPtr<FJsonObject>* Form = nullptr;
					if (Value.IsValid() && Value->TryGetObject(Form))
					{
						const FString W = ULanguageLibrary::NormalizeWord(GetString(*Form, TEXT("word")));
						const FString Pos = GetString(*Form, TEXT("pos")).ToLower();
						if (!W.IsEmpty() && !Pos.IsEmpty()) Line.WordPos.Add(W, Pos);
						const FString Gender = GetString(*Form, TEXT("gender")).ToLower();
						if (!W.IsEmpty() && !Gender.IsEmpty()) Line.WordGender.Add(W, Gender);
					}
				}
			}
			Lines.Add(Beat, MoveTemp(Line));
		}
		Callback(Lines.Num() > 0, Lines);
	});
}

/** One /words/info answer (or one entry of /words/line) -> FWordInfo. */
static FWordInfo WordInfoFromJson(const TSharedPtr<FJsonObject>& Json, const FString& Word)
{
	FWordInfo Info;
	Info.Word = GetString(Json, TEXT("word"));
	if (Info.Word.IsEmpty()) Info.Word = Word;
	Info.Lemma = GetString(Json, TEXT("lemma"));
	Info.PartOfSpeech = GetString(Json, TEXT("part_of_speech"));
	Info.Translation = GetString(Json, TEXT("translation"));
	Info.Gender = GetString(Json, TEXT("gender"));
	Info.Notes = GetString(Json, TEXT("notes"));
	Json->TryGetBoolField(TEXT("is_word"), Info.bIsWord); // Optional; stays true if absent.
	return Info;
}

void ULangApiSubsystem::GetLineWordsInfo(ELearningLanguage Language, const TArray<FString>& Words, const FString& Context, FLineWordsCallback Callback)
{
	if (UseMock() || Words.Num() == 0)
	{
		Defer([Callback]() { Callback(false, TArray<FWordInfo>()); }); // Offline: taps look words up one by one (mock) as before.
		return;
	}
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(Language));
	Body->SetArrayField(TEXT("words"), StringsToJson(Words));
	Body->SetStringField(TEXT("context"), Context);
	PostJson(TEXT("/words/line"), Body, [Callback](TSharedPtr<FJsonObject> Json)
	{
		TArray<FWordInfo> Infos;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Json.IsValid() || !Json->TryGetArrayField(TEXT("words"), Values))
		{
			Callback(false, Infos);
			return;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Item = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Item) && Item && Item->IsValid())
			{
				FWordInfo Info = WordInfoFromJson(*Item, FString());
				if (!Info.Word.IsEmpty()) Infos.Add(MoveTemp(Info));
			}
		}
		Callback(true, Infos);
	});
}

void ULangApiSubsystem::GetWordInfo(ELearningLanguage Language, const FString& Word, const FString& Context, FWordInfoCallback Callback)
{
	FWordInfo Mock = MockWordInfo(Word);
	if (UseMock())
	{
		Defer([Callback, Mock]() { Callback(true, Mock); });
		return;
	}

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(Language));
	Body->SetStringField(TEXT("word"), Word);
	Body->SetStringField(TEXT("context"), Context);

	PostJson(TEXT("/words/info"), Body, [Callback, Mock, Word](TSharedPtr<FJsonObject> Json)
	{
		if (!Json.IsValid())
		{
			// Don't cache placeholder info as if it were real.
			Callback(false, Mock);
			return;
		}
		Callback(true, WordInfoFromJson(Json, Word));
	});
}

void ULangApiSubsystem::SummarizeMemory(const ACharacter_NPC* NPC, const FString& PreviousSummary,
	const TArray<FDialogueTurn>& NewLines, FSummaryCallback Callback)
{
	if (UseMock() || !NPC)
	{
		// No model to summarize with offline: keep the summary as it is (and count the lines as handled).
		Defer([Callback, PreviousSummary]() { Callback(true, PreviousSummary); });
		return;
	}

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("language"), ULanguageLibrary::GetLanguageCode(NPC->Language));
	Body->SetObjectField(TEXT("npc"), NpcToJson(NPC));
	Body->SetStringField(TEXT("previous_summary"), PreviousSummary);
	Body->SetArrayField(TEXT("new_lines"), TurnsToJson(NewLines));

	PostJson(TEXT("/memory/summarize"), Body, [Callback](TSharedPtr<FJsonObject> Json)
	{
		const FString Summary = GetString(Json, TEXT("summary"));
		// On failure the lines stay "unsummarized" and are retried next time, so no fallback is needed.
		Callback(!Summary.IsEmpty(), Summary);
	});
}

// ---------------------------------------------------------------------------
// Offline responses
// ---------------------------------------------------------------------------

// Offline quest generation: collect every (candidate NPC, topic) pair that has both a Topic and an
// Answer filled in and hasn't been completed for this giver, then pick one at random.
FGeneratedQuest ULangApiSubsystem::MockGenerateQuest(const ACharacter_NPC* Giver, const TArray<ACharacter_NPC*>& Candidates, const TArray<FNPCQuest>& Completed)
{
	struct FPick { const ACharacter_NPC* NPC; const FNPCTopic* Topic; };
	TArray<FPick> Picks;

	for (const ACharacter_NPC* NPC : Candidates)
	{
		for (const FNPCTopic& Topic : NPC->KnownTopics)
		{
			if (Topic.Topic.IsEmpty() || Topic.Answer.IsEmpty())
			{
				UE_LOG(LogTemp, Warning, TEXT("[Quest] %s: topic '%s' skipped (Topic or Answer is empty)."), *NPC->DisplayName, *Topic.Topic);
				continue;
			}
			const bool bDone = Completed.ContainsByPredicate([NPC, &Topic](const FNPCQuest& Q)
			{
				return Q.TargetId == NPC->GetNPCId() && Q.Topic.Topic.Equals(Topic.Topic, ESearchCase::IgnoreCase);
			});
			if (!bDone)
			{
				Picks.Add({ NPC, &Topic });
			}
		}
	}

	FGeneratedQuest Out;
	if (Picks.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Quest] Offline: no unasked KnownTopics on other NPCs for %s."), Giver ? *Giver->DisplayName : TEXT("?"));
		return Out;
	}

	const FPick& Pick = Picks[FMath::RandRange(0, Picks.Num() - 1)];
	Out.bHasQuest = true;
	Out.TargetId = Pick.NPC->GetNPCId();
	Out.Topic = Pick.Topic->Topic;
	Out.AskMeaning = FString::Printf(TEXT("Ask %s about %s."), *Pick.NPC->DisplayName, *Pick.Topic->Topic);
	Out.AnswerFacts = Pick.Topic->Answer;
	Out.KeyFacts = Pick.Topic->AnswerKeywords;
	Out.AskKeywords = Pick.Topic->AskKeywords;
	return Out;
}

FInputCheckResult ULangApiSubsystem::MockCheckInput(const FString& Text, const TArray<FExpectedMeaning>& Expected, bool bAssumePassed)
{
	FInputCheckResult R;
	R.bOffline = true;
	R.bPassed = bAssumePassed;
	R.Words = ULanguageLibrary::TokenizeWords(Text);
	for (const FExpectedMeaning& E : Expected)
	{
		FMeaningVerdict& V = R.Meanings.AddDefaulted_GetRef();
		V.Id = E.Id;
		V.Verdict = UQuestSubsystem::MessageContainsPhrases(Text, E.FallbackKeywords, E.bRequireAllKeywords)
			? EMeaningVerdict::Correct
			: EMeaningVerdict::Incorrect;
	}
	return R;
}

// Offline reply: the NPC's scripted line for the beat, with {Giver}/{Target}/{Topic} filled in.
// ShareAnswer returns the topic's Answer text word for word.
FString ULangApiSubsystem::MockReply(const FDialogueRequest& Request)
{
	if (!Request.NPC)
	{
		return FString();
	}
	const FNPCDialogueLines& Lines = Request.NPC->DialogueLines;
	const FNPCQuest Quest = Request.Quest.Get(FNPCQuest());

	switch (Request.Beat)
	{
	case ENPCDialogueBeat::Greeting:       return Lines.Greeting;
	case ENPCDialogueBeat::SmallTalk:      return Lines.Fallback;
	case ENPCDialogueBeat::OfferQuest:     return ACharacter_NPC::FormatQuestLine(Lines.OfferQuest, Quest);
	case ENPCDialogueBeat::QuestReminder:  return ACharacter_NPC::FormatQuestLine(Lines.QuestReminder, Quest);
	case ENPCDialogueBeat::AwaitReport:    return ACharacter_NPC::FormatQuestLine(Lines.AwaitingReport, Quest);
	case ENPCDialogueBeat::ShareAnswer:    return Quest.Topic.Answer;
	case ENPCDialogueBeat::WithholdAnswer: return ACharacter_NPC::FormatQuestLine(Lines.WithholdAnswer, Quest);
	case ENPCDialogueBeat::ReportAccepted: return ACharacter_NPC::FormatQuestLine(Lines.QuestComplete, Quest);
	case ENPCDialogueBeat::ReportPartial:  return ACharacter_NPC::FormatQuestLine(Lines.ReportPartial, Quest);
	case ENPCDialogueBeat::ReportRejected: return ACharacter_NPC::FormatQuestLine(Lines.WrongReport, Quest);
	case ENPCDialogueBeat::CorrectMistake: return Lines.Fallback; // Offline sentences are never blocked; here for completeness.
	case ENPCDialogueBeat::WrongQuestion:  return Lines.Fallback;
	}
	return Lines.Fallback;
}

FWordInfo ULangApiSubsystem::MockWordInfo(const FString& Word)
{
	FWordInfo Info;
	Info.Word = Word;
	Info.Notes = TEXT("Word info needs the API (offline mode).");
	return Info;
}

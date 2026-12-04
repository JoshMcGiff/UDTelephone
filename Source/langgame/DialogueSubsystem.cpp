/*
 * DialogueSubsystem implementation. See DialogueSubsystem.h for the CHECK -> DECIDE -> SPEAK overview.
 *
 * A note on the lambdas: every API call returns later, possibly after the player closed the dialogue
 * or the level unloaded. So callbacks capture TWeakObjectPtr (not raw pointers) and check .Get()
 * before touching anything. If the object is gone, the callback quietly does nothing.
 */
#include "DialogueSubsystem.h"
#include "Character_NPC.h"
#include "CharacterAppearanceComponent.h"
#include "LangApiSubsystem.h"
#include "QuestSubsystem.h"
#include "LearnerSubsystem.h"
#include "LangSaveSubsystem.h"
#include "LangGameSettings.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

ULangApiSubsystem* UDialogueSubsystem::GetApi() const
{
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<ULangApiSubsystem>() : nullptr;
}

UQuestSubsystem* UDialogueSubsystem::GetQuests() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UQuestSubsystem>() : nullptr;
}

ULearnerSubsystem* UDialogueSubsystem::GetLearner() const
{
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr;
}

// ---------------------------------------------------------------------------
// Opening line
// ---------------------------------------------------------------------------

// The opening line needs no CHECK step (the player hasn't said anything yet), so it goes straight
// to DECIDE -> SPEAK. Only one API call is made, unless a new quest has to be generated first.
void UDialogueSubsystem::OpenConversation(ACharacter_NPC* NPC, FOpeningCallback OnLine)
{
	UQuestSubsystem* Quests = GetQuests();
	if (!NPC || !Quests)
	{
		OnLine(FString(), INDEX_NONE, FString());
		return;
	}

	TWeakObjectPtr<UDialogueSubsystem> WeakThis(this);
	TWeakObjectPtr<ACharacter_NPC> WeakNPC(NPC);

	// Builds the callback for Speak(): once the line arrives, record it in the journal log of the quest it
	// belongs to (if any), then pass the line and that quest's ID to the widget.
	auto Deliver = [WeakThis, WeakNPC, OnLine](const TOptional<FNPCQuest>& BeatQuest, ENPCDialogueBeat Beat)
	{
		const FString QuestUpdate = DescribeQuestUpdate(Beat, BeatQuest);
		return [WeakThis, WeakNPC, OnLine, BeatQuest, QuestUpdate](const FString& Line)
		{
			UDialogueSubsystem* Self = WeakThis.Get();
			ACharacter_NPC* Speaker = WeakNPC.Get();
			int32 QuestId = INDEX_NONE;
			if (Self && Speaker)
			{
				QuestId = Self->ResolveTurnQuest(Speaker, BeatQuest);
				if (UQuestSubsystem* Q = Self->GetQuests())
				{
					Q->AppendToLog(QuestId, false, Speaker->DisplayName, Line);
				}
			}
			OnLine(Line, QuestId, QuestUpdate);
		};
	};

	FSpeakParams Params;

	// Remember the task we already gave the player.
	FNPCQuest Mine;
	if (Quests->GetActiveQuestFromGiver(NPC, Mine))
	{
		if (!Mine.bOffered && Mine.State == ENPCQuestState::Assigned)
		{
			// Guided quest generated ahead of time: this conversation is where the giver hands it over.
			Quests->MarkOffered(Mine.QuestId);
			Params.Beat = ENPCDialogueBeat::OfferQuest;
		}
		else
		{
			Params.Beat = Mine.State == ENPCQuestState::Assigned ? ENPCDialogueBeat::QuestReminder : ENPCDialogueBeat::AwaitReport;
		}
		Params.Quest = Mine;
		Speak(NPC, Params, Deliver(Params.Quest, Params.Beat));
		return;
	}

	// Someone sent the player here: greet and let the player do the asking.
	if (Quests->GetActiveQuestsTargeting(NPC).Num() > 0)
	{
		Speak(NPC, Params, Deliver(Params.Quest, Params.Beat));
		return;
	}

	// Free to hand out a new task. RequestQuest calls the API's quest generator, which is async,
	// so the line is only requested once we know whether a quest was created.
	// (It reports "not assigned" straight away if this NPC can't give quests, e.g. wrong language.)
	Quests->RequestQuest(NPC, [WeakThis, WeakNPC, Deliver](bool bAssigned, const FNPCQuest& Quest)
	{
		UDialogueSubsystem* Self = WeakThis.Get();
		ACharacter_NPC* Speaker = WeakNPC.Get();
		if (!Self || !Speaker)
		{
			return;
		}
		FSpeakParams P;
		P.Beat = bAssigned ? ENPCDialogueBeat::OfferQuest : ENPCDialogueBeat::Greeting;
		if (bAssigned)
		{
			P.Quest = Quest;
		}
		Self->Speak(Speaker, P, Deliver(P.Quest, P.Beat));
	});
}

int32 UDialogueSubsystem::ResolveTurnQuest(const ACharacter_NPC* NPC, const TOptional<FNPCQuest>& BeatQuest) const
{
	if (BeatQuest.IsSet())
	{
		return BeatQuest->QuestId;
	}
	if (const UQuestSubsystem* Quests = GetQuests())
	{
		const TArray<FNPCQuest> Involving = Quests->GetActiveQuestsInvolving(NPC);
		if (Involving.Num() == 1)
		{
			return Involving[0].QuestId;
		}
	}
	// No quest, or more than one and nothing to say which: don't guess.
	return INDEX_NONE;
}

FString UDialogueSubsystem::DescribeQuestUpdate(ENPCDialogueBeat Beat, const TOptional<FNPCQuest>& Quest)
{
	if (!Quest.IsSet())
	{
		return FString();
	}
	const FNPCQuest& Q = Quest.GetValue();
	const FString About = Q.Topic.Topic.IsEmpty() ? FString() : FString::Printf(TEXT(" about %s"), *Q.Topic.Topic);
	switch (Beat)
	{
	case ENPCDialogueBeat::OfferQuest:
		return FString::Printf(TEXT("New quest: ask %s%s, then come back to %s."), *Q.TargetName, *About, *Q.GiverName);
	case ENPCDialogueBeat::QuestReminder:
		return FString::Printf(TEXT("Quest: ask %s%s first."), *Q.TargetName, *About);
	case ENPCDialogueBeat::ShareAnswer:
		return FString::Printf(TEXT("Quest updated: go back and tell %s what %s said."), *Q.GiverName, *Q.TargetName);
	case ENPCDialogueBeat::WithholdAnswer:
		return FString::Printf(TEXT("%s won't tell you yet. Try being friendlier."), *Q.TargetName);
	case ENPCDialogueBeat::WrongQuestion:
		return FString::Printf(TEXT("That's not quite what %s wanted to know: ask %s%s."), *Q.GiverName, *Q.TargetName, *About);
	case ENPCDialogueBeat::ReportPartial:
		return FString::Printf(TEXT("Nearly! %s wants a bit more of what %s told you."), *Q.GiverName, *Q.TargetName);
	case ENPCDialogueBeat::ReportRejected:
		return FString::Printf(TEXT("That isn't what %s said. Ask them again if you need to."), *Q.TargetName);
	default:
		return FString();
	}
}

// ---------------------------------------------------------------------------
// Player message
// ---------------------------------------------------------------------------

void UDialogueSubsystem::SendPlayerMessage(ACharacter_NPC* NPC, const FString& TypedMessage, FOutcomeCallback OnOutcome)
{
	ULangApiSubsystem* Api = GetApi();
	UQuestSubsystem* Quests = GetQuests();
	if (!NPC || !Api || !Quests)
	{
		OnOutcome(FPlayerMessageOutcome());
		return;
	}

	// Names typed in lower case ("jimothan") are capitalised, so the API treats them as names, not words to translate.
	const FString Message = Api->RestoreNameCase(TypedMessage, NPC->Language);
	NPC->AddToHistory(true, Message);

	// What could this sentence mean, quest-wise? The judge checks it against each.
	// We only list meanings that matter *to this NPC right now*, which keeps the judge's job small:
	//   - Is the player asking us the question another NPC sent them to ask? (one per quest targeting us)
	//   - Is the player reporting back the answer to the task we gave? (only once they've heard it)
	// The FallbackKeywords are never sent to the API; the offline mock uses them to judge by keyword.
	TArray<FExpectedMeaning> Expected;
	for (const FNPCQuest& Q : Quests->GetActiveQuestsTargeting(NPC))
	{
		FExpectedMeaning& E = Expected.AddDefaulted_GetRef();
		E.Id = AskId(Q.QuestId);
		E.Meaning = Q.AskMeaning;
		E.Facts = Q.Topic.Answer;                 // we are the target: the player must ask with "you" forms, in the answer's tense
		E.TargetName = Q.TargetName;
		E.TargetGender = NPC->Gender;
		E.FallbackKeywords = Q.Topic.AskKeywords;
		E.FallbackKeywords.Add(Q.Topic.Topic);
		E.bRequireAllKeywords = false;
	}
	FNPCQuest Mine;
	if (Quests->GetActiveQuestFromGiver(NPC, Mine) && Mine.State == ENPCQuestState::InformationGathered)
	{
		FExpectedMeaning& E = Expected.AddDefaulted_GetRef();
		E.Id = ReportId(Mine.QuestId);
		E.Meaning = Mine.Topic.Answer;
		E.Facts = Mine.Topic.Answer;              // reporting what the target said: "he/she" forms, not the target's "I"
		E.TargetName = Mine.TargetName;
		E.TargetGender = Mine.Target ? Mine.Target->Gender : FString();   // null until the target NPC has loaded: gender then unchecked
		E.Question = Mine.AskMeaning;
		E.FallbackKeywords = Mine.Topic.AnswerKeywords.Num() > 0 ? Mine.Topic.AnswerKeywords : TArray<FString>{ Mine.Topic.Answer };
		E.bRequireAllKeywords = true;
	}

	// CHECK step. The language is the NPC's, not the learning language: the player is writing in
	// whatever language this NPC speaks. (On the mixed island these usually match, but not always.)
	TWeakObjectPtr<UDialogueSubsystem> WeakThis(this);
	TWeakObjectPtr<ACharacter_NPC> WeakNPC(NPC);
	Api->CheckInput(NPC->Language, Message, Expected,
		[WeakThis, WeakNPC, Message, OnOutcome](bool bSucceeded, const FInputCheckResult& Check)
		{
			UDialogueSubsystem* Self = WeakThis.Get();
			ACharacter_NPC* Speaker = WeakNPC.Get();
			if (Self && Speaker)
			{
				Self->HandleCheckedMessage(Speaker, Message, bSucceeded, Check, OnOutcome);
			}
		});
}

void UDialogueSubsystem::HandleCheckedMessage(ACharacter_NPC* NPC, const FString& Message, bool bCheckSucceeded,
	const FInputCheckResult& Check, FOutcomeCallback OnOutcome)
{
	UQuestSubsystem* Quests = GetQuests();
	if (!Quests)
	{
		return;
	}

	FPlayerMessageOutcome Outcome;
	Outcome.bCheckSucceeded = bCheckSucceeded;
	Outcome.Check = Check;

	// Word bank: new words only count when the whole sentence passes the grammar checks.
	// (bPassed covers spelling + rule bank only. Whether the sentence was *right for the quest*
	// is the meaning verdict, which is separate: a well-written wrong answer still earns word points.)
	// Prefer the API's tokenization, which understands the language; fall back to splitting on spaces.
	// The words are only noted here; they're registered (and the points paid) by AwardTurnPoints once the NPC's
	// reply is on screen, so points never appear before the player has seen the result of their sentence.
	if (bCheckSucceeded && Check.bPassed)
	{
		TArray<FString> Words = Check.Words.Num() > 0 ? Check.Words : ULanguageLibrary::TokenizeWords(Message);
		const TSet<FString> Names = GetNameWords();
		Words.RemoveAll([&Names](const FString& W) { return Names.Contains(W); }); // "Teighnuh dice..." isn't vocabulary.
		Outcome.WordsToRegister = MoveTemp(Words);
		Outcome.WordsLanguage = NPC->Language;
	}

	FSpeakParams Params;
	Params.PlayerMessage = Message;
	if (bCheckSucceeded)
	{
		Params.Check = Check;
	}

	// 0. The sentence has grammar / spelling mistakes, or isn't in this NPC's language: it doesn't count for
	//    anything. The NPC asks the player to say it again correctly (the API sees the mistakes via input_feedback,
	//    and the widget lists them). Only a real check can block: offline / unchecked sentences go through.
	if (bCheckSucceeded && !Check.bOffline && !Check.bPassed)
	{
		Params.Beat = ENPCDialogueBeat::CorrectMistake;
		FinishTurn(NPC, Params, Outcome, OnOutcome);
		return;
	}

	// DECIDE step. The checks run in priority order and the first match wins:
	//   1. answering a question someone else sent the player to ask us
	//   2. our own quest (reminder, or judging the player's report)
	//   3. nothing quest-related going on: offer a new quest or just chat

	// 1. Player is asking us something another NPC sent them to ask.
	//    "Partial" counts too: the player clearly asked about the right thing, just imperfectly.
	//    Several quests can send the player to the same NPC about similar things ("roses" vs "the size of
	//    his rose bushes"), so pick the best match rather than the first: a Correct verdict beats a Partial
	//    one, and on a tie a quest the player hasn't had the answer for yet beats one they already have.
	const TArray<FNPCQuest> Targeting = Quests->GetActiveQuestsTargeting(NPC);
	int32 BestIndex = INDEX_NONE;
	int32 BestScore = -1;
	int32 WrongAsk = INDEX_NONE;
	for (int32 i = 0; i < Targeting.Num(); ++i)
	{
		const FMeaningVerdict* Verdict = Check.FindMeaning(AskId(Targeting[i].QuestId));
		EMeaningVerdict Result = Verdict ? Verdict->Verdict : EMeaningVerdict::Incorrect;
		if (Verdict && !Verdict->Conflict.IsEmpty())
		{
			// Asked about the topic with a changed detail ('winter camp' for 'summer camp'): that's another question.
			if (WrongAsk == INDEX_NONE)
			{
				WrongAsk = i;
			}
			continue;
		}
		if (Result == EMeaningVerdict::Incorrect && !Verdict)
		{
			// No verdict at all (the judge failed or was offline): the player is talking to the right person and
			// mentions the topic (any of the quest's ask keywords, or the topic itself), so count it as (imperfectly)
			// asking. A real 'incorrect' from the judge is trusted (the API already rescues keyword questions itself).
			TArray<FString> Keywords = Targeting[i].Topic.AskKeywords;
			Keywords.Add(Targeting[i].Topic.Topic);
			Keywords.RemoveAll([](const FString& K) { return K.TrimStartAndEnd().Len() < 3; });
			if (UQuestSubsystem::MessageContainsPhrases(Message, Keywords, false))
			{
				Result = EMeaningVerdict::Partial;
			}
		}
		if (Result == EMeaningVerdict::Incorrect)
		{
			continue;
		}
		const int32 Score = (Result == EMeaningVerdict::Correct ? 2 : 0)
			+ (Targeting[i].State == ENPCQuestState::Assigned ? 1 : 0);
		if (Score > BestScore) // Strictly greater: on a full tie the earlier (older) quest wins.
		{
			BestIndex = i;
			BestScore = Score;
		}
	}
	if (Targeting.IsValidIndex(BestIndex))
	{
		const FNPCQuest& Q = Targeting[BestIndex];
		// Whether to share is decided here, never by the LLM.
		if (NPC->WillShareInformation())
		{
			Quests->MarkInformationGathered(Q.QuestId);
			Params.Beat = ENPCDialogueBeat::ShareAnswer;
		}
		else
		{
			Params.Beat = ENPCDialogueBeat::WithholdAnswer;
		}
		Params.Quest = Q;
		FinishTurn(NPC, Params, Outcome, OnOutcome);
		return;
	}
	if (Targeting.IsValidIndex(WrongAsk))
	{
		// Nothing shared: the NPC says it knows nothing about what was actually asked.
		const FNPCQuest& Q = Targeting[WrongAsk];
		Params.Beat = ENPCDialogueBeat::WrongQuestion;
		Params.Quest = Q;
		Params.MissingFacts = { Check.FindMeaning(AskId(Q.QuestId))->Conflict };
		FinishTurn(NPC, Params, Outcome, OnOutcome);
		return;
	}

	// 2. Player is talking to us about the task we gave them.
	FNPCQuest Mine;
	if (Quests->GetActiveQuestFromGiver(NPC, Mine))
	{
		Params.Quest = Mine;
		if (!Mine.bOffered && Mine.State == ENPCQuestState::Assigned)
		{
			// Guided quest not handed over yet (e.g. the opening line failed): offer it now.
			Quests->MarkOffered(Mine.QuestId);
			Params.Beat = ENPCDialogueBeat::OfferQuest;
		}
		else if (Mine.State == ENPCQuestState::Assigned)
		{
			// Haven't spoken to the target yet; a correct guess doesn't count.
			Params.Beat = ENPCDialogueBeat::QuestReminder;
		}
		else
		{
			// The player has heard the answer, so judge their report. Only "correct" completes the quest;
			// "partial" passes the missing facts to the API so the giver can ask about them specifically.
			// A missing verdict (e.g. the check failed) is treated as "incorrect".
			const FMeaningVerdict* Verdict = Check.FindMeaning(ReportId(Mine.QuestId));
			if (Verdict && Verdict->Verdict == EMeaningVerdict::Correct)
			{
				Quests->CompleteQuest(Mine.QuestId); // Also pays the coin reward.
				NPC->ModifyDisposition(NPC->QuestRewardDisposition);
				Params.Beat = ENPCDialogueBeat::ReportAccepted;
				FNPCQuest Completed;
				if (Quests->GetQuest(Mine.QuestId, Completed))
				{
					Outcome.CoinsAwarded = Completed.CoinsAwarded; // So the widget can announce it.
				}
			}
			else if (Verdict && Verdict->Verdict == EMeaningVerdict::Partial)
			{
				Params.Beat = ENPCDialogueBeat::ReportPartial;
				Params.MissingFacts = Verdict->Missing;
			}
			else
			{
				Params.Beat = ENPCDialogueBeat::ReportRejected;
			}
		}
		FinishTurn(NPC, Params, Outcome, OnOutcome);
		return;
	}

	// 3. No task in progress: offer a new one, or just chat.
	//    Params is captured by value: this function returns before the quest request completes,
	//    so anything the lambda needs must be copied into it.
	TWeakObjectPtr<UDialogueSubsystem> WeakThis(this);
	TWeakObjectPtr<ACharacter_NPC> WeakNPC(NPC);
	Quests->RequestQuest(NPC, [WeakThis, WeakNPC, Params, Outcome, OnOutcome](bool bAssigned, const FNPCQuest& Quest)
	{
		UDialogueSubsystem* Self = WeakThis.Get();
		ACharacter_NPC* Speaker = WeakNPC.Get();
		if (!Self || !Speaker)
		{
			return;
		}
		FSpeakParams P = Params;
		P.Beat = bAssigned ? ENPCDialogueBeat::OfferQuest : ENPCDialogueBeat::SmallTalk;
		if (bAssigned)
		{
			P.Quest = Quest; // The message that led to the offer is logged as the start of the new quest.
		}
		Self->FinishTurn(Speaker, P, Outcome, OnOutcome);
	});
}

int32 UDialogueSubsystem::AwardTurnPoints(FPlayerMessageOutcome& Outcome)
{
	if (Outcome.WordsToRegister.IsEmpty())
	{
		return 0;
	}
	ULearnerSubsystem* Learner = GetLearner();
	if (Learner)
	{
		Outcome.PointsAwarded = Learner->RegisterPlayerWordsDetailed(Outcome.WordsToRegister, Outcome.WordsLanguage, Outcome.NewVerbForms);
		if (UQuestSubsystem* Quests = GetQuests())
		{
			Quests->AddQuestPoints(Outcome.QuestId, Outcome.PointsAwarded);
		}
	}
	Outcome.WordsToRegister.Reset(); // Paid once.
	return Outcome.PointsAwarded;
}

void UDialogueSubsystem::FinishTurn(ACharacter_NPC* NPC, const FSpeakParams& Params, const FPlayerMessageOutcome& Outcome, FOutcomeCallback OnOutcome)
{
	TWeakObjectPtr<UDialogueSubsystem> WeakThis(this);
	TWeakObjectPtr<ACharacter_NPC> WeakNPC(NPC);
	Speak(NPC, Params, [WeakThis, WeakNPC, Params, Outcome, OnOutcome](const FString& Line)
	{
		FPlayerMessageOutcome Out = Outcome;
		Out.Beat = Params.Beat;
		Out.NpcReply = Line;
		Out.QuestUpdate = DescribeQuestUpdate(Params.Beat, Params.Quest);

		UDialogueSubsystem* Self = WeakThis.Get();
		ACharacter_NPC* Speaker = WeakNPC.Get();
		if (Self && Speaker)
		{
			// Record the whole turn against its quest: both lines for the journal log, and the points the
			// player's sentence earned. (Taps on the reply's words are added later by the widget.)
			Out.QuestId = Self->ResolveTurnQuest(Speaker, Params.Quest);
			if (UQuestSubsystem* Quests = Self->GetQuests())
			{
				Quests->AppendToLog(Out.QuestId, true, TEXT("You"), Params.PlayerMessage);
				Quests->AppendToLog(Out.QuestId, false, Speaker->DisplayName, Line);
				// (The sentence's points are credited to the quest in AwardTurnPoints.)
			}

			// ── NPC reaction animations (not wired up yet) ─────────────────────────────────────────
			// This is where the NPC would react to the turn: every turn's result is known here (the beat,
			// whether the player's sentence passed, points, a completed quest). Intended shape:
			//
			//   1. In Character_NPC.h, add the montages (set them on BP_Character_NPC or per NPC):
			//        UPROPERTY(EditAnywhere, Category = "NPC|Animation") TObjectPtr<UAnimMontage> NodMontage;      // good answer
			//        UPROPERTY(EditAnywhere, Category = "NPC|Animation") TObjectPtr<UAnimMontage> ConfusedMontage; // didn't understand
			//        UPROPERTY(EditAnywhere, Category = "NPC|Animation") TObjectPtr<UAnimMontage> CheerMontage;    // quest completed
			//        UPROPERTY(EditAnywhere, Category = "NPC|Animation") TObjectPtr<UAnimMontage> RefuseMontage;   // won't share
			//      and a helper:  void PlayReaction(UAnimMontage* Montage) { if (Montage) PlayAnimMontage(Montage); }
			//
			//   2. Pick one from the context of the turn:
			//
			// UAnimMontage* Reaction = nullptr;
			// switch (Out.Beat)
			// {
			// case ENPCDialogueBeat::ReportAccepted: Reaction = Speaker->CheerMontage; break;   // quest done
			// case ENPCDialogueBeat::ShareAnswer:    Reaction = Speaker->NodMontage; break;     // telling the answer
			// case ENPCDialogueBeat::WithholdAnswer: Reaction = Speaker->RefuseMontage; break;  // dislikes the player
			// case ENPCDialogueBeat::ReportRejected: Reaction = Speaker->ConfusedMontage; break;
			// default:
			// 	// No beat-specific reaction: react to the player's sentence instead.
			// 	if (Out.bCheckSucceeded)
			// 	{
			// 		Reaction = Out.Check.bPassed ? Speaker->NodMontage : Speaker->ConfusedMontage;
			// 	}
			// 	break;
			// }
			// Speaker->PlayReaction(Reaction);
			//
		}

		// Mood reacts to how the turn went, so the NPC's next lines reflect it. It drifts back over time.
		if (Speaker && Speaker->bMoodChanges)
		{
			const ENPCMood Before = Speaker->Mood;
			const bool bLowMood = Before == ENPCMood::Bored || Before == ENPCMood::Neutral || Before == ENPCMood::Anxious;
			if (Out.Beat == ENPCDialogueBeat::ReportAccepted)
			{
				Speaker->SetMood(ENPCMood::Elated); // Their quest is done.
			}
			else if (bLowMood && Out.bCheckSucceeded && Out.Check.bPassed && FMath::FRand() < 0.35f)
			{
				Speaker->SetMood(ENPCMood::Content); // A pleasant, well-formed chat lifts them a little.
			}
		}
		OnOutcome(Out);
	});
}

// ---------------------------------------------------------------------------
// NPC line
// ---------------------------------------------------------------------------

void UDialogueSubsystem::Speak(ACharacter_NPC* NPC, const FSpeakParams& Params, FLineCallback OnLine)
{
	TWeakObjectPtr<UDialogueSubsystem> WeakThis(this);
	TWeakObjectPtr<ACharacter_NPC> WeakNPC(NPC);

	// A line generated ahead of time for this quest and beat (PrepareQuestLines)? Use it instead of waiting on the model.
	// Not for a partial report's follow-up (MissingFacts), which depends on what the player just said.
	if (Params.Quest.IsSet() && Params.MissingFacts.IsEmpty() && IsPreparedBeat(Params.Beat))
	{
		const int64 Key = PreparedKey(Params.Quest->QuestId, Params.Beat);
		if (FPreparedLine* Prepared = PreparedLines.Find(Key))
		{
			if (!Prepared->bReady)
			{
				// Still being generated: take it when it arrives (or generate live if it fails).
				Prepared->Waiters.Add([WeakThis, WeakNPC, Params, OnLine](const FPreparedLine& Line)
				{
					UDialogueSubsystem* Self = WeakThis.Get();
					ACharacter_NPC* Speaker = WeakNPC.Get();
					if (!Self || !Speaker)
					{
						return;
					}
					if (Line.bSucceeded)
					{
						Self->ApplyLine(Speaker, Params.Beat, Line, OnLine);
					}
					else
					{
						Self->Speak(Speaker, Params, OnLine); // The entry is gone by now, so this asks the model.
					}
				});
				return;
			}
			const FPreparedLine Line = MoveTemp(*Prepared);
			PreparedLines.Remove(Key); // Used once.
			if (Line.bSucceeded)
			{
				ApplyLine(NPC, Params.Beat, Line, OnLine);
				return;
			}
			// It failed: fall through and try again live.
		}
	}

	ULangApiSubsystem* Api = GetApi();
	if (!Api)
	{
		OnLine(NPC->DialogueLines.Fallback);
		return;
	}

	FDialogueRequest Request;
	Request.NPC = NPC;
	Request.Beat = Params.Beat;
	Request.Quest = Params.Quest;
	Request.PlayerMessage = Params.PlayerMessage;
	Request.MissingFacts = Params.MissingFacts;
	Request.InputFeedback = Params.Check;

	// If the API fails and fallback is disabled, the NPC still says *something* (its Fallback line)
	// so the conversation never gets stuck on "...".
	const FString Fallback = NPC->DialogueLines.Fallback;
	const ENPCDialogueBeat Beat = Params.Beat;
	Api->GenerateReply(Request, [WeakThis, WeakNPC, OnLine, Fallback, Beat](bool bSucceeded, const FString& Reply, const TArray<FString>& Words,
		const TMap<FString, FString>& WordPos, const TMap<FString, FString>& WordGender, const FString& Emotion)
	{
		FPreparedLine Line;
		Line.bSucceeded = bSucceeded && !Reply.IsEmpty();
		Line.Reply = Reply;
		Line.Words = Words;
		Line.WordPos = WordPos;
		Line.WordGender = WordGender;
		Line.Emotion = Emotion;
		UDialogueSubsystem* Self = WeakThis.Get();
		ACharacter_NPC* Speaker = WeakNPC.Get();
		if (Self && Speaker)
		{
			Self->ApplyLine(Speaker, Beat, Line, OnLine);
		}
		else
		{
			OnLine(Line.bSucceeded ? Reply : Fallback);
		}
	});
}

void UDialogueSubsystem::ApplyLine(ACharacter_NPC* NPC, ENPCDialogueBeat Beat, const FPreparedLine& Line, const FLineCallback& OnLine)
{
	const bool bUseReply = Line.bSucceeded && !Line.Reply.IsEmpty();
	const FString Text = bUseReply ? Line.Reply : NPC->DialogueLines.Fallback;
	NPC->LastLineWords = bUseReply ? Line.Words : TArray<FString>();
	NPC->LastLineWordPos = bUseReply ? Line.WordPos : TMap<FString, FString>();
	NPC->LastLineWordGender = bUseReply ? Line.WordGender : TMap<FString, FString>();
	NPC->AddToHistory(false, Text);
	// Body language for the line, played as it appears on screen.
	NPC->ReactToLine(Beat, bUseReply ? ACharacter_NPC::EmoteFromApiName(Line.Emotion) : ECharacterEmote::None);
	// Mouth moves for about as long as the line takes to say.
	if (NPC->CharacterAppearance)
	{
		NPC->CharacterAppearance->TalkForText(Text);
	}
	// Keep the summary fresh during very long conversations too (no-op until enough lines build up).
	UpdateMemorySummary(NPC, false);
	OnLine(Text);
}

// ---------------------------------------------------------------------------
// Quest lines generated ahead of time
// ---------------------------------------------------------------------------

void UDialogueSubsystem::PrepareQuestLines(const FNPCQuest& Quest)
{
	ACharacter_NPC* Giver = Quest.Giver;
	ACharacter_NPC* Target = Quest.Target;
	ULangApiSubsystem* Api = GetApi();
	if (!ULangGameSettings::Get()->bPrepareQuestLines || !Giver || !Target || !Quest.IsActive() || !Api)
	{
		return;
	}
	TArray<ENPCDialogueBeat> Beats = { ENPCDialogueBeat::AwaitReport, ENPCDialogueBeat::ReportAccepted, ENPCDialogueBeat::ReportRejected };
	if (Quest.State == ENPCQuestState::Assigned)
	{
		Beats.Append({ ENPCDialogueBeat::ShareAnswer, ENPCDialogueBeat::QuestReminder });
		if (!Quest.bOffered)
		{
			Beats.Add(ENPCDialogueBeat::OfferQuest);
		}
	}
	TArray<int64> Keys;
	for (ENPCDialogueBeat Beat : Beats)
	{
		const int64 Key = PreparedKey(Quest.QuestId, Beat);
		if (!PreparedLines.Contains(Key)) // Already prepared or on its way.
		{
			PreparedLines.Add(Key);
			Keys.Add(Key);
		}
	}
	if (Keys.Num() == 0)
	{
		return;
	}

	// ONE request for all of them (the giver's lines, plus the informant's answer, which the API takes from the quest itself).
	const int32 QuestId = Quest.QuestId;
	TWeakObjectPtr<UDialogueSubsystem> WeakThis(this);
	Api->GenerateQuestLines(Quest, Giver, [WeakThis, QuestId, Keys](bool bSucceeded, const TMap<ENPCDialogueBeat, FApiLine>& Lines)
	{
		UDialogueSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			return;
		}
		for (const int64 Key : Keys)
		{
			const FApiLine* Line = nullptr;
			for (const TPair<ENPCDialogueBeat, FApiLine>& Pair : Lines)
			{
				if (PreparedKey(QuestId, Pair.Key) == Key)
				{
					Line = &Pair.Value;
				}
			}
			Self->FinishPrepared(Key, bSucceeded && Line, Line ? *Line : FApiLine());
		}
	});
}

void UDialogueSubsystem::FinishPrepared(int64 Key, bool bOk, const FApiLine& Line)
{
	FPreparedLine* Entry = PreparedLines.Find(Key);
	if (!Entry)
	{
		return;
	}
	Entry->bReady = true;
	Entry->bSucceeded = bOk && !Line.Reply.IsEmpty();
	Entry->Reply = Line.Reply;
	Entry->Words = Line.Words;
	Entry->WordPos = Line.WordPos;
	Entry->WordGender = Line.WordGender;
	UE_LOG(LogTemp, Log, TEXT("[Dialogue] Prepared line %lld %s: %s"), Key, Entry->bSucceeded ? TEXT("ready") : TEXT("failed"), *Line.Reply);
	if (!Entry->bSucceeded && Entry->Waiters.Num() == 0)
	{
		PreparedLines.Remove(Key); // Nobody waiting: the line is generated live when it's needed.
		return;
	}
	if (Entry->Waiters.Num() > 0)
	{
		// Someone is already waiting for it: hand it over (used up). Copy first, as the callbacks may change the map.
		TArray<TFunction<void(const FPreparedLine&)>> Waiters = MoveTemp(Entry->Waiters);
		FPreparedLine Prepared = MoveTemp(*Entry);
		PreparedLines.Remove(Key);
		for (int32 i = 0; i < Waiters.Num(); ++i)
		{
			if (i > 0)
			{
				Prepared.bSucceeded = false; // Only one can use it; any others generate their own.
			}
			Waiters[i](Prepared);
		}
	}
}

TSet<FString> UDialogueSubsystem::GetNameWords() const
{
	// The API's name list: every NPC's name words, minus the small words of their titles ("na", "der", "la").
	TSet<FString> Names;
	if (const ULangApiSubsystem* Api = GetApi())
	{
		for (const FString& Name : Api->GetKnownNames())
		{
			Names.Append(ULanguageLibrary::TokenizeWords(Name));
		}
	}
	return Names;
}

// ---------------------------------------------------------------------------
// NPC memory
// ---------------------------------------------------------------------------

void UDialogueSubsystem::UpdateMemorySummary(ACharacter_NPC* NPC, bool bConversationEnded)
{
	const ULangGameSettings* Settings = ULangGameSettings::Get();
	ULangApiSubsystem* Api = GetApi();
	if (!NPC || !Api || !Settings->bEnableMemorySummaries || NPC->bSummaryPending)
	{
		return;
	}

	const int32 Threshold = bConversationEnded ? 1 : Settings->SummarizeEveryLines;
	if (NPC->UnsummarizedLines < Threshold)
	{
		return;
	}

	// The new lines are the last UnsummarizedLines entries of the history. (If more built up than the
	// history holds, the oldest of them were already dropped; send what's left.)
	const TArray<FDialogueTurn>& History = NPC->ConversationHistory;
	const int32 Count = FMath::Min(NPC->UnsummarizedLines, History.Num());
	if (Count <= 0)
	{
		NPC->UnsummarizedLines = 0;
		return;
	}
	TArray<FDialogueTurn> NewLines(History.GetData() + (History.Num() - Count), Count);

	// Remember how many lines this request covers: more may be added while it's in flight, and those
	// must stay counted as unsummarized for the next update.
	const int32 Covered = NPC->UnsummarizedLines;
	NPC->bSummaryPending = true;

	TWeakObjectPtr<ACharacter_NPC> WeakNPC(NPC);
	Api->SummarizeMemory(NPC, NPC->MemorySummary, NewLines, [WeakNPC, Covered](bool bSucceeded, const FString& Summary)
	{
		ACharacter_NPC* Speaker = WeakNPC.Get();
		if (!Speaker)
		{
			return;
		}
		Speaker->bSummaryPending = false;
		if (!bSucceeded)
		{
			// Leave the lines counted as unsummarized; the next update retries them.
			UE_LOG(LogTemp, Warning, TEXT("[Memory] Summary update for %s failed; will retry later."), *Speaker->DisplayName);
			return;
		}
		Speaker->MemorySummary = Summary;
		Speaker->UnsummarizedLines = FMath::Max(0, Speaker->UnsummarizedLines - Covered);

		if (const UGameInstance* GI = Speaker->GetGameInstance())
		{
			if (ULangSaveSubsystem* Save = GI->GetSubsystem<ULangSaveSubsystem>())
			{
				Save->MarkDirty();
			}
		}
	});
}

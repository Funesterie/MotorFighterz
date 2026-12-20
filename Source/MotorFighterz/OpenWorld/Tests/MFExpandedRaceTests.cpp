#include "Misc/AutomationTest.h"
#include "MFRaceEvents.h"
#include "MFBikeDefinition.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFExpandedRaceTest, "MotorFighterz.OpenWorld.Race.ExpandedDistrictRoutes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFExpandedRaceTest::RunTest(const FString& Parameters)
{
	constexpr float Pitch = 86.f;
	const auto Events = MFRaceEvents::MakeCityEvents(Pitch, 10, 10);
	TestEqual(TEXT("Eight meetings, with original drag first"), Events.Num(), 8);
	if (Events.Num() != 8) return false;
	TestEqual(TEXT("Drag id remains compatible with return from strip"), Events[0].Id, FName(TEXT("drag-ligne-38")));
	TSet<FName> Ids;
	UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
	const auto Stats = Bike->ComputeStats(FMFBikeLoadout());
	for (const auto& Event : Events)
	{
		TestFalse(TEXT("Unique event id"), Ids.Contains(Event.Id));
		Ids.Add(Event.Id);
		TestTrue(TEXT("Finishing reward lower than victory"), Event.WinReward > Event.FinishReward && Event.FinishReward > 0);
		const auto Path = Event.FlattenPath();
		for (int32 I=0; I<Path.Num(); ++I)
		{
			const auto& P = Path[I];
			TestTrue(TEXT("Checkpoint within city"), P.X>0 && P.X<10*Pitch && P.Y>0 && P.Y<10*Pitch);
			if (I>0)
			{
				const auto Delta = P-Path[I-1];
				TestTrue(TEXT("No diagonal through buildings"), FMath::IsNearlyZero(Delta.X,0.01f) || FMath::IsNearlyZero(Delta.Y,0.01f));
				TestTrue(TEXT("No coincident consecutive gates"), Delta.Size()>10.f);
			}
		}
		FMFRivalRunner Rival;
		Rival.Reset(Path,Stats,0.94f*Event.PaceMultiplier);
		for (int32 Step=0; Step<60*900 && !Rival.IsFinished(); ++Step) Rival.Step(1.f/60.f);
		TestTrue(*FString::Printf(TEXT("%s rival reaches finish"), *Event.Id.ToString()), Rival.IsFinished());
		FMFRaceProgress Progress;
		Progress.Begin(Event,9.f);
		for (float S=0; S<=Event.RouteLengthM()+2 && !Progress.IsFinished(); S+=2.f)
		{
			FVector2D Point,Direction;
			MFRaceEvents::SampleAt(Path,S,Point,Direction);
			Progress.Update(Point,0.1f);
		}
		TestTrue(TEXT("Every new route can be completed in checkpoint order"), Progress.IsFinished());
	}
	TestEqual(TEXT("Legacy 6x6 routes retained"),MFRaceEvents::MakeCityEvents(Pitch,6,6).Num(),3);
	return true;
}
#endif

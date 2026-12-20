// MotorFighterz radio: private Saved/Radio overrides any explicitly staged, optional UFS stations.
#include "MFLocalRadioComponent.h"

#include "Async/Async.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundWaveProcedural.h"

namespace MFLocalRadio
{
	static const TCHAR* const FerrailleTitles[] = {
		TEXT("C'est le flux, c'est la trace, c'est le mouvement"),
		TEXT("Le vacarme du fer"),
		TEXT("À bout de souffle sur la route sans fin"),
		TEXT("Rien ne nous arrête"),
		TEXT("Le sifflement de la turbine"),
		TEXT("L'ombre d'un naufrage"),
		TEXT("Bitume mouillé"),
		TEXT("Court circuit"),
		TEXT("Le goût du café froid"),
		TEXT("L'odeur du neuf"),
		TEXT("Rouille et chrome")
	};
	constexpr int32 MaxStations = 12;
	constexpr int32 MaxTitles = 99;
	constexpr int64 MaxManifestBytes = 12 * 1024;
	const TCHAR* FerrailleId = TEXT("FerrailleEtNeurones");

	FString LocalRadioRoot() { return FPaths::ProjectSavedDir() / TEXT("Radio"); }

	bool SafeStationId(const FString& Id)
	{
		if (Id.IsEmpty() || Id.Len() > 48) return false;
		for (const TCHAR C : Id)
			if (!((C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('a') && C <= TEXT('z'))
				|| (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('-') || C == TEXT('_'))) return false;
		return true;
	}

	bool ReadLines(const FString& Path, TArray<FString>& Lines)
	{
		const int64 Size = IFileManager::Get().FileSize(*Path);
		FString Text;
		if (Size <= 0 || Size > MaxManifestBytes || !FFileHelper::LoadFileToString(Text,*Path)) return false;
		Text.TrimStartAndEndInline();
		Text.ParseIntoArrayLines(Lines, false);
		for (FString& L : Lines)
		{
			L.TrimStartAndEndInline();
			if (L.Len() > 100) return false;
			for (TCHAR C : L) if (C < 32 || C == 127) return false;
		}
		return !Lines.IsEmpty();
	}
	constexpr float Gain = 0.40f;
	constexpr int32 BufferFloorMS = 380;
	constexpr int32 RefillMS = 740;
	constexpr float FinishTailS = 0.105f;
	constexpr int64 MaxWavBytes = 256ll * 1024 * 1024;

	struct FWaveInfo
	{
		int32 Rate = 0, Channels = 0, Align = 0;
		int64 Offset = 0, Size = 0;
	};

	uint32 U16(const uint8* P) { return uint32(P[0]) | (uint32(P[1]) << 8); }
	uint32 U32(const uint8* P) { return U16(P) | (U16(P + 2) << 16); }

	bool InspectPcm(IFileHandle& In, FWaveInfo& Out)
	{
		const int64 Size = In.Size();
		uint8 Header[12] = {};
		if (Size < 44 || Size > MaxWavBytes || !In.Read(Header, 12) || FMemory::Memcmp(Header,"RIFF",4)
			|| FMemory::Memcmp(Header + 8,"WAVE",4)) return false;
		const int64 End = 8 + int64(U32(Header + 4));
		if (End > Size || End < 44) return false;
		int64 At = 12;
		bool bFmt = false, bData = false;
		for (int32 C = 0; C < 64 && At <= End - 8 && !(bFmt && bData); ++C)
		{
			if (!In.Seek(At) || !In.Read(Header, 8)) return false;
			const int64 ChunkSize = U32(Header + 4);
			At += 8;
			if (ChunkSize > End - At) return false;
			if (!FMemory::Memcmp(Header, "fmt ", 4))
			{
				uint8 Fmt[16];
				if (bFmt || ChunkSize < 16 || !In.Read(Fmt, 16)) return false;
				const uint32 Format = U16(Fmt), Channels = U16(Fmt + 2), Rate = U32(Fmt + 4);
				const uint32 ByteRate = U32(Fmt + 8), Align = U16(Fmt + 12), Depth = U16(Fmt + 14);
				if (Format != 1 || (Channels != 1 && Channels != 2) || Rate < 22050 || Rate > 48000
					|| Depth != 16 || Align != Channels * 2 || ByteRate != Rate * Align) return false;
				Out.Rate = int32(Rate); Out.Channels = int32(Channels); Out.Align = int32(Align);
				bFmt = true;
			}
			else if (!FMemory::Memcmp(Header, "data", 4))
			{
				if (bData || ChunkSize == 0) return false;
				Out.Offset = At; Out.Size = ChunkSize;
				bData = true;
			}
			At += ChunkSize + (ChunkSize & 1);
		}
		return bFmt && bData && Out.Size >= Out.Align && Out.Size % Out.Align == 0;
	}
}

UMFLocalRadioComponent::UMFLocalRadioComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bTickEvenWhenPaused = false;
}

void UMFLocalRadioComponent::SetChannel(UAudioComponent* NewChannel)
{
	Channel = NewChannel;
	if (Channel)
	{
		Channel->SetVolumeMultiplier(MFLocalRadio::Gain);
		UE_LOG(LogTemp, Display, TEXT("Garage38 radio: channel gain %.2f"), Channel->VolumeMultiplier);
	}
	DiscoverStations();
}

void UMFLocalRadioComponent::DiscoverStations()
{
	using namespace MFLocalRadio;
	const FString PreviousId = Stations.IsValidIndex(StationIndex) ? Stations[StationIndex].Folder : FString(FerrailleId);
	Stations.Reset();
	const FString Local = LocalRadioRoot();
	FString BuiltIn = FPaths::ProjectContentDir() / TEXT("NossenData/Radio");
#if !UE_BUILD_SHIPPING
	if (bBuiltInFixture) BuiltIn = FPaths::ProjectSavedDir() / TEXT("ControllerRadioQABuiltIn");
#endif
	IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
	const auto ResolveDirectory = [&](FStation& S)
	{
		const FString UserDirectory = Local / S.Folder;
		// Treat each station as one playlist. A local override never mixes in missing public tracks.
		S.bBuiltIn = !Platform.DirectoryExists(*UserDirectory);
		S.Directory = S.bBuiltIn ? BuiltIn / S.Folder : UserDirectory;
	};
	FStation& Base = Stations.AddDefaulted_GetRef();
	Base.Folder = FerrailleId;
	Base.Display = TEXT("Ferraille et Neurones");
	for (const TCHAR* Title : FerrailleTitles) Base.Titles.Add(Title);
	ResolveDirectory(Base);

	// Cooked paks may prune their directory enumeration index. Read known staged stations
	// and the optional allowlist by exact path, never scan a packaged directory.
	TMap<FString, FString> FolderNames;
	const auto AddFolders = [&](const TArray<FString>& Found)
	{
		for (const FString& Folder : Found)
			if (SafeStationId(Folder) && !Folder.Equals(FerrailleId, ESearchCase::IgnoreCase))
				FolderNames.Add(Folder.ToLower(), Folder);
	};
	TArray<FString> BuiltInIds;
	if (ReadLines(BuiltIn / TEXT("stations.txt"), BuiltInIds) && BuiltInIds.Num() <= MaxStations)
		AddFolders(BuiltInIds);
	FolderNames.Add(TEXT("nossenv5"), TEXT("NossenV5"));
	TArray<FString> PrivateIds;
	IFileManager::Get().FindFiles(PrivateIds, *(Local / TEXT("*")), false, true);
	AddFolders(PrivateIds);
	TArray<FString> Folders;
	FolderNames.GenerateValueArray(Folders);
	Folders.Sort();
	for (const FString& Folder : Folders)
	{
		if (Stations.Num() >= MaxStations) break;
		FStation Candidate;
		Candidate.Folder = Folder;
		ResolveDirectory(Candidate);
		const FString& Home = Candidate.Directory;
		TArray<FString> Display;
		if (!ReadLines(Home / TEXT("station.txt"), Display) || Display.Num() != 1 || Display[0].IsEmpty()
			|| !ReadLines(Home / TEXT("titles.txt"), Candidate.Titles) || Candidate.Titles.Num() > MaxTitles) continue;
		Candidate.Display = Display[0].Left(38);

		bool bSomeTrack = false;
		for (int32 I = 0; I < Candidate.Titles.Num(); ++I)
			if (!Candidate.Titles[I].IsEmpty()
				&& IFileManager::Get().FileSize(*(Home / FString::Printf(TEXT("%02d.wav"), I + 1))) >= 44)
			{
				bSomeTrack = true;
				break;
			}
		if (bSomeTrack) Stations.Add(MoveTemp(Candidate));
	}
	StationIndex = Stations.IndexOfByPredicate([&](const FStation& S) { return S.Folder == PreviousId; });
	if (StationIndex == INDEX_NONE) StationIndex = 0;
}

void UMFLocalRadioComponent::NextStation()
{
	DiscoverStations();
	if (Stations.Num() < 2) return;
	const bool bKeepPlaying = bUserOn;
	StopCurrentTrack();
	StationIndex = (StationIndex + 1) % Stations.Num();
	TrackIndex = INDEX_NONE;
	Status.Reset();
	if (bKeepPlaying) SelectTrack();
	else SetComponentTickEnabled(false);
}

void UMFLocalRadioComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	StopCurrentTrack();
	Super::EndPlay(Reason);
}

void UMFLocalRadioComponent::StopCurrentTrack()
{
	if (Channel)
	{
		Channel->Stop();
		// Stop does not clear UAudioComponent's pause flag; the newly tuned source starts clean.
		Channel->SetPaused(false);
		Channel->SetSound(nullptr);
	}
	Wave = nullptr;
	// In-flight work holds the file, never this UObject. Dropping the future does not block the frame.
	ReadTask = TFuture<TArray<uint8>>();
	File.Reset();
	BytesQueued = 0;
	DrainS = 0.f;
	bStarted = false;
}

void UMFLocalRadioComponent::Fail(const TCHAR* Reason)
{
	StopCurrentTrack();
	bUserOn = false;
	TrackIndex = INDEX_NONE;
	Status = Reason;
	SetComponentTickEnabled(false);
}

void UMFLocalRadioComponent::SkipTrack(int32 Direction)
{
	if (!Channel || Direction == 0) return;
	SelectTrack(Direction < 0 ? -1 : 1);
}

bool UMFLocalRadioComponent::SelectTrack(int32 Direction)
{
	using namespace MFLocalRadio;
	StopCurrentTrack();
	if (!Stations.IsValidIndex(StationIndex)) DiscoverStations();
	const FStation& Station = Stations[StationIndex];
	const FString& Folder = Station.Directory;
	const int32 TrackCount = Station.Titles.Num();
	const int32 From = TrackIndex == INDEX_NONE ? (Direction > 0 ? -1 : 0) : TrackIndex;
	bool bInvalid = false;
	IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
	for (int32 Try = 1; Try <= TrackCount; ++Try)
	{
		const int32 Index = (From + Direction * Try + 2 * TrackCount) % TrackCount;
		if (Station.Titles[Index].IsEmpty()) continue;
		const FString Path = Folder / FString::Printf(TEXT("%02d.wav"), Index + 1);
		TSharedPtr<IFileHandle, ESPMode::ThreadSafe> Candidate(Platform.OpenRead(*Path, false));
		if (!Candidate) continue;
		FWaveInfo Format;
		if (!InspectPcm(*Candidate, Format))
		{
			bInvalid = true;
			UE_LOG(LogTemp, Warning, TEXT("Garage38 radio: rejected local track %02d (expected PCM16 RIFF/WAV)."), Index + 1);
			continue;
		}
		File = MoveTemp(Candidate);
		DataOffset = Format.Offset;
		DataLength = Format.Size;
		BlockAlign = Format.Align;
		BytesPerSecond = Format.Rate * Format.Align;
		TrackIndex = Index;
		Wave = NewObject<USoundWaveProcedural>(this);
		Wave->SetSampleRate(Format.Rate);
		Wave->NumChannels = Format.Channels;
		Wave->SampleByteSize = 2;
		Wave->Duration = INDEFINITELY_LOOPING_DURATION;
		Wave->bLooping = false;
		Wave->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
		Status.Reset();
		UE_LOG(LogTemp, Display, TEXT("Garage38 radio: %s ready %02d/%02d, %.2f sec of WAV (%s)."),
			*Station.Folder, Index + 1, TrackCount, double(DataLength) / BytesPerSecond, Station.bBuiltIn ? TEXT("staged") : TEXT("private"));
		if (bUserOn) RequestData();
		return true;
	}
	Fail(bInvalid ? TEXT("Fichiers audio illisibles") : TEXT("Aucun morceau installé"));
	return false;
}

void UMFLocalRadioComponent::Toggle()
{
	if (!Channel || !GetWorld() || !GetWorld()->GetAudioDevice().IsValid())
	{
		Fail(TEXT("Audio indisponible"));
		return;
	}
	bUserOn = !bUserOn;
	if (!bUserOn)
	{
		if (bStarted) Channel->SetPaused(true);
		SetComponentTickEnabled(false);
		return;
	}
	if (!Wave && !SelectTrack()) return;
	if (bStarted) Channel->SetPaused(false);
	SetComponentTickEnabled(true);
}

void UMFLocalRadioComponent::RequestData()
{
	if (!File || ReadTask.IsValid() || BytesQueued >= DataLength) return;
	const int64 Offset = DataOffset + BytesQueued;
	const int64 ByteBudget = FMath::Max<int64>(BlockAlign, int64(BytesPerSecond) * MFLocalRadio::RefillMS / 1000);
	const int32 Count = int32(FMath::Min(DataLength - BytesQueued, (ByteBudget / BlockAlign) * BlockAlign));
	const TSharedPtr<IFileHandle, ESPMode::ThreadSafe> Reader = File;
	ReadTask = Async(EAsyncExecution::ThreadPool, [Reader, Offset, Count]()
	{
		TArray<uint8> Samples;
		Samples.SetNumUninitialized(Count);
		if (!Reader->Seek(Offset) || !Reader->Read(Samples.GetData(), Count)) Samples.Reset();
		return Samples;
	});
}

void UMFLocalRadioComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFn)
{
	Super::TickComponent(DeltaTime, TickType, TickFn);
	if (!bUserOn || !Wave || !Channel) return;
	if (ReadTask.IsValid() && ReadTask.IsReady())
	{
		TArray<uint8> Packet = ReadTask.Get();
		ReadTask = TFuture<TArray<uint8>>();
		if (Packet.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("Garage38 radio: read stopped unexpectedly on local track %02d."), TrackIndex + 1);
			Fail(TEXT("Lecture du morceau interrompue"));
			return;
		}
		Wave->QueueAudio(Packet.GetData(), Packet.Num());
		BytesQueued += Packet.Num();
		if (!bStarted)
		{
			Channel->SetSound(Wave);
			Channel->Play();
			bStarted = true;
		}
	}
	const int32 Buffered = Wave->GetAvailableAudioByteCount();
	if (Buffered < BytesPerSecond * MFLocalRadio::BufferFloorMS / 1000) RequestData();
	// The sound mixer pulls bytes non-blockingly; after the last block allow its small hardware tail to play.
	if (bStarted && BytesQueued == DataLength && Buffered == 0 && !ReadTask.IsValid())
	{
		DrainS += DeltaTime;
		if (DrainS >= MFLocalRadio::FinishTailS) SelectTrack();
	}
	else DrainS = 0.f;
}

FString UMFLocalRadioComponent::GetDisplayText() const
{
	if (!Stations.IsValidIndex(StationIndex)) return TEXT("Y CLAVIER RADIO · F7 STATION · ALT + ←/→ PISTE");
	const FStation& Station = Stations[StationIndex];
	const FString Tuning = FString::Printf(TEXT("Y CLAVIER RADIO · F7 STATION | %s"), *Station.Display);
	if (!Status.IsEmpty()) return Tuning + TEXT(" · ") + Status;
	if (!Station.Titles.IsValidIndex(TrackIndex)) return Tuning + TEXT(" · ÉTEINTE");
	const TCHAR* Mode = !bUserOn ? TEXT(" · PAUSE") : !bStarted ? TEXT(" · CHARGEMENT") : TEXT("");
	return FString::Printf(TEXT("%s · %02d/%02d %s%s"), *Tuning, TrackIndex + 1,
		Station.Titles.Num(), *Station.Titles[TrackIndex].Left(54), Mode);
}

#if !UE_BUILD_SHIPPING
void UMFLocalRadioComponent::UseBuiltInFixtureForQA()
{
	bBuiltInFixture = true;
	DiscoverStations();
}

int64 UMFLocalRadioComponent::GetConsumedForQA()
{
	return Wave ? BytesQueued - Wave->GetAvailableAudioByteCount() : 0;
}

bool UMFLocalRadioComponent::IsPlayingForQA() const
{
	return bUserOn && bStarted && Channel && Channel->GetPlayState() == EAudioComponentPlayState::Playing;
}

bool UMFLocalRadioComponent::IsPausedForQA() const
{
	return !bUserOn && bStarted && Channel && Channel->GetPlayState() == EAudioComponentPlayState::Paused;
}
#endif

#include "MFDealerSilhouettes.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include <initializer_list>

namespace MFDealerSilhouettes
{
	enum class EBody : uint8 { Scooter, Street, Cross };
	enum class ENose : uint8 { Compact, City, Rally, Touring, Blade, Classic, Beak };
	struct FProfile
	{
		const TCHAR* Id;
		const TCHAR* Make;
		const TCHAR* Model;
		EBody Body;
		ENose Nose;
		double Shoulder; // outside half width in cm
		double Tail;     // rear cowl top, cm over road
		double Screen;   // outside crest (screen, beak or number plate top), cm over road
		double Rake;     // front edge adjustment in cm
		FLinearColor Pinline;
	};
	// This is an authored custom interpretation for each stock model, not OEM-certified geometry.
	// Use dealership IDs, never infer a manufacturer from a donor chassis or shared paint.
	const FProfile Profiles[] = {
		{TEXT("yamaha-bws-50"), TEXT("YAMAHA"), TEXT("BW'S 50"), EBody::Scooter, ENose::Compact, 21.3, 73, 92, -4, {0.12f,0.42f,0.88f,1}},
		{TEXT("yamaha-wr125x"), TEXT("YAMAHA"), TEXT("WR125X"), EBody::Street, ENose::Rally, 20.0, 94, 102, 2, {0.12f,0.42f,0.88f,1}},
		{TEXT("yamaha-yz125"), TEXT("YAMAHA"), TEXT("YZ125"), EBody::Cross, ENose::Blade, 19.0, 104, 114, 3, {0.16f,0.48f,0.93f,1}},
		{TEXT("suzuki-address-125"), TEXT("SUZUKI"), TEXT("ADDRESS 125"), EBody::Scooter, ENose::City, 22.0, 72, 99, -2, {0.77f,0.66f,0.14f,1}},
		{TEXT("suzuki-drz4sm"), TEXT("SUZUKI"), TEXT("DR-Z4SM"), EBody::Street, ENose::Classic, 21.6, 96, 95, 4, {0.86f,0.69f,0.12f,1}},
		{TEXT("suzuki-rmz250"), TEXT("SUZUKI"), TEXT("RM-Z250"), EBody::Cross, ENose::Rally, 21.2, 107, 108, 6, {0.85f,0.66f,0.11f,1}},
		{TEXT("honda-sh125i"), TEXT("HONDA"), TEXT("SH125i"), EBody::Scooter, ENose::City, 23.0, 77, 104, 2, {0.80f,0.18f,0.13f,1}},
		{TEXT("honda-forza-125"), TEXT("HONDA"), TEXT("FORZA 125"), EBody::Scooter, ENose::Touring, 26.4, 79, 128, 7, {0.60f,0.15f,0.12f,1}},
		{TEXT("honda-crf250r"), TEXT("HONDA"), TEXT("CRF250R"), EBody::Cross, ENose::Blade, 22.1, 108, 114, 1, {0.83f,0.15f,0.11f,1}},
		{TEXT("kawasaki-klx300sm"), TEXT("KAWASAKI"), TEXT("KLX300SM"), EBody::Street, ENose::Blade, 22.5, 93, 105, 5, {0.34f,0.77f,0.11f,1}},
		{TEXT("kawasaki-kx250"), TEXT("KAWASAKI"), TEXT("KX250"), EBody::Cross, ENose::Blade, 21.7, 105, 120, 4, {0.29f,0.76f,0.09f,1}},
		{TEXT("kawasaki-kx450"), TEXT("KAWASAKI"), TEXT("KX450"), EBody::Cross, ENose::Rally, 23.6, 110, 125, 9, {0.41f,0.79f,0.14f,1}},
		{TEXT("ktm-390-smc-r"), TEXT("KTM"), TEXT("390 SMC R"), EBody::Street, ENose::Beak, 22.3, 93, 100, 8, {0.90f,0.31f,0.055f,1}},
		{TEXT("ktm-690-smc-r"), TEXT("KTM"), TEXT("690 SMC R"), EBody::Street, ENose::Blade, 24.9, 97, 108, 14, {0.95f,0.37f,0.060f,1}},
		{TEXT("ktm-250-sx-f"), TEXT("KTM"), TEXT("250 SX-F"), EBody::Cross, ENose::Beak, 22.5, 111, 115, 11, {0.90f,0.27f,0.045f,1}},
		{TEXT("ducati-hypermotard-698"), TEXT("DUCATI"), TEXT("698 MONO"), EBody::Street, ENose::Beak, 26.4, 97, 97, 18, {0.80f,0.12f,0.07f,1}},
		{TEXT("ducati-desmo450-mx"), TEXT("DUCATI"), TEXT("DESMO450 MX"), EBody::Cross, ENose::Beak, 24.6, 112, 121, 14, {0.86f,0.15f,0.095f,1}},
		{TEXT("triumph-tf-250-x"), TEXT("TRIUMPH"), TEXT("TF 250-X"), EBody::Cross, ENose::Classic, 22.4, 108, 112, 3, {0.76f,0.63f,0.20f,1}},
		{TEXT("triumph-tf-450-rc"), TEXT("TRIUMPH"), TEXT("TF 450-RC"), EBody::Cross, ENose::Rally, 24.5, 112, 123, 8, {0.87f,0.75f,0.34f,1}},
		{TEXT("bmw-c400x"), TEXT("BMW MOTORRAD"), TEXT("C 400 X"), EBody::Scooter, ENose::Rally, 25.0, 79, 120, 5, {0.40f,0.59f,0.79f,1}},
		{TEXT("bmw-c400gt"), TEXT("BMW MOTORRAD"), TEXT("C 400 GT"), EBody::Scooter, ENose::Touring, 27.1, 80, 137, 8, {0.64f,0.69f,0.77f,1}}
	};

	const FProfile* Find(FName Id, FName Donor)
	{
		for (const FProfile& Row : Profiles)
		{
			if (Id != Row.Id) continue;
			const FName Expected(Row.Body == EBody::Scooter ? TEXT("SM_ScooterOrange_Body")
				: Row.Body == EBody::Street ? TEXT("SM_Beta38_Body") : TEXT("SM_RM91_Body"));
			return Donor == Expected ? &Row : nullptr;
		}
		return nullptr;
	}

	struct FSection
	{
		double X, HalfWidth, Low, High;
		double Y = 0.0;
	};
	struct FSurface
	{
		TArray<FVector> Vertices, Normals;
		TArray<int32> Indices;
		TArray<FVector2D> UV;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;

		void Triangle(FVector A, FVector B, FVector C, const FVector& Outside)
		{
			FVector Normal = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
			if (Normal.IsNearlyZero()) return;
			if (Normal.Dot(Outside) < 0.0)
			{
				Swap(B, C);
				Normal *= -1.0; // Unreal's procedural mesh fronts are clockwise.
			}
			const int32 Start = Vertices.Num();
			const FVector Tangent = (B - A).GetSafeNormal();
			for (const FVector& Point : {A, B, C})
			{
				Vertices.Add(Point);
				Normals.Add(Normal);
				const FVector Axis = FVector::CrossProduct(Normal, Tangent);
				UV.Emplace(Point.Dot(Tangent) * 0.013, Point.Dot(Axis) * 0.013);
				Colors.Add(FLinearColor::White);
				Tangents.Emplace(Tangent, false);
			}
			Indices.Add(Start); Indices.Add(Start + 1); Indices.Add(Start + 2);
		}

		void SmoothTriangle(FVector A, FVector B, FVector C, FVector NA, FVector NB, FVector NC, const FVector& Outside)
		{
			const FVector Flat = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
			if (Flat.IsNearlyZero()) return;
			if (Flat.Dot(Outside) < 0.0) { Swap(B, C); Swap(NB, NC); }
			const int32 Start = Vertices.Num();
			const FVector Points[] = { A, B, C };
			const FVector Smooth[] = { NA, NB, NC };
			for (int32 I = 0; I < 3; ++I)
			{
				Vertices.Add(Points[I]);
				Normals.Add(Smooth[I]);
				UV.Emplace(Points[I].X * .013, Points[I].Z * .013);
				Colors.Add(FLinearColor::White);
				const FVector Along = (B - A) - Smooth[I] * (B - A).Dot(Smooth[I]);
				Tangents.Emplace(Along.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector), false);
			}
			Indices.Add(Start); Indices.Add(Start + 1); Indices.Add(Start + 2);
		}

		void RoundedLoft(std::initializer_list<FSection> Rings)
		{
			constexpr int32 Sides = 16;
			const FSection* Rows = Rings.begin();
			const int32 Count = static_cast<int32>(Rings.size());
			if (Count < 2) return;
			const auto Point = [Rows](int32 K, int32 I)
			{
				const FSection& Row = Rows[K];
				const double Angle = static_cast<double>(I) * UE_TWO_PI / Sides;
				const double U = FMath::Cos(Angle), V = FMath::Sin(Angle);
				const double Y = FMath::Sign(U) * FMath::Pow(FMath::Abs(U), .70);
				const double Z = FMath::Sign(V) * FMath::Pow(FMath::Abs(V), .74);
				return FVector(Row.X, Row.Y + Y * Row.HalfWidth, FMath::Lerp(Row.Low, Row.High, (Z + 1.0) * .5));
			};
			const auto Normal = [&](int32 K, int32 I)
			{
				const FVector Around = Point(K,I+1) - Point(K,I-1);
				const FVector Along = Point(FMath::Min(Count-1,K+1),I) - Point(FMath::Max(0,K-1),I);
				const FSection& Row = Rows[K];
				const FVector Radial = Point(K,I) - FVector(Row.X, Row.Y, (Row.Low+Row.High)*.5);
				FVector N = FVector::CrossProduct(Around, Along).GetSafeNormal();
				if (N.Dot(Radial) < 0.0) N *= -1.0;
				return N.IsNearlyZero() ? Radial.GetSafeNormal() : N;
			};
			for (int32 K = 1; K < Count; ++K)
			{
				for (int32 I = 0; I < Sides; ++I)
				{
					const int32 J = I+1;
					const FVector A = Point(K-1,I), B = Point(K-1,J), C = Point(K,I), D = Point(K,J);
					const FVector NA = Normal(K-1,I), NB = Normal(K-1,J), NC = Normal(K,I), ND = Normal(K,J);
					SmoothTriangle(A,B,C,NA,NB,NC,NA+NB+NC);
					SmoothTriangle(B,D,C,NB,ND,NC,NB+ND+NC);
				}
			}
			for (int32 K : {0, Count-1})
			{
				const FVector Side = (K == 0 ? -FVector::ForwardVector : FVector::ForwardVector);
				const FSection& Row = Rows[K];
				const FVector Centre(Row.X,Row.Y,(Row.Low+Row.High)*.5);
				for (int32 I = 0; I < Sides; ++I) Triangle(Centre, Point(K,I), Point(K,I+1), Side);
			}
		}

		void Windscreen(double BaseX, double HalfWidth, double BaseZ, double TopZ)
		{
			constexpr int32 WidthSteps = 12, HeightSteps = 8;
			constexpr double Thickness = .34; // 3.4 mm, not a hollow slab for the whole front
			const auto Point = [&](double U, double T, double Face)
			{
				const double Curve = U*U;
				return FVector(BaseX - 0.31*(TopZ-BaseZ)*T - 4.5*Curve + Face*Thickness*.5,
					U*HalfWidth*FMath::Lerp(1.0, .66, T),
					FMath::Lerp(BaseZ, TopZ, T) - 5.2 * Curve * T);
			};
			const auto Normal = [&](double U, double T, double Face)
			{
				const FVector Across = Point(U+.005,T,Face)-Point(U-.005,T,Face);
				const FVector Up = Point(U,T+.005,Face)-Point(U,T-.005,Face);
				return FVector::CrossProduct(Across,Up).GetSafeNormal() * Face;
			};
			for (double Face : {-1.0, 1.0})
			{
				for (int32 Row = 0; Row < HeightSteps; ++Row)
				{
					const double T = static_cast<double>(Row)/HeightSteps, T1 = static_cast<double>(Row+1)/HeightSteps;
					for (int32 Col = 0; Col < WidthSteps; ++Col)
					{
						const double U = 2.0*Col/WidthSteps-1.0, U1 = 2.0*(Col+1)/WidthSteps-1.0;
						const FVector A = Point(U,T,Face), B = Point(U1,T,Face), C = Point(U,T1,Face), D = Point(U1,T1,Face);
						const FVector NA = Normal(U,T,Face), NB = Normal(U1,T,Face), NC = Normal(U,T1,Face), ND = Normal(U1,T1,Face);
						SmoothTriangle(A,B,C,NA,NB,NC,NA);
						SmoothTriangle(B,D,C,NB,ND,NC,ND);
					}
				}
			}
			const auto CloseEdge = [&](double U0, double T0, double U1, double T1, const FVector& Outer)
			{
				const FVector A = Point(U0,T0,-1), B = Point(U1,T1,-1), C = Point(U0,T0,1), D = Point(U1,T1,1);
				Triangle(A,B,C,Outer);
				Triangle(B,D,C,Outer);
			};
			for (double Edge : {-1.0,1.0})
			{
				for (int32 I=0; I<HeightSteps; ++I)
					CloseEdge(Edge, static_cast<double>(I)/HeightSteps, Edge, static_cast<double>(I+1)/HeightSteps, FVector(0,Edge,0));
			}
			for (double Row : {0.0,1.0})
			{
				for (int32 I=0; I<WidthSteps; ++I)
					CloseEdge(2.0*I/WidthSteps-1.0, Row, 2.0*(I+1)/WidthSteps-1.0, Row, FVector(0,0,2.0*Row-1.0));
			}
		}

		void Ring(const FSection& S, FVector (&Points)[8]) const
		{
			// A chamfered cross section gives real shoulders and angular shadows without high-poly rebuilds.
			const double Shape[8][2] = { {-0.61,0}, {0.61,0}, {1,.20}, {1,.76}, {.57,1}, {-.57,1}, {-1,.76}, {-1,.20} };
			for (int32 I = 0; I < 8; ++I)
			{
				Points[I] = FVector(S.X, S.Y + S.HalfWidth * Shape[I][0], FMath::Lerp(S.Low, S.High, Shape[I][1]));
			}
		}

		void Loft(std::initializer_list<FSection> Rings)
		{
			if (Rings.size() < 2) return;
			const FSection* Rows = Rings.begin();
			FVector Prev[8];
			Ring(Rows[0], Prev);
			const FVector StartCentre(Rows[0].X, Rows[0].Y, (Rows[0].Low + Rows[0].High) * .5);
			for (int32 I = 0; I < 8; ++I)
			{
				Triangle(StartCentre, Prev[I], Prev[(I + 1) % 8], -FVector::ForwardVector);
			}
			for (int32 K = 1; K < static_cast<int32>(Rings.size()); ++K)
			{
				FVector Next[8];
				Ring(Rows[K], Next);
				const FVector Centre((Rows[K].X + Rows[K - 1].X) * .5, (Rows[K].Y + Rows[K - 1].Y) * .5,
					(Rows[K].Low + Rows[K].High + Rows[K - 1].Low + Rows[K - 1].High) * .25);
				for (int32 I = 0; I < 8; ++I)
				{
					const int32 J = (I + 1) % 8;
					const FVector Outside = (Prev[I] + Prev[J] + Next[I] + Next[J]) * .25 - Centre;
					Triangle(Prev[I], Prev[J], Next[I], Outside);
					Triangle(Prev[J], Next[J], Next[I], Outside);
					// Copy only after all faces belonging to this ring pair have consumed Prev.
				}
				for (int32 I = 0; I < 8; ++I) Prev[I] = Next[I];
			}
			const FSection& End = Rows[Rings.size() - 1];
			const FVector EndCentre(End.X, End.Y, (End.Low + End.High) * .5);
			for (int32 I = 0; I < 8; ++I)
			{
				Triangle(EndCentre, Prev[I], Prev[(I + 1) % 8], FVector::ForwardVector);
			}
		}
	};

	void Decorate(const FProfile& P, FSurface& Shell, FSurface& Dark, FSurface& Accent, FSurface& Screen, FWordmark& Mark)
	{
		const bool bTour = P.Nose == ENose::Touring;
		const bool bRally = P.Nose == ENose::Rally;
		const bool bClassic = P.Nose == ENose::Classic;
		const bool bBeak = P.Nose == ENose::Beak;
		const bool bBlade = P.Nose == ENose::Blade;
		const double W = P.Shoulder, Tail = P.Tail, R = P.Rake;
		if (P.Body == EBody::Scooter)
		{
			// Complete seat cowl, sloping front consoles and optional high touring screen.
			// The separate donor lamp, central step-through floor, tires and wheels are not changed.
			Shell.RoundedLoft({{-37, W*.27, 55, Tail - 12}, {-28, W*.64, 51, Tail - 5}, {-15, W*.86, 50, Tail-1},
				{5, W, 48, Tail}, {24, W*.97, 47, Tail-2}, {39, W*.79, 46, Tail-8}, {52, W*.46, 48, Tail-17}});
			for (double Side : {-1.0, 1.0})
			{
				// Curved painted shoulders sit on a separate charcoal sill, retaining a generous foot opening.
				Shell.RoundedLoft({{70, W*.26, 54, 72, Side*W*.64}, {81, W*.36, 49, 80, Side*W*.64},
					{92+R*.5, W*.41, 47, 87, Side*W*.59}, {101+R, W*.29, 51, bTour ? 90.0 : 84.0, Side*W*.57},
					{109+R, W*.12, 59, 76, Side*W*.50}});
				Dark.RoundedLoft({{65, W*.13, 43, 53, Side*W*.60}, {78, W*.34, 41, 58, Side*W*.60},
					{93+R*.5, W*.36, 43, 57, Side*W*.62}, {103+R, W*.19, 47, 54, Side*W*.54}});
				Dark.RoundedLoft({{-20, 1.1, 51, 56, Side*W*.86}, {-5, 2.6, 48, 56, Side*W*.91},
					{17, 2.5, 47, 54, Side*W*.93}, {34, 1.1, 48, 53, Side*W*.84}});
				Accent.RoundedLoft({{-8, .75, 51.3, 53.0, Side*(W*.97)}, {17, .9, 50.8, 52.3, Side*(W*.98)},
					{30, .65, 50.7, 51.8, Side*(W*.90)}});
			}
			if (bTour || bRally)
			{
				// Two short mounts meet the front shoulders above the native optical cluster.
				for (double Side : {-1.0, 1.0})
				{
					Dark.RoundedLoft({{99+R, 2.8, 86.5, 95, Side*W*.43},
						{106+R, 2.2, 88, 98, Side*W*.49}, {109+R, 1.6, 91, 94, Side*W*.43}});
				}
				Screen.Windscreen(109+R, W*(bTour ? .69 : .60), 93.0, P.Screen);
			}
			else if (P.Nose == ENose::City)
			{
				Dark.RoundedLoft({{97+R, 7.5, 88, 94}, {105+R, 9, 89, 95}, {111+R, 4.5, 89, 92}});
				if (P.Screen > 100.0) Screen.Windscreen(108+R, W*.53, 92.5, P.Screen);
			}
			else Shell.RoundedLoft({{96+R, 7, 89.0, 93}, {102+R, 8.5, 88.8, P.Screen+1}, {109+R, 4.9, 87.6, 91}});
			// A slim charcoal inset on the cowl, with readable light type in the showroom.
			for (double Side : {-1.0, 1.0})
			{
				Dark.RoundedLoft({{-2, .5, 60.2, 70.0, Side*W*.975}, {1, .7, 58.2, 70.4, Side*W*.991},
					{20, .7, 58.2, 70.4, Side*W*.991}, {23, .55, 59.9, 69.7, Side*W*.975}});
			}
			Mark = {P.Make, P.Model, FVector(10.0, W*.991 + .95, 64.2), 4.6f, true};
		}
		else if (P.Body == EBody::Street)
		{
			// Thin curved tail skin, tapering to the original under-seat frame.
			// The WR's rear donor lettering is masked only by local side pads; the saddle, optics and rider mounts stay stock.
			const bool bCompactTail = FCString::Strcmp(P.Id, TEXT("yamaha-wr125x")) == 0;
			const double Tip = bCompactTail ? -39.0 : -49.0;
			Shell.RoundedLoft({{Tip,W*.10,Tail-13,Tail-8}, {Tip+8,W*.28,Tail-15,Tail-7},
				{-20,W*.52,Tail-20,Tail-8}, {10,W*.64,Tail-22,Tail-7},
				{31,W*.59,Tail-22,Tail-10}, {48,W*.31,Tail-21,Tail-15}});
			for (double Side : {-1.0, 1.0})
			{
				if (bCompactTail)
				{
					Shell.RoundedLoft({{-12,.38,71,82,Side*14.15}, {-8,.82,68,85,Side*14.50},
						{8,1.05,67,87,Side*14.55}, {21,.82,68,85,Side*14.47}, {25,.37,72,81,Side*14.10}});
				}
				Shell.RoundedLoft({{58,W*.13,75,90,Side*W*.44}, {72,W*.35,65,bClassic ? 95.0 : 91.0,Side*W*.54},
					{94,W*.43,bBlade ? 62.0 : 65.0,94,Side*W*.57},
					{109+R,W*.24,68,91,Side*W*.63}, {115+R,W*.10,75,86,Side*W*.53}});
				Accent.Loft({{78, .7,68,70,Side*W*.995}, {98, 1.15,73,75.2,Side*(W*1.065)},
					{108+R, .85,77,78.4,Side*W*.91}});
			}
			if (bBeak) Shell.Loft({{103,9.3,77,83}, {124+R,10.5,78,84.8}, {134+R,4,77.5,80.8}});
			else if (bRally || bBlade) Dark.Loft({{101,8.5,93,P.Screen}, {114+R,12,91,P.Screen-3},
				{121+R,6.6,91,95}});
			else Shell.Loft({{98,10,89,95.5}, {111+R,12.5,91,P.Screen+3}, {120+R,6.4,92,95}});
			Mark = {P.Make, P.Model, FVector(88.0, W*1.09+0.65, 81.7), 5.f};
		}
		else
		{
			// Motocross side panels and long/high mudguard; never change wheelbase, suspension or tire clearance.
			Shell.Loft({{-55,W*.27, 91, Tail-3}, {-42,W*.51, 88, Tail}, {-16,W*.81, 80, Tail-5},
				{18,W*.88, 78, Tail-9}, {53,W*.44, 85, Tail-10}});
			for (double Side : {-1.0, 1.0})
			{
				Shell.Loft({{9,W*.34,82,102,Side*W*.62}, {29,W*.51,73,103,Side*W*.49},
					{66,W*.56,68,104,Side*W*.52}, {91,W*.53,71,107,Side*W*.55},
					{109+R,W*.25,76,108,Side*W*.52}});
				Accent.Loft({{52,1,77.8,80,Side*W*.99}, {70,1.3,80,82.8,Side*W*1.072},
					{96,1.05,86,88.4,Side*W*1.065}, {101+R,.74,89,90.5,Side*W*.86}});
			}
			// Different front number board heights, tapers, extensions. Deliberately no fake manufacturer logo sprite.
			Dark.Loft({{104,6.5,97,P.Screen-3}, {119+R, bClassic ? 14.5 : 12.0,91,P.Screen},
				{130+R, bRally ? 11.6 : 8.5,88,P.Screen-4}, {136+R,5.1,89,100}});
			Shell.Loft({{116,9.0,83,87}, {143, bBeak ? 13.0 : 11.5,83,90},
				{170+R,8.4,75,82}, {179+R, bBlade ? 4.0 : 6.2,74,78}});
			Mark = {P.Make, P.Model, FVector(79.0, W*1.10+0.65, 94.4), 5.f};
		}
	}

	UMaterialInstanceDynamic* Finish(AActor& Owner, UMaterialInterface* Base, FLinearColor Color, float Roughness, float Specular = .30f)
	{
		if (!Base) return nullptr;
		UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Base, &Owner);
		Instance->SetVectorParameterValue(TEXT("Color"), Color);
		Instance->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		Instance->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Instance->SetScalarParameterValue(TEXT("Specular"), Specular);
		return Instance;
	}

	bool Supports(FName BikeId, FName NativeBody)
	{
		return Find(BikeId, NativeBody) != nullptr;
	}

	bool Build(AActor& Owner, UStaticMeshComponent& Body, FName BikeId,
		TArray<TObjectPtr<USceneComponent>>& Out, FWordmark& Wordmark)
	{
		if (!Body.GetStaticMesh()) return false;
		const FProfile* P = Find(BikeId, Body.GetStaticMesh()->GetFName());
		if (!P || !Owner.GetWorld()) return false;
		FSurface Shell, Dark, Accent, Screen;
		Decorate(*P, Shell, Dark, Accent, Screen, Wordmark);
		if (Shell.Indices.IsEmpty()) return false;

		UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		const FName PaintSlot(P->Body == EBody::Scooter ? TEXT("GAR_Graphite")
			: P->Body == EBody::Street ? TEXT("B38_Plastic") : TEXT("GAR_CrossYellow"));
		const int32 Index = Body.GetMaterialIndex(PaintSlot);
		UMaterialInterface* Paint = Index != INDEX_NONE ? Body.GetMaterial(Index) : nullptr;
		if (P->Body == EBody::Scooter && Basic)
		{
			FLinearColor Satin = P->Pinline;
			if (Paint) Paint->GetVectorParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Color"))), Satin);
			// Limit the showroom's washed-out white while preserving the player's selected hue.
			const float Peak = FMath::Max3(Satin.R, Satin.G, Satin.B);
			if (Peak > .54f) Satin *= .54f / Peak;
			Satin.A = 1.f;
			Paint = Finish(Owner, Basic, Satin, .58f, .20f);
		}
		if (!Paint) Paint = Finish(Owner, Basic, P->Pinline, 0.35f);

		UProceduralMeshComponent* Kit = NewObject<UProceduralMeshComponent>(&Owner);
		Kit->SetupAttachment(&Body);
		Kit->SetMobility(EComponentMobility::Movable);
		Kit->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Kit->SetCanEverAffectNavigation(false);
		Kit->SetGenerateOverlapEvents(false);
		Kit->SetCastShadow(false);
		Kit->bAffectDistanceFieldLighting = false;
		Kit->SetCullDistance(15000.f);
		const auto Add = [Kit](int32 I, const FSurface& S, UMaterialInterface* Mat)
		{
			if (S.Indices.IsEmpty()) return;
			Kit->CreateMeshSection_LinearColor(I, S.Vertices, S.Indices, S.Normals, S.UV, S.Colors, S.Tangents, false);
			if (Mat) Kit->SetMaterial(I, Mat);
		};
		Add(0, Shell, Paint);
		Add(1, Dark, Finish(Owner, Basic, FLinearColor(0.032f, 0.047f, 0.062f), 0.30f));
		Add(2, Accent, Finish(Owner, Basic, P->Pinline * 0.63f, 0.43f));
		if (!Screen.Indices.IsEmpty())
		{
			// Existing ModBike windscreen shader is translucent. Only this local instance is tinted.
			UMaterialInterface* Glass = LoadObject<UMaterialInterface>(nullptr,
				TEXT("/Game/ModBike/Materials/M_WindshieldGlass.M_WindshieldGlass"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			UMaterialInstanceDynamic* Smoke = Finish(Owner, Glass, FLinearColor(.035f, .075f, .102f), .49f, .20f);
			if (Smoke)
			{
				Smoke->SetVectorParameterValue(TEXT("Color Windshield"), FLinearColor(.035f, .075f, .102f, 1.f));
				Smoke->SetScalarParameterValue(TEXT("Opacity"), .33f);
				Smoke->SetScalarParameterValue(TEXT("Refraction"), 1.0f);
			}
			Add(3, Screen, Smoke ? Smoke : Finish(Owner, Basic, FLinearColor(.025f, .047f, .062f), .74f, .15f));
		}
		Owner.AddInstanceComponent(Kit);
		Kit->RegisterComponent();
		Out.Add(Kit);
		UE_LOG(LogTemp, Display, TEXT("Garage38DealerSilhouette: id=%s make=%s model=%s tris=%d"),
			*BikeId.ToString(), P->Make, P->Model, (Shell.Indices.Num() + Dark.Indices.Num() + Accent.Indices.Num() + Screen.Indices.Num()) / 3);
		return true;
	}
}

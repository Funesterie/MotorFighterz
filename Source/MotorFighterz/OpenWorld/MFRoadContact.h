#pragma once

#include "CoreMinimal.h"

// Separating axes of the two rectangles in the car's frame (metres). Intersect
// contact intervals, so even a bike crossing a narrow vehicle in one frame hits it.
struct FMFRoadContact
{
	static bool Sweep(const FVector2D& From, const FVector2D& To, const FVector2D& BikeAxis,
		double Length, double Width, double BikeLength, FVector2D& Push)
	{
		const FVector2D Lateral(-BikeAxis.Y, BikeAxis.X);
		double Entry = 0., Exit = 1., Depth = TNumericLimits<double>::Max();
		FVector2D EntryPush = FVector2D::ZeroVector, Escape = FVector2D::ZeroVector;
		for (const FVector2D Axis : {FVector2D(1.,0.), FVector2D(0.,1.), BikeAxis, Lateral})
		{
			const double R = Length * FMath::Abs(Axis.X) + Width * FMath::Abs(Axis.Y)
				+ BikeLength * FMath::Abs(Axis.Dot(BikeAxis)) + 0.32 * FMath::Abs(Axis.Dot(Lateral));
			const double A = Axis.Dot(From), B = Axis.Dot(To), Travel = B - A;
			const double Penetration = R - FMath::Abs(B);
			if (Penetration < Depth)
			{
				Depth = Penetration;
				Escape = Axis * ((B >= 0. ? 1. : -1.) * (Depth + 0.04));
			}
			if (FMath::Abs(Travel) < 1.e-7)
			{
				if (FMath::Abs(A) >= R) return false;
				continue;
			}
			const double Sign = Travel > 0. ? -1. : 1.;
			const double T = (Sign * R - A) / Travel;
			if (T >= Entry)
			{
				Entry = T;
				EntryPush = Axis * (Sign * (R + 0.04) - B);
			}
			Exit = FMath::Min(Exit, (-Sign * R - A) / Travel);
			if (Entry >= Exit) return false;
		}
		if (EntryPush.IsNearlyZero() && Depth <= 0.) return false;
		Push = EntryPush.IsNearlyZero() ? Escape : EntryPush;
		return true;
	}
};
